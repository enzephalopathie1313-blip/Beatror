#include "beatflip_demucs.h"
#include "model.hpp"
#include "tensor.hpp"
#include <Eigen/Dense>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__APPLE__)
 #include <pthread.h>
 #include <pthread/qos.h>
#else
 #include <sys/resource.h>
#endif

namespace bfdemucs
{

struct Model
{
    demucscpp::demucs_model m {};
};

namespace
{
    /** Separation is background work: let the DAW's audio and UI threads always win. */
    void lowerThisThreadsPriority()
    {
       #if defined (_WIN32)
        SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_LOWEST);
       #elif defined (__APPLE__)
        pthread_set_qos_class_self_np (QOS_CLASS_UTILITY, 0);
       #else
        setpriority (PRIO_PROCESS, 0, 15);
       #endif
    }

    struct Cancelled {};
}

std::shared_ptr<Model> loadModel (const std::string& path, std::string& error)
{
    auto model = std::make_shared<Model>();
    try
    {
        if (! demucscpp::load_demucs_model (path, &model->m))
        {
            error = "Could not load the separation model (" + path + ")";
            return nullptr;
        }
    }
    catch (const std::exception& e)
    {
        error = std::string ("Could not load the separation model: ") + e.what();
        return nullptr;
    }
    if (! model->m.is_4sources)
    {
        error = "Unsupported model: a 4-source htdemucs model is required";
        return nullptr;
    }
    return model;
}

bool separate (const Model& model, const float* left, const float* right, int numSamples, int numThreads,
               std::vector<std::vector<float>>& out, const Progress& progress, std::string& error)
{
    out.assign ((size_t) numSources * 2, std::vector<float> ((size_t) std::max (0, numSamples), 0.0f));
    if (numSamples < sampleRate)
    {
        error = "The sample is too short for stem separation";
        return false;
    }

    // silent input would make demucs' normalisation divide by zero
    double energy = 0;
    for (int i = 0; i < numSamples; ++i) energy += (double) left[i] * left[i] + (double) right[i] * right[i];
    if (energy / numSamples < 1.0e-12)
    {
        error = "The sample is silent";
        return false;
    }

    // segments of at least ~12 s each, one per thread
    const int overlap = (int) (0.75 * sampleRate);
    numThreads = std::max (1, std::min (numThreads, numSamples / (12 * sampleRate)));
    const int segLen = (numSamples + numThreads - 1) / numThreads;

    std::vector<int> starts, ends;
    std::vector<Eigen::MatrixXf> inputs;
    for (int i = 0; i < numThreads; ++i)
    {
        const int start = i * segLen;
        const int end = std::min (numSamples, start + segLen);
        if (start >= end) break;
        const int from = std::max (0, start - overlap);
        const int to = std::min (numSamples, end + overlap);
        Eigen::MatrixXf m (2, to - from);
        for (int s = from; s < to; ++s)
        {
            m (0, s - from) = left[s];
            m (1, s - from) = right[s];
        }
        starts.push_back (from);
        ends.push_back (to);
        inputs.push_back (std::move (m));
    }

    const int n = (int) inputs.size();
    std::vector<Eigen::Tensor3dXf> outputs ((size_t) n);
    std::vector<std::atomic<float>> segProgress ((size_t) n);
    for (auto& p : segProgress) p = 0.0f;
    std::atomic<bool> cancel { false };
    std::atomic<int> failed { 0 };
    std::vector<std::string> errors ((size_t) n);

    std::vector<std::thread> threads;
    for (int i = 0; i < n; ++i)
    {
        threads.emplace_back ([&, i]
        {
            lowerThisThreadsPriority();
            try
            {
                demucscpp::ProgressCallback cb = [&, i] (float p, const std::string&)
                {
                    segProgress[(size_t) i] = std::max (segProgress[(size_t) i].load(), p);
                    if (cancel.load()) throw Cancelled();
                };
                outputs[(size_t) i] = demucscpp::demucs_inference (model.m, inputs[(size_t) i], cb);
                segProgress[(size_t) i] = 1.0f;
            }
            catch (const Cancelled&)
            {
                ++failed;
            }
            catch (const std::exception& e)
            {
                errors[(size_t) i] = e.what();
                ++failed;
                cancel = true;
            }
            catch (...)
            {
                errors[(size_t) i] = "unknown error";
                ++failed;
                cancel = true;
            }
        });
    }

    // report progress from the calling thread
    for (;;)
    {
        bool allDone = true;
        float total = 0;
        for (auto& p : segProgress) { total += std::min (1.0f, p.load()); if (p.load() < 1.0f) allDone = false; }
        if (failed.load() > 0) allDone = allDone || cancel.load();
        if (progress && ! progress (total / (float) n))
            cancel = true;
        if (allDone || cancel.load()) break;
        std::this_thread::sleep_for (std::chrono::milliseconds (100));
    }
    for (auto& t : threads) t.join();

    if (cancel.load() || failed.load() > 0)
    {
        for (auto& e : errors) if (! e.empty()) { error = "Separation failed: " + e; return false; }
        error = "Cancelled";
        return false;
    }

    // overlap-add with linear cross-fades
    std::vector<float> weightSum ((size_t) numSamples, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const int from = starts[(size_t) i], to = ends[(size_t) i];
        const int coreStart = i * segLen, coreEnd = std::min (numSamples, coreStart + segLen);
        const auto& o = outputs[(size_t) i];
        if (o.dimension (0) < numSources || o.dimension (2) < to - from)
        {
            error = "Separation produced an unexpected output size";
            return false;
        }
        for (int s = from; s < to; ++s)
        {
            float w = 1.0f;
            if (s < coreStart) w = (float) (s - from + 1) / (float) (coreStart - from + 1);
            else if (s >= coreEnd) w = (float) (to - s) / (float) (to - coreEnd + 1);
            weightSum[(size_t) s] += w;
            for (int src = 0; src < numSources; ++src)
                for (int ch = 0; ch < 2; ++ch)
                    out[(size_t) (src * 2 + ch)][(size_t) s] += w * o (src, ch, s - from);
        }
    }
    for (int s = 0; s < numSamples; ++s)
        if (weightSum[(size_t) s] > 0)
            for (auto& c : out) c[(size_t) s] /= weightSum[(size_t) s];

    if (progress) progress (1.0f);
    return true;
}

} // namespace bfdemucs

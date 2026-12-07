#include "Analysis.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace bf
{

namespace
{
    constexpr double analysisRate = 22050.0;
    constexpr int fftOrder = 10;
    constexpr int fftSize = 1 << fftOrder;   // 1024
    constexpr int hop = 256;                 // ~11.6 ms
    constexpr double frameRate = analysisRate / hop;
    constexpr double maxSeconds = 12.0 * 60.0;

    float cosineSim (const std::array<float, 12>& a, const std::array<float, 12>& b)
    {
        float dot = 0, na = 0, nb = 0;
        for (int i = 0; i < 12; ++i) { dot += a[(size_t) i] * b[(size_t) i]; na += a[(size_t) i] * a[(size_t) i]; nb += b[(size_t) i] * b[(size_t) i]; }
        if (na <= 1.0e-12f || nb <= 1.0e-12f) return 0.0f;
        return dot / std::sqrt (na * nb);
    }

    float median (std::vector<float> v)
    {
        if (v.empty()) return 0.0f;
        auto mid = v.begin() + (std::ptrdiff_t) (v.size() / 2);
        std::nth_element (v.begin(), mid, v.end());
        return *mid;
    }

    float percentile (std::vector<float> v, float p)
    {
        if (v.empty()) return 0.0f;
        auto idx = (size_t) juce::jlimit (0, (int) v.size() - 1, (int) std::round (p * (float) (v.size() - 1)));
        std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) idx, v.end());
        return v[idx];
    }

    struct Frames
    {
        std::vector<float> flux, lowFlux, energy;
        std::vector<std::array<float, 12>> chroma;
        int size() const { return (int) flux.size(); }
    };

    Frames computeFrames (const std::vector<float>& mono, const ExitCheck& shouldExit)
    {
        Frames f;
        const int numSamples = (int) mono.size();
        const int numFrames = numSamples / hop + 1;

        juce::dsp::FFT fft (fftOrder);
        std::vector<float> window ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);

        constexpr int numBins = fftSize / 2 + 1;
        std::vector<int> pitchClass ((size_t) numBins, -1);
        for (int k = 1; k < numBins; ++k)
        {
            const double freq = k * analysisRate / fftSize;
            if (freq >= 55.0 && freq <= 5000.0)
            {
                const double midi = 69.0 + 12.0 * std::log2 (freq / 440.0);
                pitchClass[(size_t) k] = ((int) std::lround (midi) % 12 + 12) % 12;
            }
        }
        const int lowBinMax = (int) (160.0 * fftSize / analysisRate);

        std::vector<float> buffer ((size_t) fftSize * 2);
        std::vector<float> prev ((size_t) numBins, 0.0f), cur ((size_t) numBins);

        f.flux.resize ((size_t) numFrames);
        f.lowFlux.resize ((size_t) numFrames);
        f.energy.resize ((size_t) numFrames);
        f.chroma.resize ((size_t) numFrames);

        for (int t = 0; t < numFrames; ++t)
        {
            if ((t & 1023) == 0 && shouldExit && shouldExit())
                return {};

            // frame t is centred at sample t * hop
            const int start = t * hop - fftSize / 2;
            double sumSq = 0;
            for (int i = 0; i < fftSize; ++i)
            {
                const int idx = start + i;
                const float s = (idx >= 0 && idx < numSamples) ? mono[(size_t) idx] : 0.0f;
                sumSq += (double) s * s;
                buffer[(size_t) i] = s * window[(size_t) i];
            }
            std::fill (buffer.begin() + fftSize, buffer.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

            float flux = 0, low = 0;
            std::array<float, 12> chroma {};
            for (int k = 0; k < numBins; ++k)
            {
                const float mag = buffer[(size_t) k];
                cur[(size_t) k] = std::log1p (10.0f * mag);
                const float d = cur[(size_t) k] - prev[(size_t) k];
                if (k > 0 && d > 0)
                {
                    flux += d;
                    if (k <= lowBinMax) low += d;
                }
                if (pitchClass[(size_t) k] >= 0)
                    chroma[(size_t) pitchClass[(size_t) k]] += mag;
            }
            std::swap (prev, cur);
            f.flux[(size_t) t] = flux;
            f.lowFlux[(size_t) t] = low;
            f.energy[(size_t) t] = (float) std::sqrt (sumSq / fftSize);
            f.chroma[(size_t) t] = chroma;
        }
        return f;
    }

    /** Removes the slow trend and normalises by standard deviation. */
    std::vector<float> onsetEnvelope (const std::vector<float>& flux)
    {
        const int n = (int) flux.size();
        std::vector<float> out ((size_t) n);
        const int w = (int) frameRate; // +-1 second
        std::vector<double> prefix ((size_t) n + 1, 0.0);
        for (int i = 0; i < n; ++i) prefix[(size_t) i + 1] = prefix[(size_t) i] + flux[(size_t) i];

        for (int i = 0; i < n; ++i)
        {
            const int a = std::max (0, i - w), b = std::min (n, i + w + 1);
            const double mean = (prefix[(size_t) b] - prefix[(size_t) a]) / (b - a);
            out[(size_t) i] = std::max (0.0f, (float) (flux[(size_t) i] - mean));
        }

        double sq = 0;
        for (auto v : out) sq += (double) v * v;
        const float sd = (float) std::sqrt (sq / std::max (1, n));
        if (sd > 0)
            for (auto& v : out) v /= sd;
        return out;
    }

    double estimateTempo (const std::vector<float>& onset, double minBpm)
    {
        const int n = (int) onset.size();
        const int minLag = (int) std::floor (frameRate * 60.0 / 220.0);
        const int maxLag = std::min (n / 2, (int) std::ceil (frameRate * 60.0 / 40.0) * 4 + 2);
        if (maxLag <= minLag + 2)
            return minBpm * 1.3;

        std::vector<double> ac ((size_t) maxLag + 1, 0.0);
        for (int lag = 1; lag <= maxLag; ++lag)
        {
            double s = 0;
            for (int i = lag; i < n; ++i)
                s += (double) onset[(size_t) i] * onset[(size_t) (i - lag)];
            ac[(size_t) lag] = s / (n - lag);
        }

        auto acAt = [&] (double lag) -> double
        {
            if (lag < 1 || lag >= maxLag) return 0.0;
            const int i = (int) lag;
            const double fr = lag - i;
            return ac[(size_t) i] * (1.0 - fr) + ac[(size_t) i + 1] * fr;
        };

        const double centre = minBpm * 1.35;
        double bestScore = -1, bestLag = frameRate * 60.0 / centre;
        const int lagLimit = (int) std::ceil (frameRate * 60.0 / 40.0);

        for (int lag = minLag; lag <= std::min (lagLimit, maxLag - 1); ++lag)
        {
            const double bpm = frameRate * 60.0 / lag;
            const double oct = std::log2 (bpm / centre);
            const double w = std::exp (-0.5 * oct * oct);
            const double s = w * (ac[(size_t) lag] + 0.5 * acAt (lag * 2.0) + 0.25 * acAt (lag * 4.0));
            if (s > bestScore) { bestScore = s; bestLag = lag; }
        }

        // fine search around the best integer lag using a comb over several multiples
        double fineLag = bestLag, fineScore = -1;
        for (double l = bestLag - 1.0; l <= bestLag + 1.0; l += 0.02)
        {
            double s = 0;
            for (int k = 1; k <= 4; ++k) s += acAt (l * k) / k;
            if (s > fineScore) { fineScore = s; fineLag = l; }
        }

        double bpm = frameRate * 60.0 / fineLag;
        while (bpm < minBpm)        bpm *= 2.0;
        while (bpm >= minBpm * 2.0) bpm *= 0.5;
        return bpm;
    }

    /** Dynamic-programming beat tracker (Ellis 2007). Returns beat frames. */
    std::vector<int> trackBeats (const std::vector<float>& onset, double bpm)
    {
        const int n = (int) onset.size();
        const double period = frameRate * 60.0 / bpm;

        // smooth the onset envelope with a gaussian of std period/32
        std::vector<float> local ((size_t) n, 0.0f);
        {
            const double sd = std::max (1.0, period / 32.0);
            const int half = (int) std::ceil (sd * 3);
            std::vector<float> g ((size_t) (2 * half + 1));
            for (int i = -half; i <= half; ++i)
                g[(size_t) (i + half)] = (float) std::exp (-0.5 * (i / sd) * (i / sd));
            for (int i = 0; i < n; ++i)
            {
                float s = 0;
                for (int j = -half; j <= half; ++j)
                {
                    const int k = i + j;
                    if (k >= 0 && k < n) s += onset[(size_t) k] * g[(size_t) (j + half)];
                }
                local[(size_t) i] = s;
            }
        }

        constexpr double tightness = 100.0;
        std::vector<double> cum ((size_t) n);
        std::vector<int> back ((size_t) n, -1);
        const int wMin = (int) std::round (period * 0.5), wMax = (int) std::round (period * 2.0);

        for (int t = 0; t < n; ++t)
        {
            double best = -1.0e30;
            int bestPrev = -1;
            for (int prev = t - wMax; prev <= t - wMin; ++prev)
            {
                if (prev < 0) continue;
                const double lr = std::log ((t - prev) / period);
                const double s = cum[(size_t) prev] - tightness * lr * lr;
                if (s > best) { best = s; bestPrev = prev; }
            }
            if (bestPrev >= 0)
            {
                cum[(size_t) t] = local[(size_t) t] + best;
                back[(size_t) t] = bestPrev;
            }
            else
            {
                cum[(size_t) t] = local[(size_t) t];
            }
        }

        // last beat: the latest local maximum of cum above half the median of local maxima
        std::vector<float> maxima;
        for (int t = 1; t + 1 < n; ++t)
            if (cum[(size_t) t] >= cum[(size_t) t - 1] && cum[(size_t) t] >= cum[(size_t) t + 1])
                maxima.push_back ((float) cum[(size_t) t]);
        const double thresh = 0.5 * median (maxima);

        int last = n - 1;
        for (int t = n - 2; t >= 1; --t)
            if (cum[(size_t) t] >= cum[(size_t) t - 1] && cum[(size_t) t] >= cum[(size_t) t + 1] && cum[(size_t) t] > thresh)
            { last = t; break; }

        std::vector<int> beats;
        for (int t = last; t >= 0; t = back[(size_t) t])
            beats.push_back (t);
        std::reverse (beats.begin(), beats.end());

        // trim weak beats at the edges
        double sq = 0;
        for (auto v : local) sq += (double) v * v;
        const float rms = (float) std::sqrt (sq / std::max (1, n));
        while (! beats.empty() && local[(size_t) beats.front()] < 0.5f * rms) beats.erase (beats.begin());
        while (! beats.empty() && local[(size_t) beats.back()]  < 0.5f * rms) beats.pop_back();
        return beats;
    }

    /** Moves a beat (in analysis samples) onto the nearest sharp attack within +-16 ms. */
    double refineBeat (const std::vector<float>& mono, double pos)
    {
        constexpr int step = 32, win = 64;
        const int search = (int) (0.016 * analysisRate);
        const int centre = (int) pos;
        const int n = (int) mono.size();

        auto envAt = [&] (int s)
        {
            float sum = 0;
            for (int i = 0; i < win; ++i)
            {
                const int k = s + i;
                if (k >= 0 && k < n) sum += std::abs (mono[(size_t) k]);
            }
            return sum / win;
        };

        float bestRise = 0, level = 0;
        int bestPos = centre;
        for (int s = centre - search; s <= centre + search; s += step)
        {
            const float before = envAt (s - win), after = envAt (s);
            level = std::max (level, after);
            const float rise = after - before;
            if (rise > bestRise) { bestRise = rise; bestPos = s; }
        }

        if (level > 0 && bestRise > 0.35f * level)
            return std::max (0.0, (double) bestPos - 0.002 * analysisRate);
        return pos;
    }
}

//==============================================================================
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromRate, double toRate)
{
    if (std::abs (fromRate - toRate) < 0.5)
        return in;

    const double ratio = fromRate / toRate;
    const int outLen = (int) std::floor (in.getNumSamples() / ratio);
    juce::AudioBuffer<float> out (in.getNumChannels(), std::max (1, outLen));
    out.clear();

    for (int ch = 0; ch < in.getNumChannels(); ++ch)
    {
        juce::LagrangeInterpolator interp;
        interp.process (ratio, in.getReadPointer (ch), out.getWritePointer (ch), outLen,
                        in.getNumSamples(), 0);
    }
    return out;
}

std::unique_ptr<Analysis> analyse (const juce::AudioBuffer<float>& source, double audioRate,
                                   double engineRate, double minBpm, const ExitCheck& shouldExit)
{
    auto a = std::make_unique<Analysis>();
    a->sampleRate = engineRate;

    // stereo at engine rate
    {
        juce::AudioBuffer<float> stereo (2, source.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            stereo.copyFrom (ch, 0, source, std::min (ch, source.getNumChannels() - 1), 0, source.getNumSamples());
        a->audio = resample (stereo, audioRate, engineRate);
    }

    if (shouldExit && shouldExit()) return {};

    // mono at the analysis rate, low-passed before decimation
    std::vector<float> mono;
    {
        juce::AudioBuffer<float> m (1, source.getNumSamples());
        m.clear();
        for (int ch = 0; ch < source.getNumChannels(); ++ch)
            m.addFrom (0, 0, source, ch, 0, source.getNumSamples(), 1.0f / (float) source.getNumChannels());

        if (audioRate > analysisRate * 1.1)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                juce::IIRFilter lp;
                lp.setCoefficients (juce::IIRCoefficients::makeLowPass (audioRate, analysisRate * 0.45));
                lp.processSamples (m.getWritePointer (0), m.getNumSamples());
            }
        }
        auto r = resample (m, audioRate, analysisRate);
        mono.assign (r.getReadPointer (0), r.getReadPointer (0) + r.getNumSamples());
    }

    auto frames = computeFrames (mono, shouldExit);
    if (frames.size() < 32 || (shouldExit && shouldExit()))
        return {};

    const auto onset = onsetEnvelope (frames.flux);
    a->bpm = estimateTempo (onset, minBpm);
    const auto beatFrames = trackBeats (onset, a->bpm);
    if (beatFrames.size() < 9)
        return {};

    // drop beats in silence (fade in / fade out)
    const float maxEnergy = *std::max_element (frames.energy.begin(), frames.energy.end());
    std::vector<int> bfs;
    for (auto t : beatFrames)
        if (frames.energy[(size_t) t] > maxEnergy * 0.03f || ! bfs.empty())
            bfs.push_back (t);
    while (! bfs.empty() && frames.energy[(size_t) bfs.back()] <= maxEnergy * 0.03f)
        bfs.pop_back();
    if (bfs.size() < 9)
        return {};

    // re-estimate tempo from the median beat spacing
    {
        std::vector<float> d;
        for (size_t i = 1; i < bfs.size(); ++i) d.push_back ((float) (bfs[i] - bfs[i - 1]));
        const double med = median (d);
        if (med > 0)
        {
            const double est = frameRate * 60.0 / med;
            // keep the fine estimate if close, otherwise trust the tracker
            if (std::abs (est - a->bpm) / a->bpm > 0.04)
                a->bpm = est;
        }
    }

    const double toEngine = engineRate / analysisRate;
    for (auto t : bfs)
        a->beats.push_back (refineBeat (mono, (double) t * hop) * toEngine);

    // keep beats strictly increasing
    for (size_t i = 1; i < a->beats.size(); ++i)
        if (a->beats[i] <= a->beats[i - 1] + 0.1 * engineRate)
            a->beats[i] = (double) bfs[i] * hop * toEngine;

    // per-beat features
    const int numBeats = (int) bfs.size();
    const float lowRef = std::max (1.0e-6f, percentile (frames.lowFlux, 0.97f));
    a->beatChroma.resize ((size_t) numBeats);
    a->beatEnergy.resize ((size_t) numBeats);
    a->beatDrumness.resize ((size_t) numBeats);

    for (int b = 0; b < numBeats; ++b)
    {
        const int f0 = bfs[(size_t) b];
        const int f1 = (b + 1 < numBeats) ? bfs[(size_t) b + 1] : std::min (frames.size(), f0 + (int) (frameRate * 60.0 / a->bpm));
        std::array<float, 12> c {};
        double e = 0;
        int count = 0;
        for (int t = f0; t < std::max (f0 + 1, f1) && t < frames.size(); ++t, ++count)
        {
            for (int k = 0; k < 12; ++k) c[(size_t) k] += frames.chroma[(size_t) t][(size_t) k];
            e += frames.energy[(size_t) t];
        }
        float norm = 0;
        for (auto v : c) norm += v * v;
        norm = std::sqrt (norm);
        if (norm > 0) for (auto& v : c) v /= norm;
        a->beatChroma[(size_t) b] = c;
        a->beatEnergy[(size_t) b] = (float) (e / std::max (1, count));

        float low = 0;
        for (int t = f0 - 2; t <= f0 + 2; ++t)
            if (t >= 0 && t < frames.size()) low = std::max (low, frames.lowFlux[(size_t) t]);
        a->beatDrumness[(size_t) b] = std::min (1.5f, low / lowRef);
    }

    // downbeat phase: kicks and harmonic changes tend to land on beat 1
    {
        std::array<double, 4> kick {}, change {};
        std::array<int, 4> count {};
        for (int b = 1; b < numBeats; ++b)
        {
            const int p = b % 4;
            kick[(size_t) p] += a->beatDrumness[(size_t) b];
            change[(size_t) p] += 1.0 - cosineSim (a->beatChroma[(size_t) b], a->beatChroma[(size_t) b - 1]);
            ++count[(size_t) p];
        }
        auto zscore = [] (std::array<double, 4> v)
        {
            const double m = (v[0] + v[1] + v[2] + v[3]) / 4.0;
            double sd = 0;
            for (auto x : v) sd += (x - m) * (x - m);
            sd = std::sqrt (sd / 4.0);
            for (auto& x : v) x = sd > 1.0e-9 ? (x - m) / sd : 0.0;
            return v;
        };
        for (int p = 0; p < 4; ++p)
        {
            kick[(size_t) p] /= std::max (1, count[(size_t) p]);
            change[(size_t) p] /= std::max (1, count[(size_t) p]);
        }
        const auto zk = zscore (kick), zc = zscore (change);
        int best = 0;
        double bestScore = -1.0e9;
        for (int p = 0; p < 4; ++p)
        {
            const double s = zk[(size_t) p] + 1.2 * zc[(size_t) p];
            if (s > bestScore) { bestScore = s; best = p; }
        }
        a->downbeatPhase = best;
    }

    for (int b = a->downbeatPhase; b + 4 < numBeats; b += 4)
        a->barBeat.push_back (b);

    if (a->barBeat.size() < 2)
        return {};

    return a;
}

std::unique_ptr<Analysis> loadAndAnalyse (const juce::File& file, juce::AudioFormatManager& formats,
                                          double engineRate, double minBpm,
                                          const ExitCheck& shouldExit, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Unsupported or unreadable file: " + file.getFileName();
        return {};
    }

    const auto length = (juce::int64) std::min ((double) reader->lengthInSamples, maxSeconds * reader->sampleRate);
    if (length < reader->sampleRate * 4)
    {
        error = "The sample is too short (needs at least 4 seconds).";
        return {};
    }

    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> audio (channels, (int) length);
    reader->read (&audio, 0, (int) length, 0, true, channels > 1);

    auto a = analyse (audio, reader->sampleRate, engineRate, minBpm, shouldExit);
    if (a == nullptr)
    {
        if (! (shouldExit && shouldExit()))
            error = "Could not find a steady beat in this sample.";
        return {};
    }

    a->file = file;
    a->name = file.getFileNameWithoutExtension();
    return a;
}

} // namespace bf

#include "Separator.h"
#include "Analysis.h"
#include "SampleKit.h"
#include "beatflip_demucs.h"

namespace bf
{
namespace separator
{

juce::String modelFileName() { return "ggml-model-htdemucs-4s-f16.bin"; }

juce::URL modelUrl()
{
    return juce::URL ("https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/main/" + modelFileName());
}

juce::int64 modelSizeBytes() { return 83994361; }

juce::File userModelFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("BeatFlip").getChildFile ("models").getChildFile (modelFileName());
}

juce::File findModel()
{
    juce::Array<juce::File> candidates;

    const auto env = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_MODEL", {});
    if (env.isNotEmpty()) candidates.add (juce::File (env));

    // inside the plugin bundle: BeatFlip.vst3/Contents/<arch>/BeatFlip.vst3 -> Contents/Resources
    const auto binary = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    candidates.add (binary.getParentDirectory().getParentDirectory().getChildFile ("Resources").getChildFile (modelFileName()));
    candidates.add (binary.getParentDirectory().getChildFile (modelFileName()));
    candidates.add (userModelFile());

    for (auto& f : candidates)
        if (f.existsAsFile() && f.getSize() > 1000000)
            return f;
    return {};
}

//==============================================================================
static juce::File cacheFolder (const juce::File& sample)
{
    const auto key = sample.getFullPathName() + "|" + juce::String (sample.getSize()) + "|"
                   + juce::String (sample.getLastModificationTime().toMilliseconds());
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("BeatFlip").getChildFile ("stems")
               .getChildFile (juce::String::toHexString (key.hashCode64()));
}

std::shared_ptr<StemSet> loadCached (const juce::File& sample, juce::AudioFormatManager& formats)
{
    const auto dir = cacheFolder (sample);
    if (! dir.isDirectory()) return nullptr;

    auto set = std::make_shared<StemSet>();
    for (int i = 0; i < StemSet::numStems; ++i)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (dir.getChildFile (StemSet::name (i) + ".flac")));
        if (reader == nullptr || reader->lengthInSamples <= 0) return nullptr;
        auto& b = set->stems[(size_t) i];
        b.setSize (2, (int) reader->lengthInSamples);
        reader->read (&b, 0, (int) reader->lengthInSamples, 0, true, true);
        set->sampleRate = reader->sampleRate;
    }
    dir.setLastModificationTime (juce::Time::getCurrentTime());   // keeps it alive in the LRU
    return set;
}

void saveCache (const juce::File& sample, const StemSet& set)
{
    const auto dir = cacheFolder (sample);
    dir.createDirectory();

    juce::FlacAudioFormat flac;
    for (int i = 0; i < StemSet::numStems; ++i)
    {
        const auto f = dir.getChildFile (StemSet::name (i) + ".flac");
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        if (out == nullptr) return;
        const auto& b = set.stems[(size_t) i];
        auto writer = flac.createWriterFor (out, juce::AudioFormatWriterOptions{}
                                                     .withSampleRate (set.sampleRate)
                                                     .withNumChannels (2)
                                                     .withBitsPerSample (24));
        if (writer == nullptr) return;
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    dir.getChildFile ("source.txt").replaceWithText (sample.getFullPathName());

    // keep the 40 most recently used samples
    auto all = dir.getParentDirectory().findChildFiles (juce::File::findDirectories, false);
    std::sort (all.begin(), all.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getLastModificationTime() > b.getLastModificationTime(); });
    for (int i = 40; i < all.size(); ++i)
        all.getReference (i).deleteRecursively();
}

//==============================================================================
std::shared_ptr<StemSet> separate (const juce::File& modelFile,
                                   const juce::AudioBuffer<float>& audio, double audioRate,
                                   const std::function<bool (float)>& progress,
                                   juce::String& error)
{
    // 44.1 kHz stereo for the model
    juce::AudioBuffer<float> in (2, audio.getNumSamples());
    for (int ch = 0; ch < 2; ++ch)
        in.copyFrom (ch, 0, audio, std::min (ch, audio.getNumChannels() - 1), 0, audio.getNumSamples());
    if (std::abs (audioRate - bfdemucs::sampleRate) > 0.5)
        in = resample (in, audioRate, bfdemucs::sampleRate);

    if (progress && ! progress (0.0f)) { error = "Cancelled"; return nullptr; }

    std::string err;
    auto model = bfdemucs::loadModel (modelFile.getFullPathName().toStdString(), err);
    if (model == nullptr)
    {
        error = err;
        return nullptr;
    }

    // ~1.2 GB of RAM per worker thread: stay well inside the machine's memory
    const int memMB = juce::SystemStats::getMemorySizeInMegabytes();
    const int byMemory = memMB > 0 ? std::max (1, (memMB - 6000) / 1400) : 2;
    // at most half of the cores (and 4): the DAW stays responsive while it runs
    int threads = juce::jlimit (1, 4, std::min (juce::SystemStats::getNumCpus() / 2, byMemory));
    if (const auto forced = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_SEPARATION_THREADS", {}).getIntValue(); forced > 0)
        threads = forced;
    std::vector<std::vector<float>> out;
    const bool ok = bfdemucs::separate (*model, in.getReadPointer (0), in.getReadPointer (1), in.getNumSamples(),
                                        threads, out, progress, err);
    model.reset();
    if (! ok)
    {
        error = err;
        return nullptr;
    }

    auto set = std::make_shared<StemSet>();
    set->sampleRate = audioRate;
    for (int s = 0; s < StemSet::numStems; ++s)
    {
        juce::AudioBuffer<float> b (2, in.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            b.copyFrom (ch, 0, out[(size_t) (s * 2 + ch)].data(), in.getNumSamples());
        if (std::abs (audioRate - bfdemucs::sampleRate) > 0.5)
            b = resample (b, bfdemucs::sampleRate, audioRate);

        // exactly the length of the source
        auto& dst = set->stems[(size_t) s];
        dst.setSize (2, audio.getNumSamples());
        dst.clear();
        for (int ch = 0; ch < 2; ++ch)
            dst.copyFrom (ch, 0, b, ch, 0, std::min (b.getNumSamples(), dst.getNumSamples()));
    }
    return set;
}

//==============================================================================
std::shared_ptr<const Analysis> attachStems (const Analysis& a, std::shared_ptr<const StemSet> stemsIn)
{
    auto out = std::make_shared<Analysis> (a);
    if (stemsIn == nullptr) return out;

    std::shared_ptr<const StemSet> stems = stemsIn;
    if (std::abs (stemsIn->sampleRate - a.sampleRate) > 0.5 || stemsIn->stems[0].getNumSamples() != a.audio.getNumSamples())
    {
        auto fixed = std::make_shared<StemSet>();
        fixed->sampleRate = a.sampleRate;
        for (int s = 0; s < StemSet::numStems; ++s)
        {
            auto b = std::abs (stemsIn->sampleRate - a.sampleRate) > 0.5
                         ? resample (stemsIn->stems[(size_t) s], stemsIn->sampleRate, a.sampleRate)
                         : stemsIn->stems[(size_t) s];
            auto& dst = fixed->stems[(size_t) s];
            dst.setSize (2, a.audio.getNumSamples());
            dst.clear();
            for (int ch = 0; ch < 2; ++ch)
                dst.copyFrom (ch, 0, b, std::min (ch, b.getNumChannels() - 1), 0, std::min (b.getNumSamples(), dst.getNumSamples()));
        }
        stems = fixed;
    }
    out->stems = stems;

    // drum presence per beat straight from the drum stem: share of the energy that is drums
    const auto& drums = stems->stems[StemSet::drums];
    const int n = a.audio.getNumSamples();
    for (size_t b = 0; b < a.beats.size(); ++b)
    {
        const int s0 = juce::jlimit (0, n, (int) a.beats[b]);
        const int s1 = juce::jlimit (0, n, b + 1 < a.beats.size() ? (int) a.beats[b + 1] : s0 + (int) (a.sampleRate * 0.5));
        if (s1 <= s0) continue;
        double ed = 0, et = 0;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* d = drums.getReadPointer (ch);
            const float* m = a.audio.getReadPointer (std::min (ch, a.audio.getNumChannels() - 1));
            for (int i = s0; i < s1; ++i) { ed += (double) d[i] * d[i]; et += (double) m[i] * m[i]; }
        }
        const float share = et > 1.0e-9 ? (float) (ed / et) : 0.0f;
        out->beatDrumness[b] = juce::jlimit (0.0f, 1.5f, share * 2.0f);
    }

    out->sampleKit = extractSampleKit (drums, a.sampleRate);
    return out;
}

} // namespace separator
} // namespace bf

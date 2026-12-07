// BeatFlipCli: tests the engine without a DAW.
//   BeatFlipCli make-test <out.wav> <bpm> <seconds> [offsetSeconds]
//   BeatFlipCli run <in-audio> <outDir> [seed] [beat|chops] [kit] [bpm]

#include "Engine/Analysis.h"
#include "Engine/Generator.h"
#include "Engine/Export.h"
#include "Engine/DrumSynth.h"
#include <iostream>
#include <cmath>

using namespace bf;

static int makeTest (const juce::File& out, double bpm, double seconds, double offset)
{
    const double sr = 44100;
    const int n = (int) (sr * seconds);
    juce::AudioBuffer<float> b (2, n);
    b.clear();

    // chord progression (one chord per bar) + bass + simple drums, starting after `offset`
    const double spb = 60.0 / bpm * sr;
    const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 }, { 52, 55, 59 } };
    juce::Random rng (3);
    for (int i = 0; i < n; ++i)
    {
        const double t = i - offset * sr;
        if (t < 0) continue;
        const int beat = (int) (t / spb);
        const int bar = beat / 4;
        const double inBeat = (t - beat * spb) / sr;
        const auto& c = chords[bar % 4];
        float s = 0;
        for (int k = 0; k < 3; ++k)
        {
            const double f = 440.0 * std::pow (2.0, (c[k] - 69) / 12.0);
            s += 0.12f * (float) (std::sin (2 * M_PI * f * t / sr) * (0.6 + 0.4 * std::exp (-inBeat * 3)));
        }
        const double bf = 440.0 * std::pow (2.0, (c[0] - 24 - 69) / 12.0);
        s += 0.2f * (float) std::sin (2 * M_PI * bf * t / sr);
        const int b4 = beat % 4;
        if (b4 == 0 || b4 == 2) s += 0.6f * (float) (std::sin (2 * M_PI * 55 * inBeat) * std::exp (-inBeat * 18));
        if (b4 == 1 || b4 == 3) s += 0.35f * (rng.nextFloat() * 2 - 1) * (float) std::exp (-inBeat * 25);
        b.setSample (0, i, s);
        b.setSample (1, i, s);
    }
    return writeWav (out, b, sr, 0, 0) ? 0 : 1;
}

static int run (const juce::File& in, const juce::File& outDir, juce::uint32 seed, Mode mode, int kit, int bpm)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << "analysis failed: " << error << "\n"; return 1; }
    auto t1 = juce::Time::getMillisecondCounterHiRes();
    std::cout << "analysis: " << (t1 - t0) << " ms, bpm " << a->bpm << ", beats " << a->beats.size()
              << ", bars " << a->numBars() << ", downbeat phase " << a->downbeatPhase << "\n";
    std::cout << "first beats (s):";
    for (size_t i = 0; i < std::min<size_t> (10, a->beats.size()); ++i) std::cout << " " << a->beats[i] / a->sampleRate;
    std::cout << "\nfirst bars (s):";
    for (int i = 0; i < std::min (6, a->numBars()); ++i) std::cout << " " << a->beats[(size_t) a->barBeat[(size_t) i]] / a->sampleRate;
    std::cout << "\n";

    GenParams p;
    p.seed = seed;
    p.mode = mode;
    p.kit = kit;
    p.bpm = bpm;
    auto r = generate (*a, p, {});
    auto t2 = juce::Time::getMillisecondCounterHiRes();
    if (r == nullptr) { std::cerr << "generation failed\n"; return 1; }
    std::cout << "generate: " << (t2 - t1) << " ms, bpm " << r->bpm << ", kit " << r->kit << " (" << DrumKit::kitName (r->kit)
              << "), bars " << r->numBars << ", chops " << r->chopList.size() << ", uses " << r->uses.size() << "\nsections:";
    for (auto& s : r->sections) std::cout << " " << s.letter << "@" << s.startBar + 1;
    std::cout << "\nbeat peak " << r->beat.getMagnitude (0, r->beat.getNumSamples())
              << " rms " << r->beat.getRMSLevel (0, 0, r->beat.getNumSamples()) << "\n";

    for (auto s : { Stem::beat, Stem::noDrums, Stem::chops, Stem::chopsMidi })
    {
        auto f = writeStem (*r, s, outDir, a->name + " #" + juce::String ((int) seed));
        std::cout << "wrote " << f.getFullPathName() << " (" << f.getSize() << " bytes)\n";
    }
    return 0;
}

int main (int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args[0] == "make-test" && args.size() >= 4)
        return makeTest (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]), args[2].getDoubleValue(),
                         args[3].getDoubleValue(), args.size() > 4 ? args[4].getDoubleValue() : 0.0);

    if (args[0] == "run" && args.size() >= 3)
        return run (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                    juce::File::getCurrentWorkingDirectory().getChildFile (args[2]),
                    args.size() > 3 ? (juce::uint32) args[3].getIntValue() : 1u,
                    args[4] == "chops" ? Mode::chops : Mode::beat,
                    args.size() > 5 ? args[5].getIntValue() : 0,
                    args.size() > 6 ? args[6].getIntValue() : 0);

    std::cout << "usage:\n  BeatFlipCli make-test <out.wav> <bpm> <seconds> [offset]\n"
                 "  BeatFlipCli run <in> <outDir> [seed] [beat|chops] [kit] [bpm]\n";
    return 2;
}

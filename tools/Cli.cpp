// BeatFlipCli: tests the engine without a DAW.
//   BeatFlipCli make-test <out.wav> <bpm> <seconds> [offsetSeconds]
//   BeatFlipCli run <in-audio> <outDir> [seed] [beat|chops] [kit] [bpm]

#include "Engine/Analysis.h"
#include "Engine/Generator.h"
#include "Engine/Export.h"
#include "Engine/DrumSynth.h"
#include <iostream>
#include <set>
#include <iterator>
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

static int run (const juce::File& in, const juce::File& outDir, juce::uint32 seed, Mode mode, int kit, int bpm, float lab)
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
    p.drumSeed = seed * 3 + 1;
    for (int i = 0; i < Lab::numParams; ++i) p.lab[i] = lab;
    auto r = generate (*a, p, {});
    auto t2 = juce::Time::getMillisecondCounterHiRes();
    if (r == nullptr) { std::cerr << "generation failed\n"; return 1; }
    std::cout << "generate: " << (t2 - t1) << " ms, bpm " << r->bpm << ", kit " << r->kit << " (" << DrumKit::kitName (r->kit)
              << "), bars " << r->numBars << ", chops " << r->chopList.size() << ", uses " << r->uses.size() << ", groove " << r->grooveName << ", fx slots " << r->numFxSlots << ", drum hits " << r->drumEvents.size() << "\nsections:";
    for (auto& s : r->sections) std::cout << " " << s.letter << "@" << s.startBar + 1;
    std::cout << "\nbeat peak " << r->beat.getMagnitude (0, r->beat.getNumSamples())
              << " rms " << r->beat.getRMSLevel (0, 0, r->beat.getNumSamples()) << "\n";

    for (auto s : { Stem::beat, Stem::noDrums, Stem::drums, Stem::chops, Stem::chopsMidi, Stem::drumsMidi })
    {
        auto f = writeStem (*r, s, outDir, a->name + " #" + juce::String ((int) seed));
        std::cout << "wrote " << f.getFullPathName() << " (" << f.getSize() << " bytes)\n";
    }
    return 0;
}

// Measures how different consecutive generations are.
static int variety (const juce::File& in, int n, bool novelty)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }

    std::vector<std::vector<int>> grids;       // first 2 bars of drums as a 16th grid (voice*32+step)
    std::vector<int> aStarts;
    std::vector<int> recent;
    std::set<juce::String> kickBars;
    for (int i = 0; i < n; ++i)
    {
        GenParams p;
        p.seed = (juce::uint32) (1000 + i * 7);
        p.drumSeed = (juce::uint32) (5000 + i * 13);
        if (novelty) p.avoidBars = recent;
        auto r = generate (*a, p, {});
        if (r == nullptr) continue;
        std::vector<int> grid;
        juce::String kicks;
        for (auto& e : r->drumEvents)
        {
            const int step = (int) std::lround (e.time / (r->samplesPerBeat / 4));
            if (step < 32) grid.push_back (e.voice * 32 + step);
            if (step < 16 && e.voice == 0) kicks << step << ",";
        }
        std::sort (grid.begin(), grid.end());
        grid.erase (std::unique (grid.begin(), grid.end()), grid.end());
        grids.push_back (grid);
        kickBars.insert (kicks);
        aStarts.push_back (r->usedSegmentBars.empty() ? -1 : r->usedSegmentBars.front());
        for (int b : r->usedSegmentBars) recent.push_back (b);
        while (recent.size() > 12) recent.erase (recent.begin());
    }

    double jac = 0;
    int pairs = 0;
    for (size_t i = 1; i < grids.size(); ++i)
    {
        std::vector<int> inter, uni;
        std::set_intersection (grids[i].begin(), grids[i].end(), grids[i - 1].begin(), grids[i - 1].end(), std::back_inserter (inter));
        std::set_union (grids[i].begin(), grids[i].end(), grids[i - 1].begin(), grids[i - 1].end(), std::back_inserter (uni));
        if (! uni.empty()) { jac += (double) inter.size() / uni.size(); ++pairs; }
    }
    int sameA = 0;
    for (size_t i = 1; i < aStarts.size(); ++i) if (aStarts[i] == aStarts[i - 1]) ++sameA;
    std::set<int> uniqueA (aStarts.begin(), aStarts.end());
    std::cout << "generations " << grids.size() << ", sample bars " << a->numBars()
              << "\ndrum grid similarity (consecutive, Jaccard): " << (pairs ? jac / pairs : 0)
              << "\nunique kick bars: " << kickBars.size()
              << "\nunique A-loop sources: " << uniqueA.size() << ", same A as previous: " << sameA << "\n";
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
                    args.size() > 6 ? args[6].getIntValue() : 0,
                    args.size() > 7 ? (float) args[7].getDoubleValue() : 0.0f);

    if (args[0] == "variety" && args.size() >= 2)
        return variety (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                        args.size() > 2 ? args[2].getIntValue() : 30, args[3] != "off");

    std::cout << "usage:\n  BeatFlipCli make-test <out.wav> <bpm> <seconds> [offset]\n"
                 "  BeatFlipCli run <in> <outDir> [seed] [beat|chops] [kit] [bpm]\n";
    return 2;
}

// BeatFlipCli: tests the engine without a DAW.
//   BeatFlipCli make-test <out.wav> <bpm> <seconds> [offsetSeconds]
//   BeatFlipCli run <in-audio> <outDir> [seed] [beat|chops] [kit] [bpm]

#include "Engine/Analysis.h"
#include "Engine/Generator.h"
#include "Engine/Export.h"
#include "Engine/DrumSynth.h"
#include "Engine/Separator.h"
#include "Engine/Taste.h"
#include "Engine/UserKits.h"
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <set>
#include <iterator>
#include <cmath>

using namespace bf;

/** The kits in the user's kit folder (BeatFlip has no built-in drums). */
static const CustomKitList* cliKits()
{
    static CustomKitList kits = []
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        CustomKitList k;
        for (auto& info : userkits::scan()) k.push_back (userkits::load (info, fm));
        return k;
    }();
    return &kits;
}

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
    auto r = generate (*a, p, {}, nullptr, cliKits());
    auto t2 = juce::Time::getMillisecondCounterHiRes();
    if (r == nullptr) { std::cerr << "generation failed\n"; return 1; }
    std::cout << "generate: " << (t2 - t1) << " ms, drive " << r->busDriveDb << " dB, bpm " << r->bpm << ", kit " << r->kit << " (" << DrumKit::kitName (r->kit)
              << "), bars " << r->numBars << ", chops " << r->chopList.size() << ", uses " << r->uses.size() << ", groove " << r->grooveName << ", fx slots " << r->numFxSlots << ", drum hits " << r->drumEvents.size() << "\nsections:";
    for (auto& s : r->sections) std::cout << " " << s.letter << "@" << s.startBar + 1;
    if (juce::SystemStats::getEnvironmentVariable ("BEATFLIP_CHOP_REPORT", {}).isNotEmpty())
    {
        std::cout << "\npads:";
        for (auto& c : r->chopList) std::cout << " [" << juce::String (c.srcStart / a->sampleRate, 3) << "s +" << juce::String (c.srcLength / a->sampleRate, 2) << "s]";
        std::cout << "\nfirst 4 bars (16th step:pad):";
        const double stepLen = r->samplesPerBeat / 4.0;
        for (auto& u : r->uses)
        {
            if (u.outStart >= 64 * stepLen) break;
            const int step = (int) std::lround (u.outStart / stepLen);
            std::cout << (step % 16 == 0 ? "\n  |" : " ") << step % 16 << ":" << u.chop;
        }
    }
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
        auto r = generate (*a, p, {}, nullptr, cliKits());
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

// AI stem separation + sample kit + one beat that uses them.
static int separateCmd (const juce::File& in, const juce::File& outDir)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }
    const auto model = separator::findModel();
    if (! model.existsAsFile()) { std::cerr << "model not found (set BEATFLIP_MODEL)\n"; return 1; }

    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    int lastPct = -10;
    auto cachedStems = separator::loadCached (in, fm);
    auto stems = cachedStems != nullptr ? cachedStems : separator::separate (model, a->audio, a->sampleRate, [&] (float p)
    {
        const int pct = (int) (p * 100);
        if (pct >= lastPct + 10) { std::cout << "  " << pct << "%" << std::endl; lastPct = pct; }
        return true;
    }, error);
    const auto t1 = juce::Time::getMillisecondCounterHiRes();
    if (stems == nullptr) { std::cerr << "separation failed: " << error << "\n"; return 1; }
    const double secs = a->audio.getNumSamples() / a->sampleRate;
    std::cout << "separation: " << (t1 - t0) / 1000.0 << " s for " << secs << " s of audio ("
              << (t1 - t0) / 1000.0 / secs << " x realtime)\n";

    separator::saveCache (in, *stems);   // the plugin will find these stems instantly
    outDir.createDirectory();
    double total = 0;
    std::array<double, StemSet::numStems> e {};
    for (int s = 0; s < StemSet::numStems; ++s)
    {
        const auto& b = stems->stems[(size_t) s];
        for (int ch = 0; ch < 2; ++ch) { const auto r = b.getRMSLevel (ch, 0, b.getNumSamples()); e[(size_t) s] += r * r; }
        total += e[(size_t) s];
        writeWav (outDir.getChildFile ("stem_" + StemSet::name (s) + ".wav"), b, a->sampleRate, 0, 0);
    }
    // reconstruction error: sum of stems vs input
    double err = 0, ref = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < a->audio.getNumSamples(); ++i)
        {
            float sum = 0;
            for (auto& st : stems->stems) sum += st.getSample (ch, i);
            const float x = a->audio.getSample (std::min (ch, a->audio.getNumChannels() - 1), i);
            err += (double) (sum - x) * (sum - x);
            ref += (double) x * x;
        }
    std::cout << "energy share:";
    for (int s = 0; s < StemSet::numStems; ++s) std::cout << " " << StemSet::name (s) << " " << juce::String (100.0 * e[(size_t) s] / total, 1) << "%";
    std::cout << "\nreconstruction SNR: " << juce::String (10.0 * std::log10 (ref / std::max (1e-12, err)), 1) << " dB\n";

    const auto t2 = juce::Time::getMillisecondCounterHiRes();
    auto withStems = separator::attachStems (*a, stems);
    const auto t3 = juce::Time::getMillisecondCounterHiRes();
    std::cout << "attach + sample kit: " << (t3 - t2) << " ms, one-shots found: " << withStems->sampleKit->numFound() << " (";
    const char* vn[] = { "kick", "snare", "hat", "open hat", "rim" };
    for (int v = 0; v < 5; ++v)
    {
        const auto& snd = withStems->sampleKit->sounds[(size_t) v];
        std::cout << vn[v] << (snd.getNumSamples() > 0 ? " " + juce::String (1000.0 * snd.getNumSamples() / a->sampleRate, 0) + "ms" : " -") << (v < 4 ? ", " : "");
        if (snd.getNumSamples() > 0) writeWav (outDir.getChildFile (juce::String ("oneshot_") + vn[v] + ".wav"), snd, a->sampleRate, 0, 0);
    }
    std::cout << ")\n";
    float drumBefore = 0, drumAfter = 0;
    for (auto d : a->beatDrumness) drumBefore += d;
    for (auto d : withStems->beatDrumness) drumAfter += d;
    std::cout << "mean drumness per beat: before " << drumBefore / a->beatDrumness.size() << ", from drum stem " << drumAfter / withStems->beatDrumness.size() << "\n";

    for (int k : { 0 })
    {
        GenParams p;
        p.seed = 7; p.drumSeed = 11; p.kit = k;
        auto r = generate (*withStems, p, {}, nullptr, cliKits());
        if (r == nullptr) { std::cerr << "generation failed\n"; return 1; }
        std::cout << "beat: source " << r->sourceName << ", kit " << DrumKit::kitName (r->kit) << ", groove " << r->grooveName << "\n";
        writeStem (*r, Stem::beat, outDir, "beat_kit" + juce::String (k));
    }
    return 0;
}

// Simulated user with a hidden taste: does the profile learn it, and does variety survive?
static int tasteSim (const juce::File& in, int n, float amount)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }

    // the hidden taste: lazy groove, kit 3, euclidean or 3-3-2 hats, AABA or ABAB form
    auto utility = [] (const std::map<juce::String, int>& d)
    {
        int u = 0;
        if (d.at ("groove") == (int) Groove::lazy) ++u;
        if (d.at ("kit") == 3) ++u;
        if (d.at ("hats") == 5 || d.at ("hats") == 6) ++u;
        if (d.at ("structure") == 2 || d.at ("structure") == 3) ++u;
        return u;
    };

    const int reps = 4;
    for (float amt : { 0.0f, 0.5f, amount })
    {
        std::vector<double> blockRate ((size_t) (n / 10), 0.0);
        double combos = 0, aSources = 0;
        Taste last;
        for (int rep = 0; rep < reps; ++rep)
        {
            Taste taste;
            std::set<juce::String> combosLate;
            std::set<int> aLate;
            for (int i = 0; i < n; ++i)
            {
                GenParams p;
                p.seed = (juce::uint32) (100 + i * 17 + rep * 100003);
                p.drumSeed = (juce::uint32) (900 + i * 29 + rep * 7919);
                p.taste = amt;
                auto r = generate (*a, p, {}, &taste, cliKits());
                if (r == nullptr) continue;
                const auto& d = r->params.decisions;
                const int u = utility (d);
                const bool like = u >= 2;
                if (i / 10 < (int) blockRate.size()) blockRate[(size_t) (i / 10)] += like ? 1.0 : 0.0;
                taste.reward (d, like ? 1.0f : (u == 0 ? -1.0f : -0.3f));
                if (i >= n - 20)
                {
                    combosLate.insert (juce::String (d.at ("kit")) + "/" + juce::String (d.at ("groove")) + "/" + juce::String (d.at ("hats")) + "/" + juce::String (d.at ("structure")));
                    aLate.insert (d.at ("bar.A"));
                }
            }
            combos += (double) combosLate.size() / reps;
            aSources += (double) aLate.size() / reps;
            last = taste;
        }
        std::cout << "taste amount " << amt << ": like rate per block of 10 (mean of " << reps << " runs):";
        for (auto b : blockRate) std::cout << " " << juce::roundToInt (100.0 * b / (10.0 * reps)) << "%";
        std::cout << "\n  last 20 beats: unique kit/groove/hats/form combos " << combos << " of 20, unique A sources " << aSources << "\n";
        if (amt > 0.6f)
            juce::File::getCurrentWorkingDirectory().getChildFile ("taste_sim.json").replaceWithText (juce::JSON::toString (last.toVar()));
        if (amt > 0.6f)
            for (auto& ins : last.insights (8))
                std::cout << "  " << (ins.score > 0 ? "+ " : "- ") << ins.text << " (" << juce::String (ins.score, 2) << ")\n";
    }
    return 0;
}

// A recalled beat must not depend on the taste profile at recall time.
static int recallTest (const juce::File& in)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }
    Taste taste;
    juce::Random rng (5);
    int same = 0, total = 0;
    for (int i = 0; i < 12; ++i)
    {
        GenParams p;
        p.seed = (juce::uint32) (40 + i);
        p.drumSeed = (juce::uint32) (90 + i);
        p.taste = 1.0f;
        auto r1 = generate (*a, p, {}, &taste, cliKits());
        taste.reward (r1->params.decisions, rng.nextFloat() * 2 - 1);   // the taste changes
        auto stored = GenParams::fromVar (juce::JSON::parse (juce::JSON::toString (r1->params.toVar())));
        Taste other;   // completely different profile at recall time
        auto r2 = generate (*a, stored, {}, &other, cliKits());
        bool equal = r1->beat.getNumSamples() == r2->beat.getNumSamples();
        for (int ch = 0; equal && ch < 2; ++ch)
            for (int n = 0; n < r1->beat.getNumSamples(); ++n)
                if (r1->beat.getSample (ch, n) != r2->beat.getSample (ch, n)) { equal = false; break; }
        same += equal ? 1 : 0;
        ++total;
    }
    std::cout << "recall identical: " << same << " of " << total << "\n";
    return same == total ? 0 : 1;
}

/** Imports a folder of one-shots as a kit, reports how every file was sorted, then generates
    beats with it (forced and in the automatic choice). */
static int kitTest (const juce::File& folder, const juce::File& sample, const juce::File& outDir)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    for (auto& f : folder.findChildFiles (juce::File::findFiles, true))
        if (userkits::isAudioFile (f))
            std::cout << f.getFileName() << " -> by name " << userkits::voiceFolder (userkits::voiceFromName (f.getFileNameWithoutExtension()))
                      << ", final " << userkits::voiceFolder (userkits::classifyFile (f, fm)) << "\n";
    int imported = 0;
    const auto kitDir = userkits::importFolder (folder, fm, imported);
    std::cout << "imported " << imported << " sounds into " << kitDir.getFullPathName() << "\n";
    if (! kitDir.isDirectory()) return 1;

    CustomKitList kits;
    int id = 0;
    for (auto& info : userkits::scan())
    {
        auto k = userkits::load (info, fm);
        std::cout << "kit '" << info.name << "' id " << info.id << ":";
        for (int v = 0; v < userkits::numVoices; ++v) std::cout << " " << userkits::voiceFolder (v) << "=" << k->sounds[(size_t) v].size();
        std::cout << "\n";
        if (info.folder == kitDir) id = info.id;
        kits.push_back (k);
    }

    juce::String error;
    auto a = loadAndAnalyse (sample, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }
    outDir.createDirectory();

    GenParams p;
    p.seed = 7; p.drumSeed = 11; p.kit = id;
    auto r = generate (*a, p, {}, nullptr, &kits);
    std::cout << "forced: kit " << r->kit << " (" << describeDecision ("kit", r->kit) << ")\n";
    writeWav (outDir.getChildFile ("user_kit_beat.wav"), r->beat, r->sampleRate, 0, 0);

    int chosen = 0;
    for (int i = 0; i < 60; ++i)
    {
        GenParams q;
        q.seed = (juce::uint32) i; q.drumSeed = (juce::uint32) (1000 + i);
        if (generate (*a, q, {}, nullptr, &kits)->kit >= userkits::firstUserKitId) ++chosen;
    }
    std::cout << "automatic choice used a user kit in " << chosen << " of 60 beats\n";

    // recall without any kit: the beat comes back without drums instead of failing
    auto r2 = generate (*a, r->params, {}, nullptr, nullptr);
    std::cout << "recall without the kit: kit " << r2->kit << ", no kit flag " << r2->noKit << "\n";
    return r->kit == id ? 0 : 1;
}

/** How unevenly the detected beats are spaced: with per-half-beat playback this was a speed
    (pitch) change on every half beat. */
static int jitter (const juce::File& in)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }
    const double period = 60.0 * a->sampleRate / a->bpm;
    double sum = 0, mx = 0;
    int n = 0;
    for (size_t i = 1; i < a->beats.size(); ++i)
    {
        const double dev = std::abs ((a->beats[i] - a->beats[i - 1]) / period - 1.0);
        sum += dev; mx = std::max (mx, dev); ++n;
    }
    // speed error of a half beat ~ deviation of the half-beat length
    std::cout << in.getFileName() << ": bpm " << a->bpm << ", beats " << a->beats.size()
              << ", mean speed error per beat " << 100.0 * sum / std::max (1, n) << " % (max " << 100.0 * mx << " %)"
              << " = about " << 1200.0 * std::log2 (1.0 + sum / std::max (1, n)) << " cents\n";
    return 0;
}

/** Checks PITCH: dominant frequency of the no-drums stem against pitch 0, in TAPE and KEY mode. */
static int pitchTest (const juce::File& in)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::String error;
    auto a = loadAndAnalyse (in, fm, 44100.0, 70.0, {}, error);
    if (a == nullptr) { std::cerr << error << "\n"; return 1; }

    // averaged magnitude spectrum on a log-frequency axis (10-cent bins, 60 Hz .. 4 kHz)
    auto logSpectrum = [] (const juce::AudioBuffer<float>& b, double sr)
    {
        constexpr int order = 14, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> acc (size / 2, 0.0f), buf (2 * size);
        for (int start = size; start + size < b.getNumSamples(); start += size / 2)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            for (int i = 0; i < size; ++i)
                buf[(size_t) i] = (b.getSample (0, start + i) + b.getSample (1, start + i)) * (0.5f - 0.5f * std::cos (6.2831853f * i / size));
            fft.performFrequencyOnlyForwardTransform (buf.data());
            for (int k = 0; k < size / 2; ++k) acc[(size_t) k] += buf[(size_t) k];
        }
        const int bins = (int) (1200.0 * std::log2 (4000.0 / 60.0) / 10.0);
        std::vector<double> out ((size_t) bins);
        for (int q = 0; q < bins; ++q)
        {
            const double f = 60.0 * std::pow (2.0, q * 10.0 / 1200.0);
            const double k = f * size / sr;
            const int k0 = (int) k;
            const double fr = k - k0;
            out[(size_t) q] = std::log1p (acc[(size_t) k0] * (1 - fr) + acc[(size_t) k0 + 1] * fr);
        }
        double m = 0;
        for (auto v : out) m += v;
        m /= (double) bins;
        for (auto& v : out) v -= m;
        return out;
    };
    // pitch difference in semitones = shift (in 10-cent bins) with the best correlation
    auto shiftSt = [] (const std::vector<double>& a, const std::vector<double>& b)
    {
        int best = 0;
        double bestC = -1.0e30;
        for (int d = -120; d <= 120; ++d)
        {
            double c = 0;
            for (int q = 0; q < (int) a.size(); ++q)
                if (q + d >= 0 && q + d < (int) b.size()) c += a[(size_t) q] * b[(size_t) (q + d)];
            if (c > bestC) { bestC = c; best = d; }
        }
        return best * 0.1;
    };

    GenParams p;
    p.seed = 3; p.drumSeed = 5; p.drums = DrumsMode::none; p.mode = Mode::beat; p.loopBars = 4; p.structure = 7;
    auto base = generate (*a, p, {}, nullptr, cliKits());
    const auto s0 = logSpectrum (base->noDrums, base->sampleRate);
    std::cout << "pitch 0: bpm " << base->bpm << "\n";
    int bad = 0;
    for (bool key : { false, true })
        for (float st : { -3.0f, 2.0f, 5.0f })
        {
            auto q = p;
            q.pitch = st;
            q.pitchKeepsTempo = key;
            auto t0 = juce::Time::getMillisecondCounterHiRes();
            auto r = generate (*a, q, {}, nullptr, cliKits());
            auto t1 = juce::Time::getMillisecondCounterHiRes();
            const double got = shiftSt (s0, logSpectrum (r->noDrums, r->sampleRate));
            std::cout << (key ? "KEY " : "TAPE") << " " << st << " st: measured " << got << " st, bpm " << r->bpm
                      << ", length " << r->noDrums.getNumSamples() / r->sampleRate << " s, " << (t1 - t0) << " ms\n";
            if (std::abs (got - st) > 0.35) ++bad;
        }
    return bad == 0 ? 0 : 1;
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

    if (args[0] == "separate" && args.size() >= 3)
        return separateCmd (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                            juce::File::getCurrentWorkingDirectory().getChildFile (args[2]));

    if (args[0] == "recall-test" && args.size() >= 2)
        return recallTest (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));

    if (args[0] == "taste-sim" && args.size() >= 2)
        return tasteSim (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                         args.size() > 2 ? args[2].getIntValue() : 80,
                         args.size() > 3 ? (float) args[3].getDoubleValue() : 0.6f);

    if (args[0] == "pitch-test" && args.size() >= 2)
        return pitchTest (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));

    if (args[0] == "jitter" && args.size() >= 2)
        return jitter (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));

    if (args[0] == "kit-test" && args.size() >= 4)
        return kitTest (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                        juce::File::getCurrentWorkingDirectory().getChildFile (args[2]),
                        juce::File::getCurrentWorkingDirectory().getChildFile (args[3]));

    std::cout << "usage:\n  BeatFlipCli make-test <out.wav> <bpm> <seconds> [offset]\n"
                 "  BeatFlipCli run <in> <outDir> [seed] [beat|chops] [kit] [bpm]\n";
    return 2;
}

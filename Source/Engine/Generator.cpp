#include "Generator.h"
#include "DrumSynth.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace bf
{

//==============================================================================
juce::var GenParams::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("mode", (int) mode);
    o->setProperty ("drums", (int) drums);
    o->setProperty ("kit", kit);
    o->setProperty ("bpm", bpm);
    o->setProperty ("loopBars", loopBars);
    o->setProperty ("variation", variation);
    o->setProperty ("structure", structure);
    o->setProperty ("totalBars", totalBars);
    o->setProperty ("stereo", stereo);
    o->setProperty ("swing", swing);
    o->setProperty ("lowCut", lowCut);
    o->setProperty ("ducking", ducking);
    o->setProperty ("seed", (juce::int64) seed);
    return juce::var (o);
}

GenParams GenParams::fromVar (const juce::var& v)
{
    GenParams p;
    if (! v.isObject()) return p;
    auto get = [&] (const char* name, const juce::var& def) { return v.hasProperty (name) ? v[name] : def; };
    p.mode      = (Mode) juce::jlimit (0, 1, (int) get ("mode", 0));
    p.drums     = (DrumsMode) juce::jlimit (0, 2, (int) get ("drums", 0));
    p.kit       = (int) get ("kit", 0);
    p.bpm       = (int) get ("bpm", 0);
    p.loopBars  = (int) get ("loopBars", 0);
    p.variation = (int) get ("variation", 8);
    p.structure = (int) get ("structure", 0);
    p.totalBars = (int) get ("totalBars", 32);
    p.stereo    = (bool) get ("stereo", true);
    p.swing     = (int) get ("swing", 0);
    p.lowCut    = (bool) get ("lowCut", true);
    p.ducking   = (bool) get ("ducking", true);
    p.seed      = (juce::uint32) (juce::int64) get ("seed", 1);
    return p;
}

juce::StringArray structureNames()
{
    return { "Auto", "ABAC", "AABA", "ABAB", "ABCA", "AABB", "A" };
}

//==============================================================================
namespace
{
    float cosineSim (const std::array<float, 12>& a, const std::array<float, 12>& b)
    {
        float dot = 0, na = 0, nb = 0;
        for (size_t i = 0; i < 12; ++i) { dot += a[i] * b[i]; na += a[i] * a[i]; nb += b[i] * b[i]; }
        if (na <= 1.0e-12f || nb <= 1.0e-12f) return 0.0f;
        return dot / std::sqrt (na * nb);
    }

    inline float hermite (const float* d, int len, double pos)
    {
        const int i = (int) std::floor (pos);
        const float f = (float) (pos - i);
        auto at = [&] (int k) { return (k >= 0 && k < len) ? d[k] : 0.0f; };
        const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    int weightedPick (std::vector<std::pair<int, float>> items, int topK, juce::Random& rng)
    {
        if (items.empty()) return -1;
        std::sort (items.begin(), items.end(), [] (auto& a, auto& b) { return a.second > b.second; });
        const int k = std::min (topK, (int) items.size());
        const float floorVal = items[(size_t) k - 1].second;
        float total = 0;
        for (int i = 0; i < k; ++i) total += items[(size_t) i].second - floorVal + 0.05f;
        float r = rng.nextFloat() * total;
        for (int i = 0; i < k; ++i)
        {
            r -= items[(size_t) i].second - floorVal + 0.05f;
            if (r <= 0) return items[(size_t) i].first;
        }
        return items[(size_t) k - 1].first;
    }

    struct Segment
    {
        int startBar = 0;
        float score = 0;
        std::array<float, 12> chroma {};
    };

    //==========================================================================
    // Drum programming
    struct DrumPattern
    {
        // two bars of sixteen steps, velocity 0 = no hit
        std::array<float, 32> kick {}, snare {}, hat {}, open {}, rim {};
    };

    const char* kitKicks[] =
    {
        "x.........x.....", "x.......x.x.....", "x......x..x.....", "x.x.......x..x..",
        "x.....x...x.....", "x........xx.....", "x.....x.x.......", "x..x......x.....",
        "x.........x..x..",
    };

    const char* breakKicks[] =
    {
        "x.x.......x..x..", "x..x..x...x.....", "x.x...x...x.x...", "x......x.xx.....",
        "x.x.......xx....",
    };

    template <size_t N>
    const char* pickFrom (const char* (&bank)[N], juce::Random& rng) { return bank[(size_t) rng.nextInt ((int) N)]; }

    void applyKick (DrumPattern& p, int bar, const char* s)
    {
        for (int i = 0; i < 16; ++i)
            if (s[i] == 'x') p.kick[(size_t) (bar * 16 + i)] = (i % 4 == 0) ? 1.0f : 0.85f;
    }

    DrumPattern makePattern (DrumsMode mode, int hatStyle, bool halfTime, juce::Random& rng)
    {
        DrumPattern p;
        const bool brk = mode == DrumsMode::breakbeat;

        const char* k1 = brk ? pickFrom (breakKicks, rng) : pickFrom (kitKicks, rng);
        const char* k2 = rng.nextFloat() < 0.5f ? k1 : (brk ? pickFrom (breakKicks, rng) : pickFrom (kitKicks, rng));
        applyKick (p, 0, k1);
        applyKick (p, 1, k2);

        for (int bar = 0; bar < 2; ++bar)
        {
            const int o = bar * 16;
            if (halfTime)
            {
                p.snare[(size_t) (o + 8)] = 1.0f;
                for (int i = 1; i < 16; ++i) if (i != 10) p.kick[(size_t) (o + i)] = 0;
                p.kick[(size_t) (o + 10)] = bar == 1 ? 0.8f : 0.0f;
            }
            else
            {
                p.snare[(size_t) (o + 4)] = 1.0f;
                p.snare[(size_t) (o + 12)] = 1.0f;
            }

            const float ghostChance = brk ? 0.9f : 0.35f;
            const int ghostSteps[] = { 7, 9, 15, 14, 10 };
            const int numGhosts = brk ? 2 + rng.nextInt (2) : 1;
            if (rng.nextFloat() < ghostChance)
                for (int g = 0; g < numGhosts; ++g)
                {
                    const int s = ghostSteps[rng.nextInt (brk ? 5 : 3)];
                    if (p.snare[(size_t) (o + s)] <= 0.0f)
                        p.snare[(size_t) (o + s)] = 0.2f + 0.12f * rng.nextFloat();
                }

            for (int i = 0; i < 16; ++i)
            {
                float v = 0;
                switch (hatStyle)
                {
                    case 0: v = (i % 2 == 0) ? ((i % 4 == 0) ? 0.85f : 0.6f) : 0.0f; break;
                    case 1: { const float vel[] = { 0.85f, 0.32f, 0.6f, 0.32f }; v = vel[i % 4]; break; }
                    case 2: v = (i % 2 == 0) ? ((i % 4 == 0) ? 0.8f : 0.55f) : 0.0f; break;
                    default: v = (i % 4 == 2) ? 0.8f : ((i % 4 == 0) ? 0.45f : 0.0f); break;
                }
                p.hat[(size_t) (o + i)] = v;
            }
            if (hatStyle == 2 && bar == 1)
            {
                p.hat[(size_t) (o + 14)] = 0;
                p.open[(size_t) (o + 14)] = 0.7f;
            }
        }
        return p;
    }

    void applyFill (DrumPattern& bar, int barInPattern, int fillType)
    {
        const int o = barInPattern * 16;
        auto clear = [&] (std::array<float, 32>& a, int from, int to) { for (int i = from; i <= to; ++i) a[(size_t) (o + i)] = 0; };
        switch (fillType)
        {
            case 0: // snare roll
                bar.snare[(size_t) (o + 13)] = 0.55f;
                bar.snare[(size_t) (o + 14)] = 0.7f;
                bar.snare[(size_t) (o + 15)] = 0.85f;
                break;
            case 1: // kick pickup
                clear (bar.kick, 11, 15);
                bar.kick[(size_t) (o + 10)] = 0.9f;
                bar.kick[(size_t) (o + 11)] = 0.75f;
                bar.snare[(size_t) (o + 14)] = 0.7f;
                bar.snare[(size_t) (o + 15)] = 0.6f;
                break;
            case 2: // break down: only snare and an open hat
                clear (bar.kick, 12, 15);
                clear (bar.hat, 12, 15);
                bar.open[(size_t) (o + 14)] = 0.75f;
                break;
            default: // rim accents
                bar.rim[(size_t) (o + 13)] = 0.8f;
                bar.rim[(size_t) (o + 15)] = 0.9f;
                break;
        }
    }
}

//==============================================================================
std::unique_ptr<Render> generate (const Analysis& a, const GenParams& paramsIn, const ExitCheck& shouldExit)
{
    if (a.numBars() < 1 || a.beats.size() < 5)
        return {};

    auto params = paramsIn;
    auto r = std::make_unique<Render>();
    juce::Random rng ((juce::int64) params.seed * 7919 + 17);

    const double sr = a.sampleRate;
    const int numBeats = (int) a.beats.size();
    const int nBars = a.numBars();

    r->sampleRate = sr;
    r->params = params;
    r->sampleName = a.name;
    r->kit = params.kit > 0 ? juce::jlimit (1, DrumKit::numKits(), params.kit) : 1 + rng.nextInt (DrumKit::numKits());

    // tempo: the detected one, or the requested one in the closest octave (varispeed)
    double bpm = a.bpm;
    if (params.bpm > 0)
    {
        double t = params.bpm;
        while (t / a.bpm > 1.41) t *= 0.5;
        while (t / a.bpm < 0.71) t *= 2.0;
        bpm = t;
    }
    r->bpm = bpm;
    const double spb = 60.0 * sr / bpm;
    const double slotLen = spb / 2.0;   // half-beat slots
    r->samplesPerBeat = spb;

    const int totalBars = params.totalBars == 16 || params.totalBars == 64 ? params.totalBars : 32;
    r->numBars = totalBars;

    int L = params.loopBars;
    if (L != 1 && L != 2 && L != 4)
    {
        const float x = rng.nextFloat();
        L = x < 0.25f ? 1 : (x < 0.75f ? 2 : 4);
    }
    while (L > 1 && L > nBars / 2) L /= 2;
    L = std::max (1, std::min (L, nBars));

    // structure
    const auto names = structureNames();
    juce::String structure;
    if (params.structure >= 1 && params.structure < names.size())
        structure = names[params.structure];
    else
    {
        const float x = rng.nextFloat();
        structure = x < 0.35f ? "ABAC" : (x < 0.55f ? "AABA" : (x < 0.75f ? "ABAB" : "ABCA"));
    }
    const int numSections = structure.length();
    const int secBars = std::max (1, totalBars / numSections);

    //==========================================================================
    // half-beat source positions
    const double period = 60.0 * sr / a.bpm;
    auto beatPos = [&] (int b) -> double
    {
        if (b < numBeats) return a.beats[(size_t) b];
        return a.beats.back() + (b - numBeats + 1) * period;
    };
    auto srcPos = [&] (int hb) -> double
    {
        const int b = hb / 2;
        return (hb % 2 == 0) ? beatPos (b) : 0.5 * (beatPos (b) + beatPos (b + 1));
    };
    const int maxHb = 2 * (numBeats - 1) - 1;

    //==========================================================================
    // candidate loop segments
    std::vector<float> barEnergy ((size_t) nBars);
    for (int b = 0; b < nBars; ++b)
    {
        float e = 0;
        for (int k = 0; k < 4; ++k) e += a.beatEnergy[(size_t) (a.barBeat[(size_t) b] + k)];
        barEnergy[(size_t) b] = e / 4.0f;
    }
    std::vector<float> sortedE = barEnergy;
    std::sort (sortedE.begin(), sortedE.end());
    const float medianE = std::max (1.0e-6f, sortedE[sortedE.size() / 2]);
    const bool drumsOn = params.drums != DrumsMode::none;

    std::vector<Segment> segs;
    for (int pass = 0; pass < 2 && segs.empty(); ++pass)
    {
        for (int s = 0; s + L <= nBars; ++s)
        {
            bool quiet = false;
            float e = 0;
            for (int b = s; b < s + L; ++b)
            {
                e += barEnergy[(size_t) b];
                if (barEnergy[(size_t) b] < 0.3f * medianE) quiet = true;
            }
            if (quiet && pass == 0) continue;
            e /= (float) L * medianE;

            const int first = a.barBeat[(size_t) s];
            const int last = a.barBeat[(size_t) (s + L - 1)] + 3;
            const float seamA = first > 0 ? cosineSim (a.beatChroma[(size_t) first - 1], a.beatChroma[(size_t) last]) : 0.6f;
            const float seamB = last + 1 < numBeats ? cosineSim (a.beatChroma[(size_t) last + 1], a.beatChroma[(size_t) first]) : 0.6f;

            float drum = 0;
            std::array<float, 12> c {};
            for (int b = first; b <= last; ++b)
            {
                drum += a.beatDrumness[(size_t) b];
                for (size_t k = 0; k < 12; ++k) c[k] += a.beatChroma[(size_t) b][k];
            }
            drum /= (float) (last - first + 1);

            Segment seg;
            seg.startBar = s;
            seg.chroma = c;
            seg.score = 0.45f * 0.5f * (seamA + seamB)
                      + 0.25f * std::min (e, 1.4f) / 1.4f
                      + (drumsOn ? 0.30f * (1.0f - std::min (drum, 1.0f)) : 0.15f);
            segs.push_back (seg);
        }
    }
    if (segs.empty())
        return {};

    auto overlaps = [L] (int s1, int s2) { return s1 < s2 + L && s2 < s1 + L; };

    std::map<char, int> letterSeg;   // letter -> index into segs
    {
        std::vector<std::pair<int, float>> items;
        for (int i = 0; i < (int) segs.size(); ++i) items.push_back ({ i, segs[(size_t) i].score });
        letterSeg['A'] = weightedPick (items, 6, rng);

        std::vector<int> used { letterSeg['A'] };
        for (char letter : { 'B', 'C' })
        {
            if (! structure.containsChar (letter)) continue;
            items.clear();
            for (int i = 0; i < (int) segs.size(); ++i)
            {
                bool ok = true;
                float minDist = 2.0f;
                for (int u : used)
                {
                    if (overlaps (segs[(size_t) i].startBar, segs[(size_t) u].startBar)) ok = false;
                    minDist = std::min (minDist, 1.0f - cosineSim (segs[(size_t) i].chroma, segs[(size_t) u].chroma));
                }
                if (ok) items.push_back ({ i, segs[(size_t) i].score + (letter == 'B' ? 0.6f : 0.4f) * minDist });
            }
            const int pick = weightedPick (items, 6, rng);
            letterSeg[letter] = pick >= 0 ? pick : used.back();
            used.push_back (letterSeg[letter]);
        }
    }

    if (shouldExit && shouldExit()) return {};

    //==========================================================================
    // loop slot patterns (half-beat source indices) per letter
    std::map<char, std::vector<int>> loops;
    for (auto& [letter, segIndex] : letterSeg)
    {
        const int startBar = segs[(size_t) segIndex].startBar;
        const int base = a.barBeat[(size_t) startBar] * 2;
        const int n = 8 * L;
        std::vector<int> slots ((size_t) n);
        for (int i = 0; i < n; ++i) slots[(size_t) i] = base + i;

        if (params.mode == Mode::chops)
        {
            const int numMutations = 2 + rng.nextInt (3) + (L - 1);
            const int beatsInLoop = 4 * L;
            for (int m = 0; m < numMutations; ++m)
            {
                const int type = rng.nextInt (4);
                const int b = 1 + rng.nextInt (beatsInLoop - 1);
                switch (type)
                {
                    case 0: // half-beat stutter
                        slots[(size_t) (2 * b + 1)] = slots[(size_t) (2 * b)];
                        break;
                    case 1: // swap two beats
                    {
                        const int b2 = 1 + rng.nextInt (beatsInLoop - 1);
                        std::swap (slots[(size_t) (2 * b)], slots[(size_t) (2 * b2)]);
                        std::swap (slots[(size_t) (2 * b + 1)], slots[(size_t) (2 * b2 + 1)]);
                        break;
                    }
                    case 2: // borrow a similar-sounding beat from nearby
                    {
                        const int srcBeat = slots[(size_t) (2 * b)] / 2;
                        int best = -1;
                        float bestSim = -1;
                        for (int c = srcBeat - 16; c <= srcBeat + 16; ++c)
                        {
                            if (c < 0 || c + 1 >= numBeats || std::abs (c - srcBeat) < 4) continue;
                            const float sim = cosineSim (a.beatChroma[(size_t) c], a.beatChroma[(size_t) srcBeat]) + 0.05f * rng.nextFloat();
                            if (sim > bestSim) { bestSim = sim; best = c; }
                        }
                        if (best >= 0)
                        {
                            slots[(size_t) (2 * b)] = best * 2;
                            slots[(size_t) (2 * b + 1)] = best * 2 + 1;
                        }
                        break;
                    }
                    default: // repeat the previous beat
                        slots[(size_t) (2 * b)] = slots[(size_t) (2 * b - 2)];
                        slots[(size_t) (2 * b + 1)] = slots[(size_t) (2 * b - 1)];
                        break;
                }
            }
        }
        for (auto& s : slots) s = juce::jlimit (0, maxHb, s);
        loops[letter] = slots;
    }

    //==========================================================================
    // timeline
    const int totalSlots = totalBars * 8;
    std::vector<int> timeline ((size_t) totalSlots, -1);
    std::vector<int> fillForBar ((size_t) totalBars, -1);

    for (int si = 0; si < numSections; ++si)
    {
        Section sec;
        sec.letter = (char) structure[si];
        sec.startBar = si * secBars;
        sec.numBars = (si == numSections - 1) ? totalBars - sec.startBar : secBars;
        r->sections.push_back (sec);

        const auto& loop = loops[sec.letter];
        for (int j = 0; j < sec.numBars; ++j)
        {
            const int g = sec.startBar + j;
            for (int k = 0; k < 8; ++k)
                timeline[(size_t) (g * 8 + k)] = loop[(size_t) ((j % L) * 8 + k)];

            const bool lastOfSection = j == sec.numBars - 1;
            if (params.variation > 0 && ((j + 1) % params.variation == 0 || (lastOfSection && sec.numBars >= 4)))
            {
                auto* t = &timeline[(size_t) (g * 8)];
                const float x = rng.nextFloat();
                if (x < 0.30f)      { t[6] = t[4]; t[7] = t[5]; }
                else if (x < 0.50f) { t[5] = t[4]; t[6] = t[4]; t[7] = t[4]; }
                else if (x < 0.65f) { t[6] = -1; t[7] = -1; }
                fillForBar[(size_t) g] = rng.nextInt (4);
            }
        }
    }

    //==========================================================================
    // render the sample part
    const int outLen = (int) std::lround (totalBars * 4 * spb);
    auto slotStart = [&] (int i) { return (int) std::lround (i * slotLen); };

    juce::AudioBuffer<float> sample (2, outLen);
    sample.clear();
    {
        const int srcLen = a.audio.getNumSamples();
        const int fadeIn = std::max (1, (int) (0.0015 * sr));
        const int tail = std::max (1, (int) (0.008 * sr));

        for (int i = 0; i < totalSlots; ++i)
        {
            const int h = timeline[(size_t) i];
            if (h < 0) continue;
            const bool prevCont = i > 0 && timeline[(size_t) i - 1] >= 0 && timeline[(size_t) i - 1] + 1 == h;
            const bool nextCont = i + 1 < totalSlots && timeline[(size_t) i + 1] == h + 1;
            const int start = slotStart (i);
            const int len = slotStart (i + 1) - start;
            const double s0 = srcPos (h), s1 = srcPos (h + 1);
            const double rate = juce::jlimit (0.5, 2.0, (s1 - s0) / std::max (1, len));
            const int fin = prevCont ? 0 : fadeIn;
            const int fout = nextCont ? 0 : tail;

            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = a.audio.getReadPointer (ch);
                float* dst = sample.getWritePointer (ch);
                for (int n = 0; n < len + fout; ++n)
                {
                    float g = 1.0f;
                    if (n < fin) g = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) n / (float) fin);
                    if (n >= len) g *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (n - len) / (float) fout);
                    dst[(start + n) % outLen] += g * hermite (src, srcLen, s0 + n * rate);
                }
            }
        }
    }

    if (shouldExit && shouldExit()) return {};

    //==========================================================================
    // drums
    juce::AudioBuffer<float> drums (2, outLen);
    drums.clear();
    std::vector<double> kickTimes;

    if (drumsOn)
    {
        DrumKit kit (r->kit, sr);
        const float swing = params.swing >= 50 ? (float) params.swing / 100.0f : kit.defaultSwing();
        const double stepLen = spb / 4.0;

        const int baseHatStyle = rng.nextInt (4);
        std::map<char, DrumPattern> patterns;
        for (auto& sec : r->sections)
        {
            if (patterns.count (sec.letter)) continue;
            int hatStyle = baseHatStyle;
            bool halfTime = false;
            if (sec.letter != 'A' && rng.nextFloat() < 0.5f) hatStyle = rng.nextInt (4);
            if (sec.letter == 'C' && rng.nextFloat() < 0.25f) halfTime = true;
            patterns[sec.letter] = makePattern (params.drums, hatStyle, halfTime, rng);
        }

        std::vector<DrumHit> hits;
        for (auto& sec : r->sections)
        {
            for (int j = 0; j < sec.numBars; ++j)
            {
                const int g = sec.startBar + j;
                DrumPattern p = patterns[sec.letter];
                const int pb = j % 2;
                if (fillForBar[(size_t) g] >= 0)
                    applyFill (p, pb, fillForBar[(size_t) g]);

                for (int step = 0; step < 16; ++step)
                {
                    double t = (g * 16 + step) * stepLen;
                    if (step % 2 == 1) t += (2.0 * swing - 1.0) * stepLen;
                    const size_t idx = (size_t) (pb * 16 + step);

                    auto add = [&] (int voice, float vel, double jitterMs)
                    {
                        if (vel <= 0) return;
                        const double jitter = jitterMs > 0 ? (rng.nextDouble() - 0.5) * 2.0 * jitterMs * 0.001 * sr : 0.0;
                        const float v = juce::jlimit (0.05f, 1.2f, vel * (1.0f + (rng.nextFloat() - 0.5f) * 0.1f));
                        hits.push_back ({ std::max (0.0, t + jitter), voice, v });
                    };
                    add (kick, p.kick[idx], 0);
                    add (snare, p.snare[idx], 0.8);
                    add (hatClosed, p.hat[idx], 1.5);
                    add (hatOpen, p.open[idx], 1.0);
                    add (rim, p.rim[idx], 0.5);
                    if (p.kick[idx] > 0) kickTimes.push_back (t);
                }
            }
        }
        std::sort (hits.begin(), hits.end(), [] (auto& x, auto& y) { return x.time < y.time; });
        kit.render (hits, drums);
    }

    //==========================================================================
    // sample processing: low cut and ducking under the kick
    if (drumsOn && params.lowCut)
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::IIRFilter hp;
            hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 95.0, 0.7));
            hp.processSamples (sample.getWritePointer (ch), outLen);
        }

    if (drumsOn && params.ducking && ! kickTimes.empty())
    {
        std::vector<float> duck ((size_t) outLen, 1.0f);
        const double rel = 0.09 * sr, att = 0.004 * sr;
        for (double kt : kickTimes)
        {
            const int s = (int) kt;
            for (int n = 0; n < (int) (rel * 4); ++n)
            {
                const int i = s + n;
                if (i >= outLen) break;
                const double env = (n < att ? n / att : 1.0) * std::exp (-(n - att > 0 ? n - att : 0) / rel);
                duck[(size_t) i] = std::min (duck[(size_t) i], (float) (1.0 - 0.3 * env));
            }
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = sample.getWritePointer (ch);
            for (int i = 0; i < outLen; ++i) d[i] *= duck[(size_t) i];
        }
    }

    //==========================================================================
    // mix
    const float sampleGain = 0.75f, drumGain = 0.85f;
    r->beat.setSize (2, outLen);
    r->noDrums.setSize (2, outLen);
    for (int ch = 0; ch < 2; ++ch)
    {
        r->noDrums.copyFrom (ch, 0, sample, ch, 0, outLen);
        r->noDrums.applyGain (ch, 0, outLen, sampleGain);
        r->beat.copyFrom (ch, 0, r->noDrums, ch, 0, outLen);
        r->beat.addFrom (ch, 0, drums, ch, 0, outLen, drumGain);
    }

    if (! params.stereo)
        for (auto* b : { &r->beat, &r->noDrums })
        {
            b->addFrom (0, 0, *b, 1, 0, outLen);
            b->applyGain (0, 0, outLen, 0.5f);
            b->copyFrom (1, 0, *b, 0, 0, outLen);
        }

    const float peak = std::max (r->beat.getMagnitude (0, outLen), 1.0e-6f);
    const float g = std::min (4.0f, 0.89f / peak);
    r->beat.applyGain (g);
    r->noDrums.applyGain (g);

    //==========================================================================
    // chops: merge continuous half-beat slots (within a bar) into chops
    std::map<std::pair<int, int>, int> chopIndex;
    for (int bar = 0; bar < totalBars; ++bar)
    {
        int k = 0;
        while (k < 8)
        {
            const int i0 = bar * 8 + k;
            const int h0 = timeline[(size_t) i0];
            if (h0 < 0) { ++k; continue; }
            int n = 1;
            while (k + n < 8 && timeline[(size_t) (i0 + n)] == h0 + n) ++n;

            const auto key = std::make_pair (h0, n);
            auto it = chopIndex.find (key);
            int idx;
            if (it == chopIndex.end())
            {
                idx = (int) r->chopList.size();
                chopIndex[key] = idx;
                r->chopList.push_back ({ srcPos (h0), srcPos (h0 + n) - srcPos (h0) });
            }
            else idx = it->second;

            r->uses.push_back ({ idx, (double) slotStart (i0), (double) (slotStart (i0 + n) - slotStart (i0)) });
            k += n;
        }
    }

    {
        const double rate = bpm / a.bpm;
        std::vector<int> lens;
        int total = 0;
        for (auto& c : r->chopList)
        {
            lens.push_back (std::max (1, (int) std::lround (c.srcLength / rate)));
            r->chopFileOffsets.push_back ((double) total);
            total += lens.back();
        }
        r->chops.setSize (2, std::max (1, total));
        r->chops.clear();
        const int srcLen = a.audio.getNumSamples();
        const int fin = std::max (1, (int) (0.0015 * sr)), fout = std::max (1, (int) (0.006 * sr));
        for (size_t c = 0; c < r->chopList.size(); ++c)
        {
            const int off = (int) r->chopFileOffsets[c], len = lens[c];
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = a.audio.getReadPointer (ch);
                float* dst = r->chops.getWritePointer (ch, off);
                for (int n = 0; n < len; ++n)
                {
                    float gg = 1.0f;
                    if (n < fin) gg *= (float) n / (float) fin;
                    if (n >= len - fout) gg *= (float) (len - n) / (float) fout;
                    dst[n] = gg * hermite (src, srcLen, r->chopList[c].srcStart + n * rate);
                }
            }
        }
        if (! params.stereo)
        {
            r->chops.addFrom (0, 0, r->chops, 1, 0, total);
            r->chops.applyGain (0, 0, total, 0.5f);
            r->chops.copyFrom (1, 0, r->chops, 0, 0, total);
        }
        const float cp = std::max (r->chops.getMagnitude (0, r->chops.getNumSamples()), 1.0e-6f);
        r->chops.applyGain (std::min (4.0f, 0.89f / cp));
    }

    return r;
}

} // namespace bf

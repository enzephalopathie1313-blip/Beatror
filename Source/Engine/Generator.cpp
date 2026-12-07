#include "Generator.h"
#include "MasterBus.h"
#include "ChopEngine.h"
#include "UserKits.h"
#include "DrumSynth.h"
#include "Taste.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace bf
{

//==============================================================================
static const char* labKeys[Lab::numParams] = { "reverse", "stutter", "pitch", "granular", "tapeStop", "crush", "wobble", "drumChaos" };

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
    o->setProperty ("groove", (int) groove);
    o->setProperty ("source", (int) source);
    o->setProperty ("taste", taste);
    o->setProperty ("lowCut", lowCut);
    o->setProperty ("ducking", ducking);
    o->setProperty ("pitch", pitch);
    o->setProperty ("pitchKey", pitchKeepsTempo);
    o->setProperty ("seed", (juce::int64) seed);
    o->setProperty ("drumSeed", (juce::int64) drumSeed);

    auto* l = new juce::DynamicObject();
    for (int i = 0; i < Lab::numParams; ++i) l->setProperty (labKeys[i], lab[i]);
    o->setProperty ("lab", juce::var (l));

    juce::Array<juce::var> avoid;
    for (int b : avoidBars) avoid.add (b);
    o->setProperty ("avoid", avoid);

    auto* d = new juce::DynamicObject();
    for (auto& [k, v] : decisions) d->setProperty (k, v);
    o->setProperty ("decisions", juce::var (d));
    return juce::var (o);
}

GenParams GenParams::fromVar (const juce::var& v)
{
    GenParams p;
    if (! v.isObject()) return p;
    auto get = [&] (const char* name, const juce::var& def) { return v.hasProperty (name) ? v[name] : def; };
    p.mode      = (Mode) juce::jlimit (0, 1, (int) get ("mode", 1));
    p.drums     = (DrumsMode) juce::jlimit (0, 2, (int) get ("drums", 0));
    p.kit       = (int) get ("kit", 0);
    p.bpm       = (int) get ("bpm", 0);
    p.loopBars  = (int) get ("loopBars", 0);
    p.variation = (int) get ("variation", 8);
    p.structure = (int) get ("structure", 0);
    p.totalBars = (int) get ("totalBars", 32);
    p.stereo    = (bool) get ("stereo", true);
    p.swing     = (int) get ("swing", 0);
    p.groove    = (Groove) juce::jlimit (0, (int) Groove::numGrooves - 1, (int) get ("groove", 0));
    p.source    = (Source) juce::jlimit (0, (int) Source::numSources - 1, (int) get ("source", 0));
    p.taste     = juce::jlimit (0.0f, 1.0f, (float) (double) get ("taste", 0.5));
    p.lowCut    = (bool) get ("lowCut", true);
    p.ducking   = (bool) get ("ducking", true);
    p.pitch     = juce::jlimit (-12.0f, 12.0f, (float) (double) get ("pitch", 0.0));
    p.pitchKeepsTempo = (bool) get ("pitchKey", false);
    p.seed      = (juce::uint32) (juce::int64) get ("seed", 1);
    p.drumSeed  = (juce::uint32) (juce::int64) get ("drumSeed", (juce::int64) p.seed * 31 + 7);

    const auto l = v["lab"];
    for (int i = 0; i < Lab::numParams; ++i)
        p.lab[i] = juce::jlimit (0.0f, 1.0f, (float) (double) (l.hasProperty (labKeys[i]) ? l[labKeys[i]] : juce::var (0.0)));

    if (auto* arr = v["avoid"].getArray())
        for (auto& b : *arr) p.avoidBars.push_back ((int) b);
    if (auto* d = v["decisions"].getDynamicObject())
        for (auto& kv : d->getProperties())
            p.decisions[kv.name.toString()] = (int) kv.value;
    return p;
}

juce::StringArray structureNames() { return { "Auto", "ABAC", "AABA", "ABAB", "ABCA", "AABB", "ABCD", "A" }; }
juce::StringArray grooveNames()    { return { "Auto", "Straight", "Swing", "Lazy", "Drunk" }; }
juce::StringArray labNames()       { return { "Reverse", "Stutter", "Pitch", "Grain", "Tape stop", "Crush", "Wobble", "Drum chaos" }; }
juce::StringArray sourceNames()    { return { "Auto", "Full", "No drums", "Melody", "Vocals" }; }
juce::StringArray hatStyleNames()  { return { "8ths", "16ths", "8ths + open", "Offbeat", "Broken 16ths", "Euclidean", "3-3-2", "Quarters" }; }

int labBin (float v) { return v < 0.05f ? 0 : (v < 0.35f ? 1 : (v < 0.65f ? 2 : 3)); }

juce::String describeDecision (const juce::String& d, int o)
{
    auto pick = [o] (const juce::StringArray& a) { return juce::isPositiveAndBelow (o, a.size()) ? a[o] : juce::String(); };
    if (d == "kit")
    {
        auto n = o >= userkits::firstUserKitId ? userkits::nameForId (o) : juce::String();
        return n.isNotEmpty() ? "Kit " + n : juce::String();
    }
    if (d == "groove")    return pick (grooveNames()) + " groove";
    if (d == "hats")      return "Hats: " + pick (hatStyleNames());
    if (d == "structure") return o >= 1 ? "Form " + pick (structureNames()) : juce::String();
    if (d == "loop")      return juce::String (o) + "-bar loops";
    if (d == "source")    return o >= 1 ? "Source: " + pick (sourceNames()) : juce::String();
    if (d == "mode")      return o == 1 ? "Chops mode" : "Beat mode";
    if (d == "drums")     return pick ({ "Kit drums", "Breakbeat drums", "No drums" });
    if (d.startsWith ("lab."))
    {
        const int i = d.getTrailingIntValue();
        if (o <= 0 || ! juce::isPositiveAndBelow (i, Lab::numParams)) return {};
        return labNames()[i] + (o == 1 ? " (low)" : (o == 2 ? " (mid)" : " (high)"));
    }
    return {};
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

    inline float hann (float x) { return 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * x); }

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

    /** Makes the automatic choices: weighted by the taste profile, replayed on recall. */
    struct Chooser
    {
        const Taste* taste = nullptr;
        float amount = 0.5f;
        const std::map<juce::String, int>& forced;
        std::map<juce::String, int>& out;

        int choose (const juce::String& name, const std::vector<std::pair<int, float>>& options, juce::uint32 seed)
        {
            if (auto it = forced.find (name); it != forced.end())
                for (auto& o : options)
                    if (o.first == it->second) { out[name] = o.first; return o.first; }

            // splitmix64: decorrelates neighbouring seeds (juce::Random's first draws are not well mixed)
            juce::uint64 z = (juce::uint64) seed * 0x9E3779B97F4A7C15ull + (juce::uint64) name.hashCode64();
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            z ^= z >> 31;
            juce::Random rng ((juce::int64) (z >> 1));
            std::vector<float> w;
            float total = 0;
            for (auto& o : options)
            {
                const float x = o.second * (taste != nullptr ? taste->weight (name, o.first, amount, rng) : 1.0f);
                w.push_back (x);
                total += x;
            }
            float r = rng.nextFloat() * total;
            int pick = options.back().first;
            for (size_t i = 0; i < options.size(); ++i)
            {
                r -= w[i];
                if (r <= 0) { pick = options[i].first; break; }
            }
            out[name] = pick;
            return pick;
        }
    };

    struct Segment
    {
        int startBar = 0;
        float score = 0;
        std::array<float, 12> chroma {};
    };

    //==========================================================================
    // A half-beat slot of the output timeline
    enum SlotFx { fxNone = 0, fxReverse = 1, fxStutter = 2, fxPitch = 4, fxGrain = 8 };

    struct Slot
    {
        int hb = -1;          // half-beat index in the source, -1 = silence
        int fx = fxNone;
        float pitch = 1.0f;   // playback-rate multiplier for fxPitch
        int div = 1;          // repeats for fxStutter
    };

    bool continuous (const Slot& a, const Slot& b)
    {
        return a.hb >= 0 && b.hb == a.hb + 1 && a.fx == fxNone && b.fx == fxNone;
    }

    const float pitchSet[] = { 0.5f, 0.6674f, 0.7491f, 0.8909f, 1.3348f, 1.4983f, 2.0f };

    /** Applies lab effects to a beat (two half-beat slots). */
    void maybeFxBeat (Slot* s, const Lab& lab, juce::Random& rng, float boost)
    {
        auto chance = [&] (float amount, float scale) { return amount > 0 && rng.nextFloat() < amount * scale * boost; };
        const bool onlySecondHalf = rng.nextFloat() < 0.35f;
        Slot* first = onlySecondHalf ? s + 1 : s;
        Slot* last = s + 1;

        if (chance (lab.reverse, 0.35f))
            for (Slot* x = first; x <= last; ++x) x->fx |= fxReverse;

        if (chance (lab.stutter, 0.35f))
        {
            const int divs[] = { 2, 3, 4, 6, 8 };
            const int maxIdx = 1 + (int) std::round (lab.stutter * 3.5f);
            const int div = divs[rng.nextInt (std::min (5, maxIdx + 1))];
            for (Slot* x = first; x <= last; ++x) { x->fx |= fxStutter; x->div = div; }
            if (! onlySecondHalf && rng.nextFloat() < 0.5f) s[1].hb = s[0].hb;   // repeat the same half twice
        }

        if (chance (lab.pitch, 0.35f))
        {
            const float p = pitchSet[rng.nextInt (7)];
            for (Slot* x = first; x <= last; ++x) { x->fx |= fxPitch; x->pitch = p; }
        }

        if (chance (lab.granular, 0.3f))
            for (Slot* x = first; x <= last; ++x) x->fx |= fxGrain;
    }

    //==========================================================================
    // Drum programming
    struct DrumPattern
    {
        // two bars of sixteen steps, velocity 0 = no hit
        std::array<float, 32> kick {}, snare {}, hat {}, open {}, rim {};
    };

    const char* classicKicks[] =
    {
        "x.........x.....", "x.......x.x.....", "x......x..x.....", "x.x.......x..x..",
        "x.....x...x.....", "x........xx.....", "x.....x.x.......", "x..x......x.....",
        "x.........x..x..", "x.x....x..x.....", "x..x..x...x.....",
    };

    /** Probabilistic kick: every step has a weight, the bar is drawn with constraints. */
    void drawKickBar (DrumPattern& p, int bar, bool busy, float density, juce::Random& rng)
    {
        const int o = bar * 16;
        if (rng.nextFloat() < 0.35f)
        {
            const char* s = classicKicks[rng.nextInt ((int) (sizeof (classicKicks) / sizeof (classicKicks[0])))];
            for (int i = 0; i < 16; ++i)
                if (s[i] == 'x') p.kick[(size_t) (o + i)] = (i % 4 == 0) ? 1.0f : 0.85f;
            return;
        }

        static const float weights[16]     = { 1.0f, 0.04f, 0.22f, 0.14f, 0.02f, 0.05f, 0.2f, 0.25f, 0.3f, 0.2f, 0.7f, 0.15f, 0.02f, 0.3f, 0.15f, 0.08f };
        static const float busyWeights[16] = { 1.0f, 0.08f, 0.45f, 0.2f, 0.03f, 0.1f, 0.35f, 0.3f, 0.35f, 0.3f, 0.75f, 0.3f, 0.03f, 0.4f, 0.25f, 0.15f };
        const auto* w = busy ? busyWeights : weights;
        const int maxKicks = busy ? 6 : 4;

        for (int attempt = 0; attempt < 8; ++attempt)
        {
            std::array<float, 16> bar16 {};
            int count = 0;
            for (int i = 0; i < 16; ++i)
                if (rng.nextFloat() < std::min (1.0f, w[i] * density) && count < maxKicks)
                {
                    bar16[(size_t) i] = (i % 4 == 0) ? 1.0f : 0.8f + 0.15f * rng.nextFloat();
                    ++count;
                }
            bar16[0] = 1.0f;
            if (count >= 2 || attempt == 7)
            {
                for (int i = 0; i < 16; ++i) p.kick[(size_t) (o + i)] = bar16[(size_t) i];
                return;
            }
        }
    }

    void euclid (std::array<float, 32>& line, int pulses, int steps, int rotate, float vel)
    {
        for (int i = 0; i < 32; ++i)
        {
            const int k = ((i + rotate) % steps + steps) % steps;
            if ((k * pulses) % steps < pulses) line[(size_t) i] = vel;
        }
    }

    DrumPattern makePattern (DrumsMode mode, int hatStyle, bool halfTime, float chaos, juce::Random& rng)
    {
        DrumPattern p;
        const bool brk = mode == DrumsMode::breakbeat;
        const float density = 0.75f + 0.5f * rng.nextFloat();

        drawKickBar (p, 0, brk, density, rng);
        if (rng.nextFloat() < 0.5f)
            for (int i = 0; i < 16; ++i) p.kick[(size_t) (16 + i)] = p.kick[(size_t) i];
        else
            drawKickBar (p, 1, brk, density, rng);

        for (int bar = 0; bar < 2; ++bar)
        {
            const int o = bar * 16;
            if (halfTime)
            {
                p.snare[(size_t) (o + 8)] = 1.0f;
                for (int i = 1; i < 16; ++i) if (i != 10 && i != 13) p.kick[(size_t) (o + i)] = 0;
            }
            else
            {
                p.snare[(size_t) (o + 4)] = 1.0f;
                p.snare[(size_t) (o + 12)] = 1.0f;
                if (rng.nextFloat() < 0.08f) { p.snare[(size_t) (o + 12)] = 0; p.snare[(size_t) (o + 13)] = 1.0f; } // late backbeat
                p.kick[(size_t) (o + 4)] = 0;
                p.kick[(size_t) (o + 12)] = 0;
            }

            // ghost notes
            const int ghostSteps[] = { 7, 9, 15, 14, 10, 6, 3 };
            const int numGhosts = brk ? 2 + rng.nextInt (3) : (rng.nextFloat() < 0.45f ? 1 + rng.nextInt (2) : 0);
            for (int g = 0; g < numGhosts; ++g)
            {
                const int s = ghostSteps[rng.nextInt (brk ? 7 : 4)];
                if (p.snare[(size_t) (o + s)] <= 0.0f)
                    p.snare[(size_t) (o + s)] = 0.18f + 0.14f * rng.nextFloat();
            }

            // hats
            for (int i = 0; i < 16; ++i)
            {
                float v = 0;
                switch (hatStyle)
                {
                    case 0: v = (i % 2 == 0) ? ((i % 4 == 0) ? 0.85f : 0.6f) : 0.0f; break;                         // 8ths
                    case 1: { const float vel[] = { 0.85f, 0.32f, 0.6f, 0.32f }; v = vel[i % 4]; break; }           // 16ths
                    case 2: v = (i % 2 == 0) ? ((i % 4 == 0) ? 0.8f : 0.55f) : 0.0f; break;                         // 8ths + open
                    case 3: v = (i % 4 == 2) ? 0.8f : ((i % 4 == 0) ? 0.4f : 0.0f); break;                          // offbeat
                    case 4: v = (rng.nextFloat() < 0.75f) ? ((i % 2 == 0) ? 0.75f : 0.35f) : 0.0f; break;           // 16ths with holes
                    case 5: break;                                                                                     // euclid (below)
                    case 6: { const int s332[] = { 0, 3, 6, 8, 11, 14 }; for (int k : s332) if (k == i) v = (i == 0 || i == 8) ? 0.85f : 0.6f; break; }
                    default: v = (i % 4 == 0) ? 0.7f : 0.0f; break;                                                 // quarters
                }
                p.hat[(size_t) (o + i)] = v;
            }
            if (hatStyle == 2 && bar == 1)
            {
                p.hat[(size_t) (o + 14)] = 0;
                p.open[(size_t) (o + 14)] = 0.7f;
            }
        }

        if (hatStyle == 5)
        {
            const int pulses[] = { 5, 7, 9, 11 };
            euclid (p.hat, pulses[rng.nextInt (4)], 16, rng.nextInt (16), 0.65f);
            for (int i = 0; i < 32; i += 4) if (p.hat[(size_t) i] > 0) p.hat[(size_t) i] = 0.85f;
        }

        // percussion line (rim)
        if (rng.nextFloat() < 0.2f + chaos * 0.5f)
        {
            if (rng.nextFloat() < 0.5f) euclid (p.rim, 3, 8, rng.nextInt (8), 0.45f);
            else euclid (p.rim, 5, 16, rng.nextInt (16), 0.4f);
            for (int i = 0; i < 32; ++i) if (p.snare[(size_t) i] >= 0.9f) p.rim[(size_t) i] = 0;
        }

        // chaos: polyrhythmic hats, displaced kicks, random hits
        if (chaos > 0.0f)
        {
            if (rng.nextFloat() < chaos * 0.7f)
            {
                const int periods[] = { 3, 5, 6, 7 };
                const int per = periods[rng.nextInt (4)];
                p.hat.fill (0.0f);
                for (int i = 0; i < 32; i += per) p.hat[(size_t) i] = 0.55f + 0.3f * rng.nextFloat();
            }
            for (int i = 1; i < 32; ++i)
            {
                if (p.kick[(size_t) i] > 0 && i % 16 != 0 && rng.nextFloat() < chaos * 0.4f)
                {
                    const int ni = std::clamp (i + (rng.nextBool() ? 1 : -1), 1, 31);
                    std::swap (p.kick[(size_t) i], p.kick[(size_t) ni]);
                }
                if (rng.nextFloat() < chaos * 0.12f) p.rim[(size_t) i] = 0.3f + 0.6f * rng.nextFloat();
                if (rng.nextFloat() < chaos * 0.06f) p.snare[(size_t) i] = std::max (p.snare[(size_t) i], 0.2f + 0.4f * rng.nextFloat());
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
            case 3: // rim accents
                bar.rim[(size_t) (o + 13)] = 0.8f;
                bar.rim[(size_t) (o + 15)] = 0.9f;
                break;
            default: // full drop on the last beat
                clear (bar.kick, 12, 15);
                clear (bar.hat, 12, 15);
                clear (bar.snare, 13, 15);
                break;
        }
    }

    struct GrooveTemplate
    {
        juce::String name;
        float swing = 0.5f;
        std::array<float, 16> kickMs {}, snareMs {}, hatMs {};
    };

    GrooveTemplate makeGroove (Groove g, float kitSwing, juce::Random& rng)
    {
        GrooveTemplate t;
        switch (g)
        {
            case Groove::straight: t.name = "Straight"; t.swing = 0.5f; break;
            case Groove::lazy:
                t.name = "Lazy";
                t.swing = 0.54f;
                t.snareMs.fill (10.0f + 8.0f * rng.nextFloat());
                t.hatMs.fill (3.0f + 3.0f * rng.nextFloat());
                break;
            case Groove::drunk:
                t.name = "Drunk";
                t.swing = 0.55f + 0.03f * rng.nextFloat();
                for (int i = 0; i < 16; ++i)
                {
                    t.kickMs[(size_t) i] = (rng.nextFloat() - 0.5f) * 14.0f;
                    t.snareMs[(size_t) i] = 5.0f + 14.0f * rng.nextFloat();
                    t.hatMs[(size_t) i] = (rng.nextFloat() - 0.4f) * 24.0f;
                }
                t.kickMs[0] = 0;
                break;
            case Groove::swing:
            case Groove::autoPick:
            case Groove::numGrooves:
            default:
                t.name = "Swing";
                t.swing = kitSwing;
                break;
        }
        return t;
    }

    //==========================================================================
    // Offline effects

    /** Pitch shift that keeps the length (KEY mode): resample by the ratio, then WSOLA time-stretch
        back to the original length. Grains are aligned by cross-correlation so tones stay smooth. */
    void pitchShiftKeepLength (juce::AudioBuffer<float>& buf, double ratio, double sr)
    {
        const int n = buf.getNumSamples(), chs = buf.getNumChannels();
        if (n < 4096 || std::abs (ratio - 1.0) < 1.0e-4) return;

        // 1. resample: ratio > 1 = higher and shorter
        const int m = std::max (2, (int) (n / ratio));
        juce::AudioBuffer<float> y (chs, m);
        for (int ch = 0; ch < chs; ++ch)
        {
            const float* x = buf.getReadPointer (ch);
            float* d = y.getWritePointer (ch);
            for (int i = 0; i < m; ++i) d[i] = hermite (x, n, i * ratio);
        }
        std::vector<float> mono ((size_t) m);
        for (int i = 0; i < m; ++i)
        {
            float v = 0;
            for (int ch = 0; ch < chs; ++ch) v += y.getSample (ch, i);
            mono[(size_t) i] = v;
        }

        // 2. WSOLA back to n samples
        const int N = std::max (512, (int) (0.046 * sr)) & ~1;   // grain
        const int Hs = N / 2;                                    // synthesis hop (Hann, 50 %)
        const double Ha = Hs / ratio;                            // analysis hop
        const int delta = (int) (0.009 * sr);                    // search range
        std::vector<float> win ((size_t) N);
        for (int i = 0; i < N; ++i) win[(size_t) i] = hann ((float) i / (float) N);

        juce::AudioBuffer<float> out (chs, n + N);
        out.clear();
        int prevPos = 0;
        for (int k = 0; k * Hs < n; ++k)
        {
            const int nominal = (int) std::lround (k * Ha);
            int pos = nominal;
            if (k > 0)
            {
                // the grain that best continues the previous one
                const int natural = prevPos + Hs;
                double best = -1.0e30;
                for (int d = -delta; d <= delta; d += 2)
                {
                    const int c = nominal + d;
                    if (c < 0 || c + N > m || natural + N > m) continue;
                    double sum = 0;
                    for (int i = 0; i < N; i += 8) sum += (double) mono[(size_t) (c + i)] * mono[(size_t) (natural + i)];
                    if (sum > best) { best = sum; pos = c; }
                }
            }
            pos = juce::jlimit (0, std::max (0, m - 1), pos);
            for (int ch = 0; ch < chs; ++ch)
            {
                const float* src = y.getReadPointer (ch);
                float* dst = out.getWritePointer (ch, k * Hs);
                for (int i = 0; i < N && pos + i < m; ++i) dst[i] += win[(size_t) i] * src[pos + i];
            }
            prevPos = pos;
        }
        for (int ch = 0; ch < chs; ++ch) buf.copyFrom (ch, 0, out, ch, 0, n);
    }

    void tapeStop (juce::AudioBuffer<float>& b, int start, int len)
    {
        const int n = b.getNumSamples();
        if (start < 0 || len <= 0 || start >= n) return;
        len = std::min (len, n - start);
        juce::AudioBuffer<float> copy (b.getNumChannels(), len + 4);
        copy.clear();
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            copy.copyFrom (ch, 0, b, ch, start, len);
        const double L = len;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            const float* src = copy.getReadPointer (ch);
            float* dst = b.getWritePointer (ch, start);
            for (int i = 0; i < len; ++i)
            {
                const double pos = i - (double) i * i / (2.0 * L);   // rate falls linearly to zero
                const float fade = 1.0f - std::pow ((float) i / (float) len, 3.0f);
                dst[i] = hermite (src, len, pos) * fade;
            }
        }
    }

    void crush (juce::AudioBuffer<float>& b, float amount)
    {
        if (amount <= 0.001f) return;
        const float bits = 16.0f - amount * 12.0f;
        const float steps = std::pow (2.0f, bits - 1.0f);
        const int hold = 1 + (int) std::round (amount * amount * 15.0f);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            float* d = b.getWritePointer (ch);
            float held = 0;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                if (i % hold == 0) held = std::round (d[i] * steps) / steps;
                d[i] = held;
            }
        }
    }

    void wobble (juce::AudioBuffer<float>& b, float amount, double sr, juce::Random& rng)
    {
        if (amount <= 0.001f) return;
        juce::AudioBuffer<float> copy (b);
        const int n = b.getNumSamples();
        const double depth = amount * 0.010 * sr, flutter = amount * 0.0004 * sr;
        const double wowHz = 0.4 + 0.5 * rng.nextDouble(), flHz = 5.0 + 2.0 * rng.nextDouble();
        const double base = depth + flutter + 4;
        const double phase = rng.nextDouble() * 6.28;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            const float* src = copy.getReadPointer (ch);
            float* dst = b.getWritePointer (ch);
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double d = base + depth * std::sin (6.2831853 * wowHz * t + phase) + flutter * std::sin (6.2831853 * flHz * t);
                double pos = i - d;
                if (pos < 0) pos += n;   // the beat loops, so wrap
                dst[i] = hermite (src, n, pos);
            }
        }
    }
}

//==============================================================================
std::unique_ptr<Render> generate (const Analysis& a, const GenParams& paramsIn, const ExitCheck& shouldExit, const Taste* taste, const CustomKitList* userKits)
{
    if (a.numBars() < 1 || a.beats.size() < 5)
        return {};

    auto params = paramsIn;
    auto r = std::make_unique<Render>();
    juce::Random rng ((juce::int64) params.seed * 7919 + 17);            // sample arrangement
    juce::Random drng ((juce::int64) params.drumSeed * 104729 + 3);      // drums
    juce::Random frng ((juce::int64) params.seed * 2654435761u + 99);    // lab effects

    const double sr = a.sampleRate;
    const int numBeats = (int) a.beats.size();
    const int nBars = a.numBars();
    const auto& lab = params.lab;

    std::map<juce::String, int> decisions;
    Chooser chooser { taste, params.taste, paramsIn.decisions, decisions };
    const int sampleKey = a.file.getFullPathName().hashCode();
    decisions["sampleKey"] = sampleKey;
    bool drumsOn = params.drums != DrumsMode::none;

    r->sampleRate = sr;
    r->params = params;
    r->sampleName = a.name;

    // kit: only the user's own kits (BeatFlip has no built-in drum sounds)
    auto userKit = [userKits] (int id) -> const CustomKit*
    {
        if (userKits != nullptr)
            for (auto& k : *userKits)
                if (k != nullptr && k->id == id && k->numVoices() > 0) return k.get();
        return nullptr;
    };
    r->kit = 0;
    if (params.kit >= userkits::firstUserKitId && userKit (params.kit) != nullptr)
        r->kit = params.kit;
    else if (userKits != nullptr)
    {
        std::vector<std::pair<int, float>> kits;
        for (auto& k : *userKits)
            if (k != nullptr && k->numVoices() > 0) kits.push_back ({ k->id, 1.0f });
        if (! kits.empty())
            r->kit = chooser.choose ("kit", kits, params.drumSeed);
    }
    if (drumsOn && r->kit == 0)
    {
        r->noKit = true;     // drums wanted, but there is no kit yet
        drumsOn = false;
    }
    if (drumsOn) decisions["kit"] = r->kit;
    decisions["mode"] = (int) params.mode;
    decisions["drums"] = (int) params.drums;
    for (int i = 0; i < Lab::numParams; ++i) decisions["lab." + juce::String (i)] = labBin (params.lab[i]);

    // which part of the sample: needs the AI stems
    Source source = params.source;
    if (a.stems == nullptr)
        source = Source::full;
    else if (source == Source::autoPick || source == Source::numSources)
        source = (Source) chooser.choose ("source", drumsOn ? std::vector<std::pair<int, float>> { { 1, 0.15f }, { 2, 0.6f }, { 3, 0.25f } }
                                                            : std::vector<std::pair<int, float>> { { 1, 0.55f }, { 2, 0.2f }, { 3, 0.25f } },
                                          params.seed);
    juce::AudioBuffer<float> sourceMix;
    if (source != Source::full && a.stems != nullptr)
    {
        auto add = [&] (int stem)
        {
            const auto& b = a.stems->stems[(size_t) stem];
            for (int ch = 0; ch < 2; ++ch) sourceMix.addFrom (ch, 0, b, ch, 0, std::min (b.getNumSamples(), sourceMix.getNumSamples()));
        };
        sourceMix.setSize (2, a.audio.getNumSamples());
        sourceMix.clear();
        if (source == Source::noDrums) { add (StemSet::bass); add (StemSet::other); add (StemSet::vocals); }
        if (source == Source::melody)  { add (StemSet::other); add (StemSet::vocals); }
        if (source == Source::vocals)  { add (StemSet::vocals); }

        // practically silent (e.g. vocals of an instrumental): fall back to the full sample
        if (sourceMix.getRMSLevel (0, 0, sourceMix.getNumSamples()) < 0.08f * a.audio.getRMSLevel (0, 0, a.audio.getNumSamples()))
        {
            source = Source::full;
            sourceMix.setSize (0, 0);
        }
    }
    decisions["source"] = (int) source;
    r->sourceName = sourceNames()[(int) source];
    const juce::AudioBuffer<float>& srcBuf = source == Source::full ? a.audio : sourceMix;
    const bool sourceHasDrums = source == Source::full;

    // tempo: the detected one, or the requested one in the closest octave (varispeed)
    double bpm = a.bpm;
    if (params.bpm > 0)
    {
        double t = params.bpm;
        while (t / a.bpm > 1.41) t *= 0.5;
        while (t / a.bpm < 0.71) t *= 2.0;
        bpm = t;
    }
    // pitch: TAPE speeds the whole thing up or down like a record (only with the sample's own tempo,
    // a fixed / host tempo has to stay); KEY shifts the pitch and keeps the tempo
    const double pitchRatio = std::pow (2.0, (double) params.pitch / 12.0);
    const bool pitchOn = std::abs (params.pitch) > 0.005f;
    const bool tapePitch = pitchOn && ! params.pitchKeepsTempo && params.bpm <= 0;
    const bool keyPitch = pitchOn && ! tapePitch;
    if (tapePitch) bpm *= pitchRatio;
    r->pitchMode = ! pitchOn ? juce::String() : (tapePitch ? "TAPE" : "KEY");
    r->bpm = bpm;
    const double spb = 60.0 * sr / bpm;
    const double slotLen = spb / 2.0;   // half-beat slots
    r->samplesPerBeat = spb;

    const int totalBars = params.totalBars == 16 || params.totalBars == 64 ? params.totalBars : 32;
    r->numBars = totalBars;

    int L = params.loopBars;
    if (L != 1 && L != 2 && L != 4)
        L = params.mode == Mode::chops ? chooser.choose ("loop", { { 2, 0.45f }, { 4, 0.55f } }, params.seed)   // region the pads come from
                                       : chooser.choose ("loop", { { 1, 0.08f }, { 2, 0.37f }, { 4, 0.55f } }, params.seed);
    while (L > 1 && L > nBars / 2) L /= 2;
    L = std::max (1, std::min (L, nBars));

    // structure
    const auto names = structureNames();
    juce::String structure;
    if (params.structure >= 1 && params.structure < names.size())
        structure = names[params.structure];
    else
    {
        // beat mode: forms that come back to their main loop (AABA, ABAB, AABB) sound like a song;
        // four different loops in a row (ABCD) sound like random chopping
        const int si = params.mode == Mode::chops
            ? chooser.choose ("structure", { { 1, 0.3f }, { 2, 0.18f }, { 3, 0.16f }, { 4, 0.18f }, { 5, 0.1f }, { 6, 0.08f } }, params.seed)
            : chooser.choose ("structure", { { 1, 0.2f }, { 2, 0.3f }, { 3, 0.25f }, { 4, 0.07f }, { 5, 0.17f }, { 6, 0.01f } }, params.seed);
        structure = names[si];
        if (totalBars == 16 && rng.nextFloat() < 0.5f)
            structure = structure.substring (0, 2);
    }
    r->structure = structure;
    const int numSections = structure.length();
    const int secBars = std::max (1, totalBars / numSections);

    //==========================================================================
    // half-beat source positions
    const double period = 60.0 * sr / a.bpm;
    // beats smoothed by a local linear fit over +-4 beats: keeps slow tempo drift, removes the
    // per-beat jitter of the attack-snapped grid (which made every half-beat play at its own speed)
    std::vector<double> grid ((size_t) numBeats);
    for (int b = 0; b < numBeats; ++b)
    {
        const int k0 = std::max (0, b - 4), k1 = std::min (numBeats - 1, b + 4);
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        const int m = k1 - k0 + 1;
        for (int k = k0; k <= k1; ++k) { sx += k; sy += a.beats[(size_t) k]; sxx += (double) k * k; sxy += k * a.beats[(size_t) k]; }
        const double den = m * sxx - sx * sx;
        const double slope = den > 0 ? (m * sxy - sx * sy) / den : period;
        grid[(size_t) b] = den > 0 ? (sy + slope * (b * m - sx)) / m : a.beats[(size_t) b];
    }
    for (int b = 1; b < numBeats; ++b)
        grid[(size_t) b] = std::max (grid[(size_t) b], grid[(size_t) b - 1] + 0.25 * period);
    auto beatPos = [&] (int b) -> double
    {
        if (b < numBeats) return grid[(size_t) b];
        return grid.back() + (b - numBeats + 1) * period;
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
        if (sourceHasDrums)
        {
            for (int k = 0; k < 4; ++k) e += a.beatEnergy[(size_t) (a.barBeat[(size_t) b] + k)];
            e /= 4.0f;
        }
        else
        {
            const int s0 = (int) beatPos (a.barBeat[(size_t) b]), s1 = std::min (srcBuf.getNumSamples(), (int) beatPos (a.barBeat[(size_t) b] + 4));
            e = s1 > s0 ? 0.5f * (srcBuf.getRMSLevel (0, s0, s1 - s0) + srcBuf.getRMSLevel (1, s0, s1 - s0)) : 0.0f;
        }
        barEnergy[(size_t) b] = e;
    }
    std::vector<float> sortedE = barEnergy;
    std::sort (sortedE.begin(), sortedE.end());
    const float medianE = std::max (1.0e-6f, sortedE[sortedE.size() / 2]);

    // phrase grid: harmonic changes cluster on every 4th bar boundary; find which one
    int phraseOffset = 0;
    {
        auto barChroma = [&] (int b)
        {
            std::array<float, 12> c {};
            for (int k = 0; k < 4; ++k)
                for (size_t j = 0; j < 12; ++j) c[j] += a.beatChroma[(size_t) std::min (numBeats - 1, a.barBeat[(size_t) b] + k)][j];
            return c;
        };
        std::array<float, 4> novelty {};
        std::array<int, 4> count {};
        for (int b = 1; b < nBars; ++b)
        {
            novelty[(size_t) (b % 4)] += 1.0f - cosineSim (barChroma (b - 1), barChroma (b));
            ++count[(size_t) (b % 4)];
        }
        float best = -1;
        for (int o = 0; o < 4; ++o)
        {
            const float v = count[(size_t) o] > 0 ? novelty[(size_t) o] / (float) count[(size_t) o] : 0.0f;
            if (v > best) { best = v; phraseOffset = o; }
        }
    }
    const int phraseStep = params.mode == Mode::beat ? std::min (L, 4) : 1;

    std::vector<Segment> segs;
    for (int pass = 0; pass < 3 && segs.empty(); ++pass)
    {
        for (int s = 0; s + L <= nBars; ++s)
        {
            // beat mode: loops start where musical phrases start (pass 2 drops the rule)
            if (pass < 2 && phraseStep > 1 && ((s - phraseOffset) % phraseStep + phraseStep) % phraseStep != 0) continue;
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
            if (! sourceHasDrums) drum = 0.0f;   // the stem has no drums by construction

            // novelty: penalise the parts of the sample that recent generations already used
            float used = 0;
            for (int ab : params.avoidBars)
                if (s < ab + L && ab < s + L) used += 1.0f;

            Segment seg;
            seg.startBar = s;
            seg.chroma = c;
            seg.score = 0.45f * 0.5f * (seamA + seamB)
                      + 0.25f * std::min (e, 1.4f) / 1.4f
                      + (drumsOn ? 0.30f * (1.0f - std::min (drum, 1.0f)) : 0.15f)
                      - 0.22f * std::min (used, 2.0f)
                      + (taste != nullptr ? 0.2f * params.taste * taste->regionPreference (juce::String (sampleKey), s, L) : 0.0f);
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
        auto forcedSeg = [&] (char letter) -> int
        {
            auto it = paramsIn.decisions.find (juce::String ("bar.") + letter);
            if (it == paramsIn.decisions.end()) return -1;
            for (int i = 0; i < (int) segs.size(); ++i)
                if (segs[(size_t) i].startBar == it->second) return i;
            return -1;
        };
        letterSeg['A'] = weightedPick (items, 8, rng);
        if (const int f = forcedSeg ('A'); f >= 0) letterSeg['A'] = f;

        std::vector<int> used { letterSeg['A'] };
        for (char letter : { 'B', 'C', 'D' })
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
            int pick = weightedPick (items, 8, rng);
            if (const int f = forcedSeg (letter); f >= 0) pick = f;
            letterSeg[letter] = pick >= 0 ? pick : used.back();
            used.push_back (letterSeg[letter]);
        }
    }
    for (auto& [letter, si] : letterSeg)
    {
        r->usedSegmentBars.push_back (segs[(size_t) si].startBar);
        decisions[juce::String ("bar.") + letter] = segs[(size_t) si].startBar;
    }

    if (shouldExit && shouldExit()) return {};

    //==========================================================================
    // loop slot patterns per letter
    std::map<char, std::vector<Slot>> loops;
    for (auto& [letter, segIndex] : letterSeg)
    {
        const int startBar = segs[(size_t) segIndex].startBar;
        const int base = a.barBeat[(size_t) startBar] * 2;
        const int n = 8 * L;
        std::vector<Slot> slots ((size_t) n);
        for (int i = 0; i < n; ++i) slots[(size_t) i].hb = base + i;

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
                    case 0: slots[(size_t) (2 * b + 1)].hb = slots[(size_t) (2 * b)].hb; break;   // half-beat stutter
                    case 1:
                    {
                        const int b2 = 1 + rng.nextInt (beatsInLoop - 1);
                        std::swap (slots[(size_t) (2 * b)], slots[(size_t) (2 * b2)]);
                        std::swap (slots[(size_t) (2 * b + 1)], slots[(size_t) (2 * b2 + 1)]);
                        break;
                    }
                    case 2: // borrow a similar-sounding beat from nearby
                    {
                        const int srcBeat = slots[(size_t) (2 * b)].hb / 2;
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
                            slots[(size_t) (2 * b)].hb = best * 2;
                            slots[(size_t) (2 * b + 1)].hb = best * 2 + 1;
                        }
                        break;
                    }
                    default:
                        slots[(size_t) (2 * b)] = slots[(size_t) (2 * b - 2)];
                        slots[(size_t) (2 * b + 1)] = slots[(size_t) (2 * b - 1)];
                        break;
                }
            }
        }

        // lab effects belong to the loop, so they repeat musically every time the loop comes round
        if (lab.isActive())
            for (int b = 0; b < 4 * L; ++b)
                maybeFxBeat (&slots[(size_t) (2 * b)], lab, frng, 1.0f);

        for (auto& s : slots) s.hb = juce::jlimit (0, maxHb, s.hb);
        loops[letter] = slots;
    }

    //==========================================================================
    // timeline
    const int totalSlots = totalBars * 8;
    std::vector<Slot> timeline ((size_t) totalSlots);
    std::vector<bool> variationBar ((size_t) totalBars, false);
    std::vector<std::pair<int, int>> tapeStops;   // start, length in samples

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
                float x = rng.nextFloat();
                if (params.mode == Mode::beat) x = x < 0.45f ? 0.55f : 1.0f;   // only a short break, or nothing
                if (x < 0.30f)      { t[6] = t[4]; t[7] = t[5]; }
                else if (x < 0.50f) { t[5] = t[4]; t[6] = t[4]; t[7] = t[4]; }
                else if (x < 0.65f) { t[6].hb = -1; t[7].hb = -1; }
                variationBar[(size_t) g] = true;

                if (lab.isActive() && t[6].hb >= 0)
                    maybeFxBeat (t + 6, lab, frng, 1.6f);

                if (lab.tapeStop > 0 && frng.nextFloat() < lab.tapeStop * (lastOfSection ? 0.9f : 0.35f))
                {
                    const int beatsLen = (lab.tapeStop > 0.6f && frng.nextBool()) ? 2 : 1;
                    tapeStops.push_back ({ (int) std::lround ((g * 4 + 4 - beatsLen) * spb), (int) std::lround (beatsLen * spb) });
                }
            }
        }
    }

    for (auto& s : timeline) if (s.fx != fxNone) ++r->numFxSlots;

    //==========================================================================
    // chops mode: a real flip. Attacks of the chosen region go on pads, the pads play a short
    // melodic hook (choked by each other), sections answer each other with other rhythms.
    struct PlayHit { double out, outLen; int chop; double src, srcLen; bool reverse; float pitch; int div; };
    std::vector<PlayHit> playHits;
    bool usePads = false;
    const double chopRate = bpm / a.bpm;   // varispeed of the source, like the loops
    if (params.mode == Mode::chops)
    {
        // attacks only where the pads can come from (fast on long songs)
        double lo = 1.0e18, hi = 0;
        for (auto& [letter, si] : letterSeg)
        {
            const int b0 = a.barBeat[(size_t) segs[(size_t) si].startBar];
            lo = std::min (lo, beatPos (b0));
            hi = std::max (hi, beatPos (b0 + 4 * L) + 2.0 * period);
        }
        const auto onsets = chop::detectOnsets (srcBuf, sr, lo, hi);
        const int patBars = (L == 1 || rng.nextFloat() < 0.2f) ? 1 : 2;
        std::map<char, chop::Pattern> pats;
        for (auto& [letter, si] : letterSeg)
        {
            const int b0 = a.barBeat[(size_t) segs[(size_t) si].startBar];
            const double rs = beatPos (b0), re = beatPos (b0 + 4 * L);
            const bool haveA = pats.count ('A') > 0 && ! pats['A'].pads.empty();
            chop::Pattern pt;
            if (letter != 'A' && haveA && rng.nextFloat() < 0.5f)
                pt = chop::variantOf (pats['A'], rng);             // same pads, another hook
            else
                pt = chop::makePattern (onsets, rs, re, period, patBars, rng);
            if (pt.pads.empty() && haveA)
                pt = chop::variantOf (pats['A'], rng);
            pats[letter] = pt;
        }
        usePads = ! pats['A'].pads.empty();

        if (usePads)
        {
            for (auto& sl : timeline) sl = Slot();   // the loop timeline is not played
            r->numFxSlots = 0;

            // lab effects belong to a hit of the pattern, so they come back with the hook
            struct HitFx { bool reverse = false; float pitch = 1.0f; int div = 1; };
            std::map<char, std::vector<HitFx>> fxOf;
            for (auto& [letter, pt] : pats)
            {
                auto& v = fxOf[letter];
                v.resize (pt.hits.size());
                if (! lab.isActive()) continue;
                for (auto& f : v)
                {
                    if (lab.reverse > 0 && frng.nextFloat() < lab.reverse * 0.3f) f.reverse = true;
                    if (lab.pitch > 0 && frng.nextFloat() < lab.pitch * 0.3f) f.pitch = pitchSet[frng.nextInt (7)];
                    if (lab.stutter > 0 && frng.nextFloat() < lab.stutter * 0.3f) f.div = std::array<int, 3> { 2, 3, 4 } [(size_t) frng.nextInt (3)];
                    if (f.reverse || std::abs (f.pitch - 1.0f) > 1.0e-4f || f.div > 1) ++r->numFxSlots;
                }
            }

            std::map<juce::int64, int> chopOf;
            auto chopIndex = [&] (const chop::Pad& pd)
            {
                const auto key = (juce::int64) std::llround (pd.start);
                auto it = chopOf.find (key);
                if (it != chopOf.end()) return it->second;
                const int idx = (int) r->chopList.size();
                r->chopList.push_back ({ pd.start, pd.length });
                chopOf[key] = idx;
                return idx;
            };

            const double stepLen = spb / 4.0;
            auto addHit = [&] (const chop::Pattern& pt, int pad, int bar, int step, int lenSteps, const HitFx& f)
            {
                const auto& pd = pt.pads[(size_t) pad];
                const double natural = pd.length / (chopRate * f.pitch) + 0.25 * spb;   // a chop may ring a little past its next attack
                playHits.push_back ({ (bar * 16 + step) * stepLen, std::min (lenSteps * stepLen, natural),
                                      chopIndex (pd), pd.start, pd.length, f.reverse, f.pitch, f.div });
            };

            for (auto& sec : r->sections)
            {
                const auto& pt = pats[sec.letter].pads.empty() ? pats['A'] : pats[sec.letter];
                const auto& fx = pats[sec.letter].pads.empty() ? fxOf['A'] : fxOf[sec.letter];
                const int pb = std::max (1, pt.steps / 16);
                for (int j = 0; j < sec.numBars; ++j)
                {
                    const int g = sec.startBar + j;
                    const int pbar = j % pb;
                    // fills: 1 = 16th stutter on beat 4, 2 = chops drop out for beats 3-4, 3 = resolve home
                    int vtype = 0;
                    if (variationBar[(size_t) g])
                    {
                        const float x = rng.nextFloat();
                        vtype = x < 0.35f ? 1 : (x < 0.6f ? 2 : (x < 0.8f ? 3 : 0));
                    }
                    int padAt12 = pt.home;
                    for (size_t k = 0; k < pt.hits.size(); ++k)
                    {
                        const auto& h = pt.hits[k];
                        if (h.step / 16 != pbar) continue;
                        const int st = h.step % 16;
                        int lenS = h.lengthSteps, pad = h.pad;
                        if (st <= 12) padAt12 = pad;
                        if (vtype == 2 && st >= 8) continue;
                        if (vtype == 2) lenS = std::min (lenS, 8 - st);
                        if (vtype == 3 && st >= 8) pad = pt.home;
                        if (vtype == 1) { if (st >= 12) continue; lenS = std::min (lenS, 12 - st); }
                        addHit (pt, pad, g, st, lenS, fx[k]);
                    }
                    if (vtype == 1)
                        for (int st = 12; st < 16; ++st) addHit (pt, padAt12, g, st, 1, HitFx());
                }
            }
            for (auto& h : playHits) r->uses.push_back ({ h.chop, h.out, h.outLen });

            juce::String rhythm = pats['A'].rhythmName;
            r->structure << "  " << juce::String ((int) pats['A'].pads.size()) << " pads, " << rhythm;
        }
    }

    //==========================================================================
    // render the sample part
    const int outLen = (int) std::lround (totalBars * 4 * spb);
    auto slotStart = [&] (int i) { return (int) std::lround (i * slotLen); };
    auto wrap = [outLen] (int i) { return ((i % outLen) + outLen) % outLen; };

    juce::AudioBuffer<float> sample (2, outLen);
    sample.clear();
    {
        const int srcLen = srcBuf.getNumSamples();
        const int fadeIn = std::max (1, (int) (0.0015 * sr));
        const int tail = std::max (1, (int) (0.008 * sr));
        const int grainLen = std::max (64, (int) (0.045 * sr));

        for (int i = 0; i < totalSlots; ++i)
        {
            const auto& slot = timeline[(size_t) i];
            if (slot.hb < 0) continue;

            if (slot.fx == fxNone)
            {
                // a run of consecutive source half-beats: one read at one constant speed
                int j = i;
                while (j + 1 < totalSlots && continuous (timeline[(size_t) j], timeline[(size_t) j + 1])) ++j;
                const int start = slotStart (i);
                const int len = slotStart (j + 1) - start;
                const double s0 = srcPos (slot.hb), s1 = srcPos (timeline[(size_t) j].hb + 1);
                const double rate = juce::jlimit (0.5, 2.0, (s1 - s0) / std::max (1, len));
                const int fin = fadeIn, fout = tail;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* src = srcBuf.getReadPointer (ch);
                    float* dst = sample.getWritePointer (ch);
                    for (int n = 0; n < len + fout; ++n)
                    {
                        float g = 1.0f;
                        if (n < fin) g *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) n / (float) fin);
                        if (n >= len) g *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (n - len) / (float) fout);
                        dst[wrap (start + n)] += g * hermite (src, srcLen, s0 + n * rate);
                    }
                }
                i = j;
                continue;
            }
            const bool prevCont = i > 0 && continuous (timeline[(size_t) i - 1], slot);
            const bool nextCont = i + 1 < totalSlots && continuous (slot, timeline[(size_t) i + 1]);
            const int start = slotStart (i);
            const int len = slotStart (i + 1) - start;
            const double s0 = srcPos (slot.hb), s1 = srcPos (slot.hb + 1);
            double rate = juce::jlimit (0.5, 2.0, (s1 - s0) / std::max (1, len));

            if (slot.fx & fxPitch) rate *= slot.pitch;
            const bool rev = (slot.fx & fxReverse) != 0;
            const double readStart = rev ? s1 : s0;
            const double dir = rev ? -1.0 : 1.0;

            if (slot.fx & fxGrain)
            {
                // a smeared cloud of short grains from around the slice
                const int hopLen = grainLen / 3;
                for (int gpos = -grainLen / 2; gpos < len; gpos += hopLen)
                {
                    const double off = frng.nextDouble() * (s1 - s0) * 0.6;
                    const double gRate = rate * (1.0 + (frng.nextDouble() - 0.5) * 0.06) * (frng.nextFloat() < 0.15f ? 0.5 : 1.0);
                    const double from = rev ? s1 - off : s0 + off;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float* src = srcBuf.getReadPointer (ch);
                        float* dst = sample.getWritePointer (ch);
                        for (int n = 0; n < grainLen; ++n)
                        {
                            const int o = start + gpos + n;
                            if (o < start || o >= start + len + tail) continue;
                            dst[wrap (o)] += 0.55f * hann ((float) n / (float) grainLen) * hermite (src, srcLen, from + dir * n * gRate);
                        }
                    }
                }
                continue;
            }

            if (slot.fx & fxStutter)
            {
                const int div = std::max (1, slot.div);
                const int sub = std::max (16, len / div);
                const int fo = std::max (1, std::min (sub / 4, tail));
                for (int k = 0; k < div; ++k)
                {
                    const float gain = 1.0f - 0.06f * (float) k;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float* src = srcBuf.getReadPointer (ch);
                        float* dst = sample.getWritePointer (ch);
                        const int segOut = start + k * sub;
                        for (int n = 0; n < sub; ++n)
                        {
                            float g = gain;
                            if (n < fadeIn) g *= (float) n / (float) fadeIn;
                            if (n >= sub - fo) g *= (float) (sub - n) / (float) fo;
                            dst[wrap (segOut + n)] += g * hermite (src, srcLen, readStart + dir * n * rate);
                        }
                    }
                }
                continue;
            }

            // plain, reversed and/or pitched slice
            const int fin = (slot.fx == fxNone && prevCont) ? 0 : fadeIn;
            const int fout = (slot.fx == fxNone && nextCont) ? 0 : tail;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = srcBuf.getReadPointer (ch);
                float* dst = sample.getWritePointer (ch);
                for (int n = 0; n < len + fout; ++n)
                {
                    float g = 1.0f;
                    if (n < fin) g *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) n / (float) fin);
                    if (n >= len) g *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (n - len) / (float) fout);
                    dst[wrap (start + n)] += g * hermite (src, srcLen, readStart + dir * n * rate);
                }
            }
        }
    }

    // chops mode: every hit reads its pad from the attack on, choked by the next hit
    if (usePads)
    {
        const int srcLen = srcBuf.getNumSamples();
        const int fin = std::max (1, (int) (0.0015 * sr));
        for (auto& h : playHits)
        {
            const int start = (int) std::lround (h.out);
            const int len = std::max (2, (int) std::lround (h.outLen));
            const double rr = chopRate * h.pitch;
            const int div = std::max (1, h.div);
            const int sub = std::max (2, len / div);
            const int fout = std::max (1, std::min (sub / 3, (int) (0.012 * sr)));
            for (int k = 0; k < div; ++k)
            {
                const int segStart = start + k * sub;
                const int segLen = k == div - 1 ? len - k * sub : sub;
                const double from = h.reverse ? h.src + std::min (h.srcLen, segLen * rr) : h.src;
                const double dir = h.reverse ? -1.0 : 1.0;
                const float gain = 1.0f - 0.05f * (float) k;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* src = srcBuf.getReadPointer (ch);
                    float* dst = sample.getWritePointer (ch);
                    for (int n = 0; n < segLen; ++n)
                    {
                        float g = gain;
                        if (n < fin) g *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) n / (float) fin);
                        if (n >= segLen - fout) g *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (segLen - n) / (float) fout);
                        dst[wrap (segStart + n)] += g * hermite (src, srcLen, from + dir * n * rr);
                    }
                }
            }
        }
    }

    if (shouldExit && shouldExit()) return {};

    if (keyPitch)
        pitchShiftKeepLength (sample, pitchRatio, sr);
    if (shouldExit && shouldExit()) return {};

    wobble (sample, lab.wobble, sr, frng);
    crush (sample, lab.crush);

    //==========================================================================
    // drums
    juce::AudioBuffer<float> drums (2, outLen);
    drums.clear();
    std::vector<double> kickTimes;

    if (drumsOn)
    {
        DrumKit kit (*userKit (r->kit), sr);

        Groove gtype = params.groove;
        if (gtype == Groove::autoPick || gtype == Groove::numGrooves)
            gtype = (Groove) chooser.choose ("groove", { { (int) Groove::straight, 0.2f }, { (int) Groove::swing, 0.35f },
                                                          { (int) Groove::lazy, 0.25f }, { (int) Groove::drunk, 0.2f } }, params.drumSeed);
        decisions["groove"] = (int) gtype;
        auto groove = makeGroove (gtype, kit.defaultSwing(), drng);
        if (params.swing >= 50) groove.swing = (float) params.swing / 100.0f;
        r->grooveName = groove.name;

        const double stepLen = spb / 4.0;
        const double msToSamples = sr / 1000.0;

        const int baseHatStyle = chooser.choose ("hats", { { 0, 1 }, { 1, 1 }, { 2, 1 }, { 3, 1 }, { 4, 1 }, { 5, 1 }, { 6, 1 }, { 7, 1 } }, params.drumSeed);
        std::map<char, DrumPattern> patterns;
        for (auto& sec : r->sections)
        {
            if (patterns.count (sec.letter)) continue;
            int hatStyle = baseHatStyle;
            bool halfTime = false;
            if (sec.letter != 'A' && drng.nextFloat() < 0.5f) hatStyle = drng.nextInt (8);
            if ((sec.letter == 'C' || sec.letter == 'D') && drng.nextFloat() < 0.25f) halfTime = true;
            patterns[sec.letter] = makePattern (params.drums, hatStyle, halfTime, lab.drumChaos, drng);
        }

        std::vector<DrumHit> hits;
        for (auto& sec : r->sections)
        {
            for (int j = 0; j < sec.numBars; ++j)
            {
                const int g = sec.startBar + j;
                DrumPattern p = patterns[sec.letter];
                const int pb = j % 2;
                if (variationBar[(size_t) g])
                    applyFill (p, pb, drng.nextInt (lab.drumChaos > 0.3f ? 5 : 4));

                // section entry: drop the drums for the first beat now and then
                const bool dropIn = j == 0 && sec.startBar > 0 && drng.nextFloat() < 0.15f;

                for (int step = 0; step < 16; ++step)
                {
                    if (dropIn && step < 4) continue;
                    double t = (g * 16 + step) * stepLen;
                    if (step % 2 == 1) t += (2.0 * groove.swing - 1.0) * stepLen;
                    const size_t idx = (size_t) (pb * 16 + step);

                    auto add = [&] (int voice, float vel, float grooveMs, double jitterMs)
                    {
                        if (vel <= 0) return;
                        const double jitter = jitterMs > 0 ? (drng.nextDouble() - 0.5) * 2.0 * jitterMs * msToSamples : 0.0;
                        const float v = juce::jlimit (0.05f, 1.2f, vel * (1.0f + (drng.nextFloat() - 0.5f) * 0.1f));
                        const double when = std::max (0.0, t + grooveMs * msToSamples + jitter);
                        hits.push_back ({ when, voice, v });
                        if (voice == kick) kickTimes.push_back (when);
                    };
                    add (kick, p.kick[idx], groove.kickMs[(size_t) step], 0);
                    add (snare, p.snare[idx], groove.snareMs[(size_t) step], 0.8);
                    add (hatClosed, p.hat[idx], groove.hatMs[(size_t) step], 1.5);
                    add (hatOpen, p.open[idx], groove.hatMs[(size_t) step], 1.0);
                    add (rim, p.rim[idx], groove.snareMs[(size_t) step] * 0.5f, 0.5);
                }
            }
        }
        std::sort (hits.begin(), hits.end(), [] (auto& x, auto& y) { return x.time < y.time; });
        kit.render (hits, drums);
        for (auto& h : hits) r->drumEvents.push_back ({ h.time, h.voice, h.velocity });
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

    // warm, wide sample under the drums (like the records this is made for): the top above
    // ~6 kHz rolls off at 24 dB/oct so the hats own it, and the side of the mids gets a lift
    if (drumsOn)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int stage = 0; stage < 2; ++stage)
            {
                juce::IIRFilter lp;
                lp.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 6000.0, stage == 0 ? 0.54 : 1.31));
                lp.processSamples (sample.getWritePointer (ch), outLen);
            }
        // M/S: side x1.4 above ~250 Hz (the low end stays in the middle)
        juce::IIRFilter sideHp;
        sideHp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 250.0, 0.7));
        auto* left = sample.getWritePointer (0);
        auto* right = sample.getWritePointer (1);
        for (int i = 0; i < outLen; ++i)
        {
            const float m = 0.5f * (left[i] + right[i]);
            float sd = 0.5f * (left[i] - right[i]);
            sd += 0.4f * sideHp.processSingleSampleRaw (sd);
            left[i] = m + sd;
            right[i] = m - sd;
        }
    }

    if (drumsOn && params.ducking && ! kickTimes.empty())
    {
        // sidechain pump, shaped after the reference records: about -7 dB right on the kick,
        // held for ~90 ms, back by ~380 ms (raised-cosine release)
        std::vector<float> duck ((size_t) outLen, 1.0f);
        const int att = (int) (0.005 * sr), hold = (int) (0.090 * sr), rel = (int) (0.290 * sr);
        const float depth = juce::Decibels::decibelsToGain (-7.0f);
        for (double kt : kickTimes)
        {
            const int s = (int) kt - att / 2;     // start a touch early so the kick's attack is free
            for (int n = 0; n < att + hold + rel; ++n)
            {
                const int i = s + n;
                if (i < 0) continue;
                if (i >= outLen) break;
                double shape;
                if (n < att) shape = (double) n / att;
                else if (n < att + hold) shape = 1.0;
                else shape = 0.5 * (1.0 + std::cos (juce::MathConstants<double>::pi * (n - att - hold) / rel));
                const float g = (float) (1.0 - (1.0 - depth) * shape);
                duck[(size_t) i] = std::min (duck[(size_t) i], g);
            }
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = sample.getWritePointer (ch);
            for (int i = 0; i < outLen; ++i) d[i] *= duck[(size_t) i];
        }
    }

    // tape stops hit the whole beat, so the stems still add up
    for (auto& [start, len] : tapeStops)
    {
        tapeStop (sample, start, len);
        tapeStop (drums, start, len);
    }

    //==========================================================================
    // mix
    const float sampleGain = 0.75f, drumGain = 0.85f;
    r->noDrums.setSize (2, outLen);
    r->drums.setSize (2, outLen);
    r->beat.setSize (2, outLen);
    for (int ch = 0; ch < 2; ++ch)
    {
        r->noDrums.copyFrom (ch, 0, sample, ch, 0, outLen);
        r->noDrums.applyGain (ch, 0, outLen, sampleGain);
        r->drums.copyFrom (ch, 0, drums, ch, 0, outLen);
        r->drums.applyGain (ch, 0, outLen, drumGain);
    }

    if (! params.stereo)
        for (auto* b : { &r->noDrums, &r->drums })
        {
            b->addFrom (0, 0, *b, 1, 0, outLen);
            b->applyGain (0, 0, outLen, 0.5f);
            b->copyFrom (1, 0, *b, 0, 0, outLen);
        }

    for (int ch = 0; ch < 2; ++ch)
    {
        r->beat.copyFrom (ch, 0, r->noDrums, ch, 0, outLen);
        r->beat.addFrom (ch, 0, r->drums, ch, 0, outLen);
    }

    const float peak = std::max (r->beat.getMagnitude (0, outLen), 1.0e-6f);
    const float g = std::min (4.0f, 0.89f / peak);
    for (auto* b : { &r->beat, &r->noDrums, &r->drums }) b->applyGain (g);

    // master bus on the full mix: glue, warmth and loudness
    r->busDriveDb = MasterBus::findDrive (r->beat, sr);
    {
        MasterBus bus;
        bus.prepare (sr);
        bus.setDriveDb (r->busDriveDb);
        bus.process (r->beat);
    }

    //==========================================================================
    // chops: merge continuous plain half-beat slots (within a bar) into chops
    std::map<std::pair<int, int>, int> chopIndex;
    for (int bar = 0; bar < (usePads ? 0 : totalBars); ++bar)
    {
        int k = 0;
        while (k < 8)
        {
            const int i0 = bar * 8 + k;
            const int h0 = timeline[(size_t) i0].hb;
            if (h0 < 0) { ++k; continue; }
            int n = 1;
            while (k + n < 8 && continuous (timeline[(size_t) (i0 + n - 1)], timeline[(size_t) (i0 + n)])) ++n;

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
        const int srcLen = srcBuf.getNumSamples();
        const int fin = std::max (1, (int) (0.0015 * sr)), fout = std::max (1, (int) (0.006 * sr));
        for (size_t c = 0; c < r->chopList.size(); ++c)
        {
            const int off = (int) r->chopFileOffsets[c], len = lens[c];
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = srcBuf.getReadPointer (ch);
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
        if (keyPitch)
            pitchShiftKeepLength (r->chops, pitchRatio, sr);
        const float cp = std::max (r->chops.getMagnitude (0, r->chops.getNumSamples()), 1.0e-6f);
        r->chops.applyGain (std::min (4.0f, 0.89f / cp));
    }

    r->params.decisions = decisions;
    return r;
}

} // namespace bf

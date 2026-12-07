#include "ChopEngine.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace bf::chop
{

namespace
{
    float cosine (const std::array<float, 12>& a, const std::array<float, 12>& b)
    {
        float ab = 0, aa = 0, bb = 0;
        for (size_t i = 0; i < 12; ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
        return aa > 0 && bb > 0 ? ab / std::sqrt (aa * bb) : 0.0f;
    }

    /** Classic chop rhythms, one bar of 16ths each. Long notes first: soul chops breathe. */
    struct Rhythm { const char* name; std::vector<int> steps; float weight; };
    const std::vector<Rhythm>& rhythms()
    {
        static const std::vector<Rhythm> r
        {
            { "halves",  { 0, 8 },                  1.0f },
            { "thirds",  { 0, 6, 12 },              1.6f },
            { "push",    { 0, 6, 10, 12 },          1.5f },
            { "hook",    { 0, 6, 8, 14 },           1.5f },
            { "pocket",  { 0, 3, 8, 11 },           1.3f },
            { "dotted",  { 0, 3, 6, 8, 11, 14 },    1.0f },
            { "bounce",  { 0, 4, 6, 10, 12 },       0.9f },
            { "lead",    { 0, 2, 8, 10, 14 },       0.8f },
            { "pulse",   { 0, 4, 8, 12 },           0.8f },
        };
        return r;
    }

    int pickRhythm (juce::Random& rng, int avoid = -1)
    {
        float total = 0;
        for (int i = 0; i < (int) rhythms().size(); ++i) if (i != avoid) total += rhythms()[(size_t) i].weight;
        float x = rng.nextFloat() * total;
        for (int i = 0; i < (int) rhythms().size(); ++i)
        {
            if (i == avoid) continue;
            x -= rhythms()[(size_t) i].weight;
            if (x <= 0) return i;
        }
        return 0;
    }

    /** A melodic walk over the pads that keeps returning home. */
    int nextPad (int cur, int home, int numPads, juce::Random& rng)
    {
        // mostly forward through the pads (they are in the record's order, so the phrase keeps
        // its melodic sense), sometimes back or home, rarely the same chop twice in a row
        const float x = rng.nextFloat();
        int p;
        if (x < 0.45f)      p = cur + 1;
        else if (x < 0.57f) p = home;
        else if (x < 0.72f) p = cur - 1;
        else if (x < 0.82f) p = cur + 2;
        else if (x < 0.87f) p = cur;
        else                p = rng.nextInt (numPads);
        p = (p % numPads + numPads) % numPads;
        if (p == cur && x >= 0.87f) p = (cur + 1) % numPads;
        return p;
    }

    /** Fills the hits of a pattern: two bars, the second answers the first. */
    void fillHits (Pattern& pt, int rhythm1, int startPad, juce::Random& rng)
    {
        const int numPads = (int) pt.pads.size();
        const int bars = pt.steps / 16;
        const float y = rng.nextFloat();
        const int rhythm2 = y < 0.6f ? rhythm1 : pickRhythm (rng, rhythm1);
        const bool mixedSecond = y >= 0.6f && y < 0.75f;   // first half like bar 1, second half new

        std::vector<int> bar1Pads;
        int cur = startPad;
        pt.hits.clear();
        for (int bar = 0; bar < bars; ++bar)
        {
            const auto& r1 = rhythms()[(size_t) rhythm1].steps;
            const auto& r2 = rhythms()[(size_t) rhythm2].steps;
            std::vector<int> steps;
            if (bar % 2 == 0) steps = r1;
            else if (mixedSecond)
            {
                for (int s : r1) if (s < 8) steps.push_back (s);
                for (int s : r2) if (s >= 8) steps.push_back (s);
            }
            else steps = r2;

            for (size_t k = 0; k < steps.size(); ++k)
            {
                int pad;
                if (bar == 0)
                {
                    pad = k == 0 ? startPad : nextPad (cur, pt.home, numPads, rng);
                    bar1Pads.push_back (pad);
                }
                else if (steps[k] < 8 && k < bar1Pads.size())
                    pad = bar1Pads[k];                                   // call ...
                else
                    pad = nextPad (cur, pt.home, numPads, rng);          // ... and response
                cur = pad;
                pt.hits.push_back ({ bar * 16 + steps[k], pad, 1 });
            }
        }

        // a phrase, not one chop stuck on repeat: enough different pads, and the home pad on at
        // most ~40 % of the hits (the first hit of each bar stays home)
        auto distinct = [&]
        {
            std::vector<bool> seen ((size_t) numPads, false);
            int n = 0;
            for (auto& h : pt.hits) if (! seen[(size_t) h.pad]) { seen[(size_t) h.pad] = true; ++n; }
            return n;
        };
        const int want = std::min (pt.hits.size() >= 6 ? 4 : 3, numPads);
        for (int guard = 0; distinct() < want && guard < 16; ++guard)
        {
            std::vector<bool> seen ((size_t) numPads, false);
            for (auto& h : pt.hits) seen[(size_t) h.pad] = true;
            int unused = -1;
            for (int p = 0; p < numPads && unused < 0; ++p) if (! seen[(size_t) p]) unused = p;
            if (unused < 0) break;
            const int idx = 1 + rng.nextInt (std::max (1, (int) pt.hits.size() - 1));
            if (idx < (int) pt.hits.size()) pt.hits[(size_t) idx].pad = unused;
        }

        {
            int homeHits = 0;
            for (auto& h : pt.hits) if (h.pad == pt.home) ++homeHits;
            for (size_t k = 1; k < pt.hits.size() && homeHits * 5 > (int) pt.hits.size() * 2; ++k)
                if (pt.hits[k].pad == pt.home && pt.hits[k].step % 16 != 0)
                {
                    pt.hits[k].pad = (pt.hits[k - 1].pad + 1) % numPads;
                    if (pt.hits[k].pad == pt.home) pt.hits[k].pad = (pt.home + 1) % numPads;
                    --homeHits;
                }
        }

        for (size_t k = 0; k < pt.hits.size(); ++k)
        {
            const int next = k + 1 < pt.hits.size() ? pt.hits[k + 1].step : pt.steps;
            pt.hits[k].lengthSteps = std::max (1, next - pt.hits[k].step);
        }
        pt.rhythmName = rhythms()[(size_t) rhythm1].name;
    }
}

//==============================================================================
std::vector<Onset> detectOnsets (const juce::AudioBuffer<float>& src, double sr, double from, double to)
{
    constexpr int order = 10, N = 1 << order, hop = 256;
    const int len = src.getNumSamples();
    const int s0 = juce::jlimit (0, len, (int) from - N);
    const int s1 = juce::jlimit (0, len, (int) to + N);
    const int numFrames = (s1 - s0 - N) / hop;
    std::vector<Onset> out;
    if (numFrames < 8) return out;

    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) N), buf ((size_t) N * 2);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);

    // pitch class of every bin between 200 Hz and 5 kHz
    std::vector<int> pc ((size_t) N / 2, -1);
    for (int k = 1; k < N / 2; ++k)
    {
        const double f = k * sr / N;
        if (f < 200.0 || f > 5000.0) continue;
        pc[(size_t) k] = ((int) std::lround (12.0 * std::log2 (f / 440.0)) + 9 + 1200) % 12;
    }

    std::vector<float> flux ((size_t) numFrames, 0.0f), prev ((size_t) N / 2, 0.0f);
    std::vector<std::array<float, 12>> chroma ((size_t) numFrames);
    const float* L = src.getReadPointer (0);
    const float* R = src.getReadPointer (src.getNumChannels() > 1 ? 1 : 0);
    for (int f = 0; f < numFrames; ++f)
    {
        const int base = s0 + f * hop;
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N; ++i) buf[(size_t) i] = 0.5f * (L[base + i] + R[base + i]) * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buf.data());
        float fl = 0;
        auto& c = chroma[(size_t) f];
        c.fill (0.0f);
        for (int k = 1; k < N / 2; ++k)
        {
            const float m = std::log1p (100.0f * buf[(size_t) k]);
            fl += std::max (0.0f, m - prev[(size_t) k]);
            prev[(size_t) k] = m;
            if (pc[(size_t) k] >= 0) c[(size_t) pc[(size_t) k]] += buf[(size_t) k] * buf[(size_t) k];
        }
        flux[(size_t) f] = f == 0 ? 0.0f : fl;
    }

    float maxFlux = 1.0e-9f;
    for (float v : flux) maxFlux = std::max (maxFlux, v);

    const int minGap = std::max (1, (int) (0.08 * sr / hop));
    const int ctx = std::max (2, (int) (0.25 * sr / hop));   // 250 ms of harmony before / after
    int last = -minGap;
    for (int f = 2; f < numFrames - 2; ++f)
    {
        const int a = std::max (0, f - 16), b = std::min (numFrames - 1, f + 16);
        float mean = 0;
        for (int i = a; i <= b; ++i) mean += flux[(size_t) i];
        mean /= (float) (b - a + 1);
        const float v = flux[(size_t) f];
        if (v < mean * 1.35f + 0.04f * maxFlux) continue;
        bool peak = true;
        for (int i = f - 3; i <= f + 3 && peak; ++i)
            if (i != f && i >= 0 && i < numFrames && flux[(size_t) i] > v) peak = false;
        if (! peak || f - last < minGap) continue;
        last = f;

        // the attack sits in the newest part of the frame: start a few ms before the quietest
        // point just ahead of it, so the chop keeps its attack
        const int guess = s0 + f * hop + N / 2;
        const int w = (int) (0.002 * sr);
        int bestPos = guess;
        float bestE = 1.0e9f;
        for (int p = guess - (int) (0.025 * sr); p <= guess + (int) (0.004 * sr); p += w)
        {
            if (p < 0 || p + w >= len) continue;
            float e = 0;
            for (int i = 0; i < w; ++i) e += std::abs (L[p + i]) + std::abs (R[p + i]);
            if (e < bestE) { bestE = e; bestPos = p; }
        }
        const double pos = std::max (0.0, (double) bestPos - 0.002 * sr);
        if (pos < from || pos >= to) continue;

        Onset o;
        o.pos = pos;
        o.strength = v / maxFlux;
        std::array<float, 12> before {}, after {};
        for (int i = std::max (0, f - ctx); i < f; ++i) for (size_t j = 0; j < 12; ++j) before[j] += chroma[(size_t) i][j];
        for (int i = f; i < std::min (numFrames, f + ctx); ++i) for (size_t j = 0; j < 12; ++j) after[j] += chroma[(size_t) i][j];
        o.novelty = juce::jlimit (0.0f, 1.0f, 1.0f - cosine (before, after));
        o.chroma = after;
        out.push_back (o);
    }
    return out;
}

//==============================================================================
Pattern makePattern (const std::vector<Onset>& onsets, double regionStart, double regionEnd,
                     double srcBeat, int bars, juce::Random& rng)
{
    Pattern pt;
    pt.steps = std::max (1, bars) * 16;

    std::vector<int> cand;
    for (int i = 0; i < (int) onsets.size(); ++i)
        if (onsets[(size_t) i].pos >= regionStart && onsets[(size_t) i].pos < regionEnd)
            cand.push_back (i);
    if (cand.size() < 3) return pt;

    auto score = [&] (int i) { return 0.55f * onsets[(size_t) i].strength + 0.45f * std::min (1.0f, 2.5f * onsets[(size_t) i].novelty); };

    // natural length: the chord lasts until the harmony changes (or 2 beats at most); a mere
    // drum hit or a repeated note does not end it
    auto naturalLength = [&] (int i)
    {
        const double p = onsets[(size_t) i].pos;
        for (size_t j = (size_t) i + 1; j < onsets.size(); ++j)
        {
            if (onsets[j].pos > p + 2.0 * srcBeat) break;
            if (onsets[j].pos >= p + 0.45 * srcBeat && onsets[j].novelty > 0.12f
                && cosine (onsets[j].chroma, onsets[(size_t) i].chroma) < 0.9f)
                return juce::jlimit (0.5 * srcBeat, 2.0 * srcBeat, onsets[j].pos - p);
        }
        return 2.0 * srcBeat;
    };

    const int wantPads = std::min ((int) cand.size(), std::array<int, 5> { 5, 6, 6, 7, 8 } [(size_t) rng.nextInt (5)]);

    // home pad: one of the strongest harmonic attacks, preferably early in the region (a downbeat)
    std::vector<int> byScore = cand;
    std::sort (byScore.begin(), byScore.end(), [&] (int a, int b)
    {
        const float ea = onsets[(size_t) a].pos < regionStart + 4 * srcBeat ? 0.1f : 0.0f;
        const float eb = onsets[(size_t) b].pos < regionStart + 4 * srcBeat ? 0.1f : 0.0f;
        return score (a) + ea > score (b) + eb;
    });
    std::vector<int> chosen { byScore[(size_t) rng.nextInt (std::min (3, (int) byScore.size()))] };
    const auto& homeChroma = onsets[(size_t) chosen[0]].chroma;

    while ((int) chosen.size() < wantPads)
    {
        std::vector<std::pair<int, float>> opts;
        for (int c : cand)
        {
            if (std::find (chosen.begin(), chosen.end(), c) != chosen.end()) continue;
            float minDist = 1.0f;
            bool tooClose = false;
            for (int u : chosen)
            {
                minDist = std::min (minDist, 1.0f - cosine (onsets[(size_t) c].chroma, onsets[(size_t) u].chroma));
                if (std::abs (onsets[(size_t) c].pos - onsets[(size_t) u].pos) < 0.4 * srcBeat) tooClose = true;
            }
            if (tooClose) continue;
            opts.push_back ({ c, score (c) + 0.5f * std::min (1.0f, 3.0f * minDist)
                                 + 0.25f * cosine (onsets[(size_t) c].chroma, homeChroma) });
        }
        if (opts.empty()) break;
        std::sort (opts.begin(), opts.end(), [] (auto& a, auto& b) { return a.second > b.second; });
        chosen.push_back (opts[(size_t) rng.nextInt (std::min (3, (int) opts.size()))].first);
    }
    if (chosen.size() < 3) return pt;

    const int homeOnset = chosen[0];
    std::sort (chosen.begin(), chosen.end(), [&] (int a, int b) { return onsets[(size_t) a].pos < onsets[(size_t) b].pos; });
    for (int i = 0; i < (int) chosen.size(); ++i)
    {
        pt.pads.push_back ({ onsets[(size_t) chosen[(size_t) i]].pos, naturalLength (chosen[(size_t) i]) });
        if (chosen[(size_t) i] == homeOnset) pt.home = i;
    }

    fillHits (pt, pickRhythm (rng), pt.home, rng);
    return pt;
}

Pattern variantOf (const Pattern& base, juce::Random& rng)
{
    Pattern pt = base;
    if (pt.pads.size() < 2) return pt;
    int start = rng.nextInt ((int) pt.pads.size());
    if (start == pt.home) start = (start + 1) % (int) pt.pads.size();
    int avoid = 0;
    for (int i = 0; i < (int) rhythms().size(); ++i) if (base.rhythmName == rhythms()[(size_t) i].name) avoid = i;
    fillHits (pt, pickRhythm (rng, avoid), start, rng);
    return pt;
}

} // namespace bf::chop

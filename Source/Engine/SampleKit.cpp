#include "SampleKit.h"
#include "DrumSynth.h"
#include <algorithm>
#include <cmath>

namespace bf
{

namespace
{
    struct Hit
    {
        int start = 0, end = 0;     // samples
        float peak = 0;             // RMS of the first 30 ms
        float low = 0, high = 0;    // share of energy below ~150 Hz / above ~5 kHz in the first 80 ms
        float pre = 0;              // RMS just before the onset relative to peak (bleed)
        float decayMs = 0;          // time until the level drops by 20 dB
        int voice = -1;
    };

    /** One-pole filter coefficient for a cutoff. */
    float onePole (double hz, double sr) { return (float) std::exp (-2.0 * juce::MathConstants<double>::pi * hz / sr); }
}

int classifyOneShot (const juce::AudioBuffer<float>& b, double sr)
{
    const int n = b.getNumSamples();
    if (n < 16) return snare;
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float v = 0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch) v += b.getSample (ch, i);
        x[(size_t) i] = v;
    }
    // skip leading silence
    float peak = 0;
    for (float v : x) peak = std::max (peak, std::abs (v));
    if (peak <= 0) return snare;
    int a = 0;
    while (a < n - 1 && std::abs (x[(size_t) a]) < 0.05f * peak) ++a;

    const float aL = onePole (150.0, sr), aH = onePole (5000.0, sr);
    float l1 = 0, l2 = 0, h1 = 0;
    double e = 0, el = 0, eh = 0;
    const int a80 = std::min (n, a + (int) (0.08 * sr));
    for (int i = a; i < a80; ++i)
    {
        const float v = x[(size_t) i];
        l1 = aL * l1 + (1 - aL) * v;
        l2 = aL * l2 + (1 - aL) * l1;
        h1 = aH * h1 + (1 - aH) * v;
        e += (double) v * v; el += (double) l2 * l2; eh += (double) (v - h1) * (v - h1);
    }
    if (e <= 0) return snare;
    const float low = (float) (el / e), high = (float) (eh / e);

    // decay: time until a 5 ms window falls 20 dB under the first 30 ms
    const int w = std::max (32, (int) (0.005 * sr));
    double e30 = 0;
    const int a30 = std::min (n, a + (int) (0.03 * sr));
    for (int i = a; i < a30; ++i) e30 += (double) x[(size_t) i] * x[(size_t) i];
    const double ref = std::sqrt (e30 / std::max (1, a30 - a));
    float decayMs = (float) (n - a) * 1000.0f / (float) sr;
    for (int i = a30; i + w < n; i += w)
    {
        double ew = 0;
        for (int j = i; j < i + w; ++j) ew += (double) x[(size_t) j] * x[(size_t) j];
        if (std::sqrt (ew / w) < 0.1 * ref) { decayMs = (float) (i - a) * 1000.0f / (float) sr; break; }
    }

    if (low > 0.45f) return kick;
    if (high > 0.35f && low < 0.08f) return decayMs > 160.0f ? hatOpen : hatClosed;
    if (low < 0.12f && high < 0.25f && decayMs < 90.0f) return rim;
    return snare;
}

std::shared_ptr<SampleKitSounds> extractSampleKit (const juce::AudioBuffer<float>& stem, double sr)
{
    auto kit = std::make_shared<SampleKitSounds>();
    kit->sampleRate = sr;
    const int n = stem.getNumSamples();
    if (n < (int) sr) return kit;

    // mono
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float v = 0;
        for (int ch = 0; ch < stem.getNumChannels(); ++ch) v += stem.getSample (ch, i);
        x[(size_t) i] = v / (float) std::max (1, stem.getNumChannels());
    }

    // band signals: low (< 150 Hz) and high (> 5 kHz) via one-pole filters
    std::vector<float> lo ((size_t) n), hi ((size_t) n);
    {
        const float aL = onePole (150.0, sr), aH = onePole (5000.0, sr);
        float l1 = 0, l2 = 0, h1 = 0;
        for (int i = 0; i < n; ++i)
        {
            l1 = aL * l1 + (1 - aL) * x[(size_t) i];
            l2 = aL * l2 + (1 - aL) * l1;
            lo[(size_t) i] = l2;
            h1 = aH * h1 + (1 - aH) * x[(size_t) i];
            hi[(size_t) i] = x[(size_t) i] - h1;
        }
    }

    // frame RMS (~5.8 ms frames at 44.1 kHz)
    const int hop = std::max (64, (int) (sr * 0.0058));
    const int frames = n / hop;
    std::vector<float> rms ((size_t) frames);
    float maxRms = 0;
    for (int f = 0; f < frames; ++f)
    {
        double e = 0;
        for (int i = f * hop; i < (f + 1) * hop; ++i) e += (double) x[(size_t) i] * x[(size_t) i];
        rms[(size_t) f] = (float) std::sqrt (e / hop);
        maxRms = std::max (maxRms, rms[(size_t) f]);
    }
    if (maxRms < 1.0e-4f) return kit;

    // onsets: clear rise over the recent average
    std::vector<int> onsets;
    const int minGap = (int) (0.06 * sr / hop);
    for (int f = 8; f < frames - 1; ++f)
    {
        float avg = 0;
        for (int k = f - 8; k < f; ++k) avg += rms[(size_t) k];
        avg /= 8.0f;
        if (rms[(size_t) f] > 0.08f * maxRms && rms[(size_t) f] > 2.0f * avg + 0.01f * maxRms
            && rms[(size_t) f] >= rms[(size_t) f - 1]
            && (onsets.empty() || f - onsets.back() >= minGap))
            onsets.push_back (f);
    }
    if (onsets.empty()) return kit;

    // describe every hit
    std::vector<Hit> hits;
    for (size_t k = 0; k < onsets.size(); ++k)
    {
        Hit h;
        // refine the onset to the first sample above 10 % of the frame's peak, a bit before
        int s = std::max (0, onsets[k] * hop - hop);
        float framePeak = 0;
        for (int i = s; i < std::min (n, s + 2 * hop); ++i) framePeak = std::max (framePeak, std::abs (x[(size_t) i]));
        while (s < n - 1 && std::abs (x[(size_t) s]) < 0.1f * framePeak) ++s;
        h.start = std::max (0, s - (int) (0.001 * sr));
        const int next = k + 1 < onsets.size() ? onsets[k + 1] * hop - hop / 2 : n;
        h.end = std::min ({ n, next, h.start + (int) (0.6 * sr) });
        if (h.end - h.start < (int) (0.03 * sr)) continue;

        const int a = h.start, a30 = std::min (h.end, a + (int) (0.03 * sr)), a80 = std::min (h.end, a + (int) (0.08 * sr));
        double e = 0, el = 0, eh = 0;
        for (int i = a; i < a80; ++i)
        {
            e += (double) x[(size_t) i] * x[(size_t) i];
            el += (double) lo[(size_t) i] * lo[(size_t) i];
            eh += (double) hi[(size_t) i] * hi[(size_t) i];
        }
        if (e <= 1.0e-12) continue;
        h.low = (float) (el / e);
        h.high = (float) (eh / e);
        double e30 = 0;
        for (int i = a; i < a30; ++i) e30 += (double) x[(size_t) i] * x[(size_t) i];
        h.peak = (float) std::sqrt (e30 / std::max (1, a30 - a));

        double ep = 0;
        const int p0 = std::max (0, a - (int) (0.02 * sr));
        for (int i = p0; i < a; ++i) ep += (double) x[(size_t) i] * x[(size_t) i];
        h.pre = a > p0 ? (float) std::sqrt (ep / (a - p0)) / std::max (1.0e-6f, h.peak) : 0.0f;

        // decay: first 5 ms window after the peak whose RMS is 20 dB below the peak
        const int w = std::max (32, (int) (0.005 * sr));
        h.decayMs = (float) (h.end - h.start) * 1000.0f / (float) sr;
        for (int i = a30; i + w < h.end; i += w)
        {
            double ew = 0;
            for (int j = i; j < i + w; ++j) ew += (double) x[(size_t) j] * x[(size_t) j];
            if (std::sqrt (ew / w) < 0.1 * h.peak) { h.decayMs = (float) (i - a) * 1000.0f / (float) sr; break; }
        }

        // classify
        if (h.low > 0.45f)                                  h.voice = kick;
        else if (h.high > 0.35f && h.low < 0.08f)           h.voice = h.decayMs > 160.0f ? hatOpen : hatClosed;
        else if (h.low < 0.12f && h.high < 0.25f && h.decayMs < 90.0f) h.voice = rim;
        else if (h.low < 0.35f)                             h.voice = snare;
        else continue;   // ambiguous (toms, kick + snare together, ...)
        hits.push_back (h);
    }

    // pick the cleanest, loud, long-enough hit of every voice
    const float wantMs[] = { 300.0f, 220.0f, 80.0f, 250.0f, 120.0f };
    const float level[]  = { 0.9f, 0.75f, 0.38f, 0.32f, 0.4f };
    for (int v = 0; v < numDrumVoices; ++v)
    {
        float loudest = 0;
        for (auto& h : hits) if (h.voice == v) loudest = std::max (loudest, h.peak);
        const Hit* best = nullptr;
        float bestScore = -1.0e9f;
        for (auto& h : hits)
        {
            if (h.voice != v || h.peak < 0.35f * loudest) continue;
            const float lenMs = (float) (h.end - h.start) * 1000.0f / (float) sr;
            const float score = h.peak / loudest
                              - 1.5f * std::min (1.0f, h.pre)
                              + 0.6f * std::min (1.0f, lenMs / wantMs[v])
                              + (v == kick ? h.low : 0.0f) + (v == hatClosed || v == hatOpen ? h.high : 0.0f);
            if (score > bestScore) { bestScore = score; best = &h; }
        }
        if (best == nullptr) continue;

        const int len = std::min (best->end - best->start, (int) (wantMs[v] * 2.0f * 0.001f * sr));
        juce::AudioBuffer<float> b (1, len);
        float peak = 0;
        for (int i = 0; i < len; ++i)
        {
            float g = 1.0f;
            const int fadeIn = std::max (1, (int) (0.0007 * sr)), fadeOut = std::max (1, std::min (len / 3, (int) (0.02 * sr)));
            if (i < fadeIn) g = (float) i / (float) fadeIn;
            if (i >= len - fadeOut) g *= (float) (len - i) / (float) fadeOut;
            const float s = x[(size_t) (best->start + i)] * g;
            b.setSample (0, i, s);
            peak = std::max (peak, std::abs (s));
        }
        if (peak < 1.0e-5f) continue;
        b.applyGain (level[v] / peak);
        kit->sounds[(size_t) v] = std::move (b);
    }

    // only open hats in the sample: a closed hat is the first 70 ms of one
    auto& closed = kit->sounds[hatClosed];
    const auto& open = kit->sounds[hatOpen];
    if (closed.getNumSamples() == 0 && open.getNumSamples() > 0)
    {
        const int len = std::min (open.getNumSamples(), (int) (0.07 * sr));
        const int fade = std::max (1, (int) (0.025 * sr));
        closed.setSize (1, len);
        for (int i = 0; i < len; ++i)
            closed.setSample (0, i, open.getSample (0, i) * (i >= len - fade ? (float) (len - i) / (float) fade : 1.0f) * (level[hatClosed] / level[hatOpen]));
    }
    return kit;
}

} // namespace bf

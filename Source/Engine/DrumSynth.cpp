#include "DrumSynth.h"
#include "UserKits.h"
#include <cmath>

namespace bf
{

namespace
{
    struct KitParams
    {
        const char* name;
        // kick
        float kickStartHz, kickEndHz, kickPitchDecay, kickDecay, kickClick, kickDrive, kickGain;
        // snare
        float snareToneHz, snareToneDecay, snareNoiseDecay, snareNoiseHP, snareNoiseLP, snareNoiseMix, snareGain;
        // hats
        float hatPitch, hatHP, hatDecay, hatOpenDecay, hatGain;
        // colour
        float lowpass;     // Hz applied to all sounds
        int bits;          // 0 = off
        float swing;
    };

    // Eight kits with different characters: dusty, punchy, lo-fi, 808-ish, etc.
    const KitParams kits[] =
    {
        // name          kS    kE   kPD    kD    clk   drv  kG    sT    sTD    sND   sHP   sLP    sMix sG    hP   hHP   hD     hOD   hG    LP     bits sw
        { "Dusty",      150,  48,  0.030f, 0.32f, 0.35f, 2.2f, 1.0f, 190, 0.060f, 0.16f, 900, 7000, 0.70f, 0.80f, 1.0f, 7000, 0.035f, 0.30f, 0.30f, 9000, 12, 0.57f },
        { "Punch",      180,  52,  0.022f, 0.26f, 0.60f, 3.0f, 1.0f, 210, 0.050f, 0.13f, 1200, 11000, 0.65f, 0.85f, 1.1f, 7500, 0.030f, 0.25f, 0.28f, 16000, 0, 0.54f },
        { "Lo-Fi",      130,  45,  0.035f, 0.38f, 0.25f, 1.8f, 1.0f, 175, 0.070f, 0.20f, 700, 5000, 0.75f, 0.75f, 0.9f, 6000, 0.045f, 0.35f, 0.26f, 5200, 10, 0.60f },
        { "Boom",       120,  40,  0.060f, 0.75f, 0.20f, 1.6f, 1.0f, 200, 0.055f, 0.15f, 1000, 9000, 0.70f, 0.78f, 1.0f, 7200, 0.030f, 0.28f, 0.27f, 12000, 0, 0.55f },
        { "Crisp",      170,  55,  0.020f, 0.24f, 0.70f, 2.6f, 0.95f, 230, 0.040f, 0.11f, 1600, 13000, 0.60f, 0.90f, 1.25f, 8500, 0.025f, 0.22f, 0.30f, 18000, 0, 0.52f },
        { "Vinyl",      140,  47,  0.032f, 0.34f, 0.30f, 2.0f, 1.0f, 185, 0.065f, 0.18f, 800, 6500, 0.72f, 0.80f, 0.95f, 6500, 0.040f, 0.32f, 0.27f, 7000, 11, 0.58f },
        { "Heavy",      160,  44,  0.040f, 0.45f, 0.45f, 3.6f, 1.05f, 170, 0.080f, 0.17f, 700, 8000, 0.68f, 0.85f, 0.9f, 7000, 0.038f, 0.30f, 0.26f, 11000, 0, 0.56f },
        { "Tight",      200,  60,  0.015f, 0.18f, 0.55f, 2.4f, 0.95f, 250, 0.035f, 0.09f, 1800, 12000, 0.55f, 0.82f, 1.2f, 9000, 0.020f, 0.18f, 0.28f, 15000, 0, 0.53f },
    };

    constexpr int kitCount = (int) (sizeof (kits) / sizeof (kits[0]));

    struct Noise
    {
        explicit Noise (juce::uint32 seed) : state (seed ? seed : 1u) {}
        float next()
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) (state & 0xffffff) / (float) 0x7fffff - 1.0f;
        }
        juce::uint32 state;
    };

    juce::AudioBuffer<float> makeBuffer (double sr, double seconds)
    {
        juce::AudioBuffer<float> b (1, std::max (16, (int) (sr * seconds)));
        b.clear();
        return b;
    }

    void filter (juce::AudioBuffer<float>& b, const juce::IIRCoefficients& c)
    {
        juce::IIRFilter f;
        f.setCoefficients (c);
        f.processSamples (b.getWritePointer (0), b.getNumSamples());
    }

    void colour (juce::AudioBuffer<float>& b, double sr, const KitParams& k)
    {
        if (k.lowpass < sr * 0.45)
            filter (b, juce::IIRCoefficients::makeLowPass (sr, k.lowpass, 0.7));

        if (k.bits > 0)
        {
            const float steps = (float) (1 << (k.bits - 1));
            auto* d = b.getWritePointer (0);
            for (int i = 0; i < b.getNumSamples(); ++i)
                d[i] = std::round (d[i] * steps) / steps;
        }

        // short fade out so nothing clicks at the end of the buffer
        auto* d = b.getWritePointer (0);
        const int n = b.getNumSamples(), fade = std::min (n, (int) (sr * 0.004));
        for (int i = 0; i < fade; ++i)
            d[n - 1 - i] *= (float) i / (float) fade;

        const float peak = b.getMagnitude (0, 0, n);
        if (peak > 0) b.applyGain (1.0f / peak);
    }

    juce::AudioBuffer<float> synthKick (double sr, const KitParams& k)
    {
        auto b = makeBuffer (sr, k.kickDecay * 5.0);
        auto* d = b.getWritePointer (0);
        Noise noise (0x1234u);
        double phase = 0;
        const float drive = k.kickDrive, norm = std::tanh (drive);
        float lp = 0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const double f = k.kickEndHz + (k.kickStartHz - k.kickEndHz) * std::exp (-t / k.kickPitchDecay);
            phase += juce::MathConstants<double>::twoPi * f / sr;
            const float attack = (float) std::min (1.0, t / 0.0008);
            const float amp = attack * (float) std::exp (-t / k.kickDecay);
            lp += 0.35f * (noise.next() - lp);
            const float click = k.kickClick * lp * (float) std::exp (-t / 0.0025);
            const float s = (float) std::sin (phase) * amp + click;
            d[i] = std::tanh (drive * s) / norm;
        }
        colour (b, sr, k);
        return b;
    }

    juce::AudioBuffer<float> synthSnare (double sr, const KitParams& k)
    {
        auto b = makeBuffer (sr, std::max (k.snareNoiseDecay, k.snareToneDecay) * 5.0);
        juce::AudioBuffer<float> noise (1, b.getNumSamples());
        Noise rng (0xbeefu);
        for (int i = 0; i < noise.getNumSamples(); ++i)
            noise.setSample (0, i, rng.next());
        filter (noise, juce::IIRCoefficients::makeHighPass (sr, k.snareNoiseHP, 0.7));
        filter (noise, juce::IIRCoefficients::makeLowPass (sr, std::min ((double) k.snareNoiseLP, sr * 0.45), 0.7));

        auto* d = b.getWritePointer (0);
        const auto* nz = noise.getReadPointer (0);
        const double tp = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const float attack = (float) std::min (1.0, t / 0.0005);
            const float tone = (float) (std::sin (tp * k.snareToneHz * t) * std::exp (-t / k.snareToneDecay)
                                        + 0.5 * std::sin (tp * k.snareToneHz * 1.47 * t) * std::exp (-t / (k.snareToneDecay * 0.7)));
            const float nse = nz[i] * (float) std::exp (-t / k.snareNoiseDecay) * 2.5f;
            d[i] = attack * std::tanh (1.6f * ((1.0f - k.snareNoiseMix) * tone + k.snareNoiseMix * nse));
        }
        colour (b, sr, k);
        return b;
    }

    juce::AudioBuffer<float> synthHat (double sr, const KitParams& k, float decay)
    {
        auto b = makeBuffer (sr, decay * 5.0 + 0.01);
        auto* d = b.getWritePointer (0);
        static const double ratios[] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
        Noise rng (0x5eedu);
        double phases[6] = {};
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            float metal = 0;
            for (int j = 0; j < 6; ++j)
            {
                phases[j] += ratios[j] * k.hatPitch / sr;
                phases[j] -= std::floor (phases[j]);
                metal += phases[j] < 0.5 ? 1.0f : -1.0f;
            }
            const float s = metal / 6.0f * 0.6f + rng.next() * 0.4f;
            const float attack = (float) std::min (1.0, t / 0.0004);
            d[i] = s * attack * (float) std::exp (-t / decay);
        }
        filter (b, juce::IIRCoefficients::makeHighPass (sr, std::min ((double) k.hatHP, sr * 0.4), 0.8));
        filter (b, juce::IIRCoefficients::makeHighPass (sr, std::min ((double) k.hatHP, sr * 0.4), 0.8));
        colour (b, sr, k);
        return b;
    }

    juce::AudioBuffer<float> synthRim (double sr, const KitParams& k)
    {
        auto b = makeBuffer (sr, 0.08);
        auto* d = b.getWritePointer (0);
        Noise rng (0x77u);
        const double tp = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            d[i] = (float) ((std::sin (tp * 1750 * t) * 0.7 + std::sin (tp * 820 * t) * 0.5) * std::exp (-t / 0.012)
                            + rng.next() * 0.3 * std::exp (-t / 0.004));
        }
        filter (b, juce::IIRCoefficients::makeHighPass (sr, 400.0, 0.7));
        colour (b, sr, k);
        return b;
    }
}

int DrumKit::numKits() { return kitCount; }

static juce::AudioBuffer<float> resampleMono (const juce::AudioBuffer<float>& in, double from, double to)
{
    const double ratio = from / to;
    const int outLen = std::max (1, (int) (in.getNumSamples() / ratio));
    juce::AudioBuffer<float> out (1, outLen);
    const float* src = in.getReadPointer (0);
    for (int i = 0; i < outLen; ++i)
    {
        const double pos = i * ratio;
        const int i0 = (int) pos;
        const float f = (float) (pos - i0);
        const float a = src[std::min (i0, in.getNumSamples() - 1)], b = src[std::min (i0 + 1, in.getNumSamples() - 1)];
        out.setSample (0, i, a + (b - a) * f);
    }
    return out;
}

juce::String DrumKit::kitName (int kitNumber)
{
    if (kitNumber == sampleKitNumber()) return "Sample";
    if (kitNumber >= userkits::firstUserKitId) { auto n = userkits::nameForId (kitNumber); return n.isNotEmpty() ? n : "User kit"; }
    return kits[juce::jlimit (1, kitCount, kitNumber) - 1].name;
}

DrumKit::DrumKit (int kitNumber, double sr, const SampleKitSounds* fromSample)
{
    const bool useSample = kitNumber == sampleKitNumber() && fromSample != nullptr;
    const auto& k = kits[(useSample ? 1 : juce::jlimit (1, kitCount, kitNumber)) - 1];
    sounds[kick]      = synthKick (sr, k);
    sounds[snare]     = synthSnare (sr, k);
    sounds[hatClosed] = synthHat (sr, k, k.hatDecay);
    sounds[hatOpen]   = synthHat (sr, k, k.hatOpenDecay);
    sounds[rim]       = synthRim (sr, k);

    sounds[kick].applyGain (k.kickGain);
    sounds[snare].applyGain (k.snareGain);
    sounds[hatClosed].applyGain (k.hatGain);
    sounds[hatOpen].applyGain (k.hatGain * 0.8f);
    sounds[rim].applyGain (0.35f);
    swing = k.swing;

    if (useSample)
    {
        for (int v = 0; v < numDrumVoices; ++v)
        {
            const auto& src = fromSample->sounds[(size_t) v];
            if (src.getNumSamples() == 0) continue;
            sounds[(size_t) v] = std::abs (fromSample->sampleRate - sr) > 0.5 ? resampleMono (src, fromSample->sampleRate, sr) : src;
        }
        // no open hat in the sample: a longer, quieter closed hat
        if (fromSample->sounds[hatOpen].getNumSamples() == 0 && fromSample->sounds[hatClosed].getNumSamples() > 0)
        {
            sounds[hatOpen] = sounds[hatClosed];
            sounds[hatOpen].applyGain (0.8f);
        }
        swing = 0.56f;
    }
}

DrumKit::DrumKit (const CustomKit& custom, double sr) : DrumKit (1, sr)
{
    for (int v = 0; v < numDrumVoices; ++v)
        for (auto& b : custom.sounds[(size_t) v])
            variations[(size_t) v].push_back (std::abs (custom.sampleRate - sr) > 0.5 ? resampleMono (b, custom.sampleRate, sr) : b);

    // no open hat: a quieter closed hat; no closed hat: the start of the open one
    if (variations[hatOpen].empty() && ! variations[hatClosed].empty())
        for (auto b : variations[hatClosed]) { b.applyGain (0.8f); variations[hatOpen].push_back (std::move (b)); }
    if (variations[hatClosed].empty() && ! variations[hatOpen].empty())
        for (auto& o : variations[hatOpen])
        {
            const int len = std::min (o.getNumSamples(), (int) (0.08 * sr));
            juce::AudioBuffer<float> b (1, len);
            for (int i = 0; i < len; ++i)
                b.setSample (0, i, o.getSample (0, i) * 1.15f * (i > len * 2 / 3 ? (float) (len - i) / (float) (len - len * 2 / 3) : 1.0f));
            variations[hatClosed].push_back (std::move (b));
        }
    for (int v = 0; v < numDrumVoices; ++v)
        if (! variations[(size_t) v].empty())
            sounds[(size_t) v] = variations[(size_t) v].front();
    swing = 0.56f;
}

void DrumKit::render (const std::vector<DrumHit>& hits, juce::AudioBuffer<float>& out) const
{
    std::array<int, numDrumVoices> nextVariation {};
    const int len = out.getNumSamples();
    for (size_t h = 0; h < hits.size(); ++h)
    {
        const auto& hit = hits[h];
        const auto& vars = variations[(size_t) hit.voice];
        const auto& s = vars.empty() ? sounds[(size_t) hit.voice]
                                     : vars[(size_t) (nextVariation[(size_t) hit.voice]++ % (int) vars.size())];
        const int start = (int) std::lround (hit.time);
        if (start >= len) continue;

        int n = std::min (s.getNumSamples(), len - start);

        // an open hat is choked by the next hat
        if (hit.voice == hatOpen)
            for (size_t j = h + 1; j < hits.size(); ++j)
                if (hits[j].voice == hatClosed || hits[j].voice == hatOpen)
                {
                    n = std::min (n, (int) std::lround (hits[j].time) - start);
                    break;
                }

        if (n <= 0) continue;

        const bool isHat = hit.voice == hatClosed || hit.voice == hatOpen;
        const float gL = hit.velocity * (isHat ? (1.0f - pan) : 1.0f);
        const float gR = hit.velocity * (isHat ? (1.0f + pan) * 0.9f : 1.0f);
        const auto* src = s.getReadPointer (0);
        auto* l = out.getWritePointer (0, start);
        auto* r = out.getWritePointer (1, start);
        const int fade = std::min (n, 48);
        for (int i = 0; i < n; ++i)
        {
            float v = src[i];
            if (n < s.getNumSamples() && i >= n - fade)
                v *= (float) (n - i) / (float) fade;
            l[i] += v * gL;
            r[i] += v * gR;
        }
    }
}

} // namespace bf

#include "DrumSynth.h"
#include "UserKits.h"
#include <cmath>

namespace bf
{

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

juce::String DrumKit::kitName (int kitId)
{
    auto n = userkits::nameForId (kitId);
    return n.isNotEmpty() ? n : juce::String ("No kit");
}

bool DrumKit::isEmpty() const
{
    for (auto& v : variations) if (! v.empty()) return false;
    return true;
}

DrumKit::DrumKit (const CustomKit& custom, double sr)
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
}

void DrumKit::render (const std::vector<DrumHit>& hits, juce::AudioBuffer<float>& out) const
{
    std::array<int, numDrumVoices> nextVariation {};
    const int len = out.getNumSamples();
    for (size_t h = 0; h < hits.size(); ++h)
    {
        const auto& hit = hits[h];
        const auto& vars = variations[(size_t) hit.voice];
        if (vars.empty()) continue;
        const auto& s = vars[(size_t) (nextVariation[(size_t) hit.voice]++ % (int) vars.size())];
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
        // balance of the voices, measured on the reference beats: the kick leads (~8 dB over
        // the snare at the low end), hats sit back
        static constexpr float voiceGain[numDrumVoices] = { 1.26f, 1.0f, 0.84f, 0.84f, 0.9f };
        const float v = hit.velocity * voiceGain[hit.voice];
        const float gL = v * (isHat ? (1.0f - pan) : 1.0f);
        const float gR = v * (isHat ? (1.0f + pan) * 0.9f : 1.0f);
        const auto* src = s.getReadPointer (0);
        auto* l = out.getWritePointer (0, start);
        auto* r = out.getWritePointer (1, start);
        const int fade = std::min (n, 48);
        for (int i = 0; i < n; ++i)
        {
            float x = src[i];
            if (n < s.getNumSamples() && i >= n - fade)
                x *= (float) (n - i) / (float) fade;
            l[i] += x * gL;
            r[i] += x * gR;
        }
    }
}

} // namespace bf

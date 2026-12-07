#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <vector>

namespace bf
{

/** The bus that makes the Beat sound finished: a slow glue compressor, drive into a soft
    saturator, and a peak limiter with a ceiling just under 0 dBFS. It runs on the live
    preview (sample by sample) and on the exported Beat file, so both sound the same.

    The drive is measured per beat (findDrive), so quiet and loud samples end up at about
    the same loudness, close to finished boom bap / lo-fi records (about -10 LUFS). */
class MasterBus
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0 ? sampleRate : 44100.0;
        rmsCoef  = coef (0.030);
        grAtt    = coef (0.010);
        grRel    = coef (0.160);
        limRel   = coef (0.080);
        // warm tilt: a little more sub, a softer top (the reference records are dark)
        for (auto& f : lowShelf)  f.setCoefficients (juce::IIRCoefficients::makeLowShelf (sr, 90.0, 0.7, juce::Decibels::decibelsToGain (2.0f)));
        for (auto& f : highShelf) f.setCoefficients (juce::IIRCoefficients::makeHighShelf (sr, std::min (7000.0, 0.4 * sr), 0.6, juce::Decibels::decibelsToGain (-3.0f)));
        reset();
    }

    void reset()
    {
        ms = 0; gr = 0; limGain = 1;
        for (auto& f : lowShelf) f.reset();
        for (auto& f : highShelf) f.reset();
    }

    void setDriveDb (float db) { drive = juce::Decibels::decibelsToGain (db); }

    void process (float& l, float& r) noexcept
    {
        l = highShelf[0].processSingleSampleRaw (lowShelf[0].processSingleSampleRaw (l));
        r = highShelf[1].processSingleSampleRaw (lowShelf[1].processSingleSampleRaw (r));

        // glue: RMS detector, 2.5:1 above -16 dBFS, slow and smooth
        const float in2 = 0.5f * (l * l + r * r);
        ms = in2 + rmsCoef * (ms - in2);
        const float levelDb = 10.0f * std::log10 (ms + 1.0e-10f);
        const float over = levelDb - thresholdDb;
        const float target = over > 0 ? over * (1.0f - 1.0f / ratio) : 0.0f;
        gr = target + (target > gr ? grAtt : grRel) * (gr - target);
        const float g = std::pow (10.0f, -gr / 20.0f) * drive;
        l *= g;
        r *= g;

        // warm saturation: linear for small signals, rounds the peaks off
        l = sat (l);
        r = sat (r);

        // limiter: instant attack, smooth release, nothing above the ceiling
        const float peak = std::max (std::abs (l), std::abs (r));
        const float need = peak > ceiling ? ceiling / peak : 1.0f;
        limGain = need < limGain ? need : need + limRel * (limGain - need);
        l *= limGain;
        r *= limGain;
    }

    void process (juce::AudioBuffer<float>& b) noexcept
    {
        auto* l = b.getWritePointer (0);
        auto* r = b.getWritePointer (b.getNumChannels() > 1 ? 1 : 0);
        for (int i = 0; i < b.getNumSamples(); ++i)
            process (l[i], r[i]);
    }

    /** The drive (dB) that brings this mix to about targetRmsDb (dBFS RMS) after the bus. */
    static float findDrive (const juce::AudioBuffer<float>& mix, double sampleRate, float targetRmsDb = -12.0f)
    {
        // measured on a copy at a quarter of the rate (2-sample average): close enough for the
        // loudness and four times faster; the search runs the bus seven times
        const int n = mix.getNumSamples() / 4;
        if (n <= 0) return 0.0f;
        std::vector<float> dl ((size_t) n), dr ((size_t) n);
        {
            const auto* l = mix.getReadPointer (0);
            const auto* r = mix.getReadPointer (mix.getNumChannels() > 1 ? 1 : 0);
            for (int i = 0; i < n; ++i)
            {
                dl[(size_t) i] = 0.5f * (l[4 * i] + l[4 * i + 1]);
                dr[(size_t) i] = 0.5f * (r[4 * i] + r[4 * i + 1]);
            }
        }
        auto rmsAfter = [&] (float driveDb)
        {
            MasterBus bus;
            bus.prepare (sampleRate / 4.0);
            bus.setDriveDb (driveDb);
            double sum = 0;
            for (int i = 0; i < n; ++i)
            {
                float a = dl[(size_t) i], b = dr[(size_t) i];
                bus.process (a, b);
                sum += 0.5 * (a * a + b * b);
            }
            return (float) (10.0 * std::log10 (sum / n + 1.0e-12));
        };
        float lo = 0.0f, hi = 12.0f;
        if (rmsAfter (lo) >= targetRmsDb) return lo;
        for (int it = 0; it < 6; ++it)
        {
            const float mid = 0.5f * (lo + hi);
            (rmsAfter (mid) < targetRmsDb ? lo : hi) = mid;
        }
        return 0.5f * (lo + hi);
    }

private:
    float coef (double seconds) const { return (float) std::exp (-1.0 / (seconds * sr)); }

    static float sat (float x) noexcept
    {
        // soft knee at 0.5, approaches 1.0
        const float a = std::abs (x);
        if (a <= 0.5f) return x;
        const float y = 0.5f + 0.5f * std::tanh ((a - 0.5f) * 2.0f);
        return x < 0 ? -y : y;
    }

    double sr = 44100.0;
    juce::IIRFilter lowShelf[2], highShelf[2];
    float rmsCoef = 0, grAtt = 0, grRel = 0, limRel = 0;
    float ms = 0, gr = 0, limGain = 1;
    float drive = 1.0f;
    static constexpr float thresholdDb = -16.0f, ratio = 2.5f, ceiling = 0.944f;   // -0.5 dBFS
};

} // namespace bf

#include "Export.h"
#include "MasterBus.h"
#include <cmath>

namespace bf
{

juce::String stemLabel (Stem s)
{
    switch (s)
    {
        case Stem::beat:      return "Beat";
        case Stem::noDrums:   return "No drums";
        case Stem::drums:     return "Drums";
        case Stem::chops:     return "Chops";
        case Stem::chopsMidi: return "Chops MIDI";
        case Stem::drumsMidi: return "Drums MIDI";
    }
    return {};
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate,
               double bpm, int numBeats, const std::vector<double>& cuePoints)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return false;

    std::unordered_map<juce::String, juce::String> meta;
    if (bpm > 0)
    {
        meta[juce::WavAudioFormat::acidBeats] = juce::String (numBeats);
        meta[juce::WavAudioFormat::acidTempo] = juce::String (bpm, 3);
        meta[juce::WavAudioFormat::acidNumerator] = "4";
        meta[juce::WavAudioFormat::acidDenominator] = "4";
        meta[juce::WavAudioFormat::acidStretch] = "1";
    }
    if (! cuePoints.empty())
    {
        meta["NumCuePoints"] = juce::String ((int) cuePoints.size());
        meta["NumCueLabels"] = juce::String ((int) cuePoints.size());
        for (size_t i = 0; i < cuePoints.size(); ++i)
        {
            const auto p = "Cue" + juce::String ((int) i);
            meta[p + "Identifier"] = juce::String ((int) i + 1);
            meta[p + "Offset"] = juce::String ((juce::int64) std::llround (cuePoints[i]));
            meta[p + "BlockStart"] = "0";
            meta[p + "ChunkStart"] = "0";
            const auto l = "CueLabel" + juce::String ((int) i);
            meta[l + "Identifier"] = juce::String ((int) i + 1);
            meta[l + "Text"] = "Chop " + juce::String ((int) i + 1);
        }
    }

    juce::WavAudioFormat wav;
    const auto options = juce::AudioFormatWriterOptions{}
                             .withSampleRate (sampleRate)
                             .withNumChannels (audio.getNumChannels())
                             .withBitsPerSample (24)
                             .withMetadataValues (meta);
    auto writer = wav.createWriterFor (stream, options);
    if (writer == nullptr)
        return false;
    return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

bool writeChopsMidi (const juce::File& file, const Render& render)
{
    constexpr int ppq = 960;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / render.bpm)), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "BeatFlip chops"), 0);

    auto toTicks = [&] (double samples) { return std::round (samples / render.samplesPerBeat * ppq); };

    for (auto& u : render.uses)
    {
        const int note = juce::jlimit (0, 127, 60 + u.chop);
        const double on = toTicks (u.outStart);
        const double off = std::max (on + 1, toTicks (u.outStart + u.outLength) - 1);
        seq.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, note), off);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), toTicks (render.numBars * 4 * render.samplesPerBeat));
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (out.failedToOpen())
        return false;
    return mf.writeTo (out, 1);
}

bool writeDrumsMidi (const juce::File& file, const Render& render)
{
    constexpr int ppq = 960;
    static const int notes[] = { 36, 38, 42, 46, 37 };   // kick, snare, closed hat, open hat, rim
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / render.bpm)), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "BeatFlip drums"), 0);

    const double sixteenth = ppq / 4.0;
    for (auto& e : render.drumEvents)
    {
        const double on = std::round (e.time / render.samplesPerBeat * ppq);
        const int note = notes[juce::jlimit (0, 4, e.voice)];
        const auto vel = (juce::uint8) juce::jlimit (1, 127, (int) std::lround (e.velocity * 110.0f));
        seq.addEvent (juce::MidiMessage::noteOn (10, note, vel), on);
        seq.addEvent (juce::MidiMessage::noteOff (10, note), on + sixteenth * 0.9);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), render.numBars * 4.0 * ppq);
    seq.sort();
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    file.deleteFile();
    juce::FileOutputStream out (file);
    if (out.failedToOpen())
        return false;
    return mf.writeTo (out, 1);
}

juce::File writeStem (const Render& render, Stem stem, const juce::File& folder, const juce::String& baseName, float drumGain)
{
    if (! folder.createDirectory())
        return {};

    const auto name = juce::File::createLegalFileName (baseName + " - " + stemLabel (stem));
    const int beats = render.numBars * 4;

    switch (stem)
    {
        case Stem::beat:
        {
            auto f = folder.getChildFile (name + ".wav");
            if (std::abs (drumGain - 1.0f) < 0.001f)
                return writeWav (f, render.beat, render.sampleRate, render.bpm, beats) ? f : juce::File();
            juce::AudioBuffer<float> mix (render.noDrums);
            for (int ch = 0; ch < mix.getNumChannels(); ++ch)
                mix.addFrom (ch, 0, render.drums, ch, 0, mix.getNumSamples(), drumGain);
            {
                MasterBus bus;
                bus.prepare (render.sampleRate);
                bus.setDriveDb (render.busDriveDb);
                bus.process (mix);
            }
            const float peak = mix.getMagnitude (0, mix.getNumSamples());
            if (peak > 0.99f) mix.applyGain (0.99f / peak);
            return writeWav (f, mix, render.sampleRate, render.bpm, beats) ? f : juce::File();
        }
        case Stem::drums:
        {
            auto f = folder.getChildFile (name + ".wav");
            return writeWav (f, render.drums, render.sampleRate, render.bpm, beats) ? f : juce::File();
        }
        case Stem::drumsMidi:
        {
            auto f = folder.getChildFile (name + ".mid");
            return writeDrumsMidi (f, render) ? f : juce::File();
        }
        case Stem::noDrums:
        {
            auto f = folder.getChildFile (name + ".wav");
            return writeWav (f, render.noDrums, render.sampleRate, render.bpm, beats) ? f : juce::File();
        }
        case Stem::chops:
        {
            auto f = folder.getChildFile (name + ".wav");
            const int chopBeats = (int) std::lround (render.chops.getNumSamples() / render.samplesPerBeat);
            return writeWav (f, render.chops, render.sampleRate, render.bpm, chopBeats, render.chopFileOffsets) ? f : juce::File();
        }
        case Stem::chopsMidi:
        {
            auto f = folder.getChildFile (name + ".mid");
            return writeChopsMidi (f, render) ? f : juce::File();
        }
    }
    return {};
}

} // namespace bf

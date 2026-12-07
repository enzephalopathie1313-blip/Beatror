#pragma once

#include "Types.h"

namespace bf
{

/** The user's drum kits on disk:
        <user app data>/BeatFlip/kits/<Kit name>/{kick,snare,hat,openhat,rim}/<one-shots>
    The folder layout is the whole format, so kits can also be edited in Explorer / Finder. */
namespace userkits
{
    constexpr int numVoices = 5;
    juce::String voiceFolder (int voice);     // "kick", "snare", "hat", "openhat", "rim"
    juce::String voiceLabel (int voice);      // "KICK", "SNARE", ...

    juce::File root();
    bool isAudioFile (const juce::File&);

    /** Stable id of a kit (>= firstUserKitId), derived from its name. */
    constexpr int firstUserKitId = 1000;
    int idForName (const juce::String& name);

    /** Name of a user kit id, for menus and the taste panel (empty if unknown). */
    juce::String nameForId (int id);

    struct Info
    {
        juce::String name;
        int id = 0;
        juce::File folder;
        std::array<int, numVoices> counts {};
        int total() const { int n = 0; for (int c : counts) n += c; return n; }
    };

    /** Lists the kits on disk (sorted by name) and refreshes the id -> name table. */
    std::vector<Info> scan();

    /** Loads every sound of a kit (mono, max 3 s, peak-normalised per voice level). */
    std::shared_ptr<CustomKit> load (const Info&, juce::AudioFormatManager&);

    /** Voice guessed from the file name (kick, bd, snare, sd, clap, hh, oh, rim, perc, ...), or -1. */
    int voiceFromName (const juce::String& fileName);

    /** Voice of a file: name first, then spectrum. */
    int classifyFile (const juce::File&, juce::AudioFormatManager&);

    /** Makes a unique, legal kit name. */
    juce::String uniqueName (const juce::String& wanted);

    juce::File create (const juce::String& name);                     // empty kit
    /** Copies the audio files of a folder (recursively, up to 200) into a new kit, sorted by voice. */
    juce::File importFolder (const juce::File& folder, juce::AudioFormatManager&, int& numImported);
    /** Copies files into one voice of a kit (voice -1 = classify each file). Returns how many were added. */
    int addFiles (const juce::File& kitFolder, int voice, const juce::Array<juce::File>& files, juce::AudioFormatManager&);
    void clearVoice (const juce::File& kitFolder, int voice);
    bool remove (const juce::File& kitFolder);
    /** Writes one-shots (e.g. the ones cut from the sample) as a new kit. */
    juce::File saveSounds (const juce::String& name, const std::array<juce::AudioBuffer<float>, numVoices>& sounds, double sampleRate);
}

} // namespace bf

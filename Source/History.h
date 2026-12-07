#pragma once

#include "Engine/Types.h"
#include <juce_events/juce_events.h>

/** One generated beat. Only parameters are stored; the audio is regenerated on recall. */
struct HistoryEntry
{
    juce::String id;
    juce::String samplePath, sampleName;
    juce::int64 time = 0;     // ms since epoch
    int number = 1;           // n-th generation for this sample
    int bars = 32;
    double bpm = 0;
    int kit = 1;
    bf::GenParams params;
    bool favourite = false;

    juce::String describe() const;   // "32b 85 BPM k05"
    juce::String timeText() const;   // "12/04 23:47"
};

/** Generation history shared by all plugin instances (stored as JSON in the user's app-data folder). */
class History : public juce::ChangeBroadcaster
{
public:
    History();

    const std::vector<HistoryEntry>& getEntries() const noexcept { return entries; }
    const HistoryEntry* find (const juce::String& id) const;

    void add (const HistoryEntry&);
    void update (const HistoryEntry&);
    void toggleFavourite (const juce::String& id);
    void remove (const juce::String& id);
    int nextNumberFor (const juce::String& samplePath) const;

    void reload();
    static juce::File getFile();

private:
    void save();
    std::vector<HistoryEntry> entries;
    static constexpr size_t maxEntries = 1000;
};

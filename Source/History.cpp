#include "History.h"

juce::String HistoryEntry::describe() const
{
    juce::String s = juce::String (bars) + "b " + juce::String (juce::roundToInt (bpm)) + " "
         + (params.drums == bf::DrumsMode::none ? juce::String ("--") : (kit >= 1000 ? juce::String ("k*") : "k" + juce::String (kit).paddedLeft ('0', 2)));
    if (params.lab.isActive()) s << " *";
    return s;
}

juce::String HistoryEntry::timeText() const
{
    const juce::Time t (time);
    if (t.toString (true, false) == juce::Time::getCurrentTime().toString (true, false))
        return t.formatted ("%H:%M");
    return t.formatted ("%m/%d %H:%M");
}

History::History()
{
    reload();
}

juce::File History::getFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("BeatFlip").getChildFile ("history.json");
}

void History::reload()
{
    entries.clear();
    const auto json = juce::JSON::parse (getFile());
    if (auto* arr = json.getArray())
    {
        for (auto& v : *arr)
        {
            HistoryEntry e;
            e.id = v["id"].toString();
            e.samplePath = v["samplePath"].toString();
            e.sampleName = v["sampleName"].toString();
            e.time = (juce::int64) v["time"];
            e.number = (int) v["number"];
            e.bars = (int) v["bars"];
            e.bpm = (double) v["bpm"];
            e.kit = (int) v["kit"];
            e.params = bf::GenParams::fromVar (v["params"]);
            e.favourite = (bool) v["favourite"];
            if (e.id.isNotEmpty())
                entries.push_back (e);
        }
    }
    sendChangeMessage();
}

void History::save()
{
    juce::Array<juce::var> arr;
    for (auto& e : entries)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", e.id);
        o->setProperty ("samplePath", e.samplePath);
        o->setProperty ("sampleName", e.sampleName);
        o->setProperty ("time", e.time);
        o->setProperty ("number", e.number);
        o->setProperty ("bars", e.bars);
        o->setProperty ("bpm", e.bpm);
        o->setProperty ("kit", e.kit);
        o->setProperty ("params", e.params.toVar());
        o->setProperty ("favourite", e.favourite);
        arr.add (juce::var (o));
    }
    getFile().getParentDirectory().createDirectory();
    getFile().replaceWithText (juce::JSON::toString (juce::var (arr), false));
}

const HistoryEntry* History::find (const juce::String& id) const
{
    for (auto& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

void History::add (const HistoryEntry& e)
{
    entries.insert (entries.begin(), e);

    // keep favourites, drop the oldest others
    while (entries.size() > maxEntries)
    {
        auto it = std::find_if (entries.rbegin(), entries.rend(), [] (auto& x) { return ! x.favourite; });
        if (it == entries.rend()) break;
        entries.erase (std::next (it).base());
    }
    save();
    sendChangeMessage();
}

void History::update (const HistoryEntry& e)
{
    for (auto& x : entries)
        if (x.id == e.id) x = e;
    save();
    sendChangeMessage();
}

void History::toggleFavourite (const juce::String& id)
{
    for (auto& e : entries)
        if (e.id == id) e.favourite = ! e.favourite;
    save();
    sendChangeMessage();
}

void History::remove (const juce::String& id)
{
    entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (auto& e) { return e.id == id; }), entries.end());
    save();
    sendChangeMessage();
}

int History::nextNumberFor (const juce::String& samplePath) const
{
    int n = 0;
    for (auto& e : entries)
        if (e.samplePath == samplePath) n = std::max (n, e.number);
    return n + 1;
}

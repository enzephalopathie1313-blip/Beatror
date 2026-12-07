#include "UserKits.h"
#include "SampleKit.h"
#include "DrumSynth.h"
#include "Export.h"
#include <map>
#include <mutex>

namespace bf
{
namespace userkits
{

namespace
{
    std::mutex namesLock;
    std::map<int, juce::String> namesById;

    const float voiceLevel[numVoices] = { 0.9f, 0.75f, 0.38f, 0.32f, 0.4f };
}

juce::String voiceFolder (int v)
{
    const char* n[] = { "kick", "snare", "hat", "openhat", "rim" };
    return juce::isPositiveAndBelow (v, numVoices) ? n[v] : "";
}

juce::String voiceLabel (int v)
{
    const char* n[] = { "KICK", "SNARE", "HAT", "OPEN HAT", "RIM / PERC" };
    return juce::isPositiveAndBelow (v, numVoices) ? n[v] : "";
}

juce::File root()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("BeatFlip").getChildFile ("kits");
}

bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

int idForName (const juce::String& name)
{
    return firstUserKitId + (int) ((juce::uint32) name.toLowerCase().hashCode() % 1000000u);
}

juce::String nameForId (int id)
{
    std::lock_guard<std::mutex> l (namesLock);
    auto it = namesById.find (id);
    return it != namesById.end() ? it->second : juce::String();
}

static juce::Array<juce::File> soundsIn (const juce::File& dir)
{
    juce::Array<juce::File> out;
    for (auto& f : dir.findChildFiles (juce::File::findFiles, false))
        if (isAudioFile (f)) out.add (f);
    out.sort();
    return out;
}

std::vector<Info> scan()
{
    std::vector<Info> kits;
    root().createDirectory();
    for (auto& dir : root().findChildFiles (juce::File::findDirectories, false))
    {
        Info info;
        info.name = dir.getFileName();
        info.id = idForName (info.name);
        info.folder = dir;
        for (int v = 0; v < numVoices; ++v)
            info.counts[(size_t) v] = soundsIn (dir.getChildFile (voiceFolder (v))).size();
        kits.push_back (info);
    }
    std::sort (kits.begin(), kits.end(), [] (const Info& a, const Info& b) { return a.name.compareNatural (b.name) < 0; });

    std::lock_guard<std::mutex> l (namesLock);
    namesById.clear();
    for (auto& k : kits) namesById[k.id] = k.name;
    return kits;
}

static juce::AudioBuffer<float> readMono (const juce::File& f, juce::AudioFormatManager& fm, double& rate)
{
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples <= 0) return {};
    rate = r->sampleRate;
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (3.0 * r->sampleRate));
    juce::AudioBuffer<float> tmp ((int) std::max (1u, r->numChannels), n);
    r->read (&tmp, 0, n, 0, true, true);
    juce::AudioBuffer<float> mono (1, n);
    mono.clear();
    for (int ch = 0; ch < tmp.getNumChannels(); ++ch)
        mono.addFrom (0, 0, tmp, ch, 0, n, 1.0f / (float) tmp.getNumChannels());
    // short fade-out so cut files do not click
    const int fade = std::min (n, (int) (0.005 * rate));
    for (int i = 0; i < fade; ++i) mono.setSample (0, n - 1 - i, mono.getSample (0, n - 1 - i) * (float) i / (float) fade);
    return mono;
}

static juce::AudioBuffer<float> resampleTo (const juce::AudioBuffer<float>& in, double from, double to)
{
    if (std::abs (from - to) < 0.5) return in;
    const double ratio = from / to;
    const int outLen = std::max (1, (int) (in.getNumSamples() / ratio));
    juce::AudioBuffer<float> out (1, outLen);
    const float* s = in.getReadPointer (0);
    const int n = in.getNumSamples();
    for (int i = 0; i < outLen; ++i)
    {
        const double pos = i * ratio;
        const int i0 = (int) pos;
        const float f = (float) (pos - i0);
        out.setSample (0, i, s[std::min (i0, n - 1)] * (1 - f) + s[std::min (i0 + 1, n - 1)] * f);
    }
    return out;
}

std::shared_ptr<CustomKit> load (const Info& info, juce::AudioFormatManager& fm)
{
    auto kit = std::make_shared<CustomKit>();
    kit->name = info.name;
    kit->id = info.id;
    kit->sampleRate = 44100.0;
    for (int v = 0; v < numVoices; ++v)
        for (auto& f : soundsIn (info.folder.getChildFile (voiceFolder (v))))
        {
            if (kit->sounds[(size_t) v].size() >= 32) break;
            double rate = 44100.0;
            auto b = readMono (f, fm, rate);
            if (b.getNumSamples() < 16) continue;
            b = resampleTo (b, rate, kit->sampleRate);
            const float peak = b.getMagnitude (0, b.getNumSamples());
            if (peak < 1.0e-5f) continue;
            b.applyGain (voiceLevel[v] / peak);
            kit->sounds[(size_t) v].push_back (std::move (b));
        }
    return kit;
}

int voiceFromName (const juce::String& fileName)
{
    const auto name = fileName.toLowerCase();
    juce::StringArray tokens;
    tokens.addTokens (name.replaceCharacters ("_-.()[]+&,", "          "), " ", "");
    tokens.removeEmptyStrings();
    auto token = [&] (std::initializer_list<const char*> list)
    {
        for (auto* t : list) if (tokens.contains (t)) return true;
        return false;
    };
    auto contains = [&] (std::initializer_list<const char*> list)
    {
        for (auto* t : list) if (name.contains (t)) return true;
        return false;
    };

    if (contains ({ "open", "opn" }) && contains ({ "hat", "hh", "hihat" })) return hatOpen;
    if (token ({ "oh", "ohh", "ohat" }) || contains ({ "openhat", "ride", "crash", "cymbal" })) return hatOpen;
    if (contains ({ "kick", "kik", "bassdrum", "bass drum", "808" }) || token ({ "bd", "kck" })) return kick;
    if (contains ({ "snare", "snr", "clap", "clp" }) || token ({ "sd", "sn", "cp" })) return snare;
    if (contains ({ "hat", "hihat", "shaker", "shkr", "tamb" }) || token ({ "hh", "ch", "chh" })) return hatClosed;
    if (contains ({ "rim", "perc", "tom", "cowbell", "bell", "snap", "click", "conga", "bongo", "block", "stick" })) return rim;
    return -1;
}

int classifyFile (const juce::File& f, juce::AudioFormatManager& fm)
{
    const int byName = voiceFromName (f.getFileNameWithoutExtension());
    if (byName >= 0) return byName;
    double rate = 44100.0;
    const auto b = readMono (f, fm, rate);
    return b.getNumSamples() > 0 ? classifyOneShot (b, rate) : -1;
}

juce::String uniqueName (const juce::String& wanted)
{
    auto base = juce::File::createLegalFileName (wanted.trim()).substring (0, 40).trim();
    if (base.isEmpty()) base = "My kit";
    auto name = base;
    for (int i = 2; root().getChildFile (name).exists(); ++i)
        name = base + " " + juce::String (i);
    return name;
}

juce::File create (const juce::String& name)
{
    const auto dir = root().getChildFile (uniqueName (name));
    for (int v = 0; v < numVoices; ++v) dir.getChildFile (voiceFolder (v)).createDirectory();
    return dir;
}

static juce::File uniqueTarget (const juce::File& dir, const juce::File& src)
{
    auto t = dir.getChildFile (src.getFileName());
    for (int i = 2; t.exists(); ++i)
        t = dir.getChildFile (src.getFileNameWithoutExtension() + " " + juce::String (i) + src.getFileExtension());
    return t;
}

int addFiles (const juce::File& kitFolder, int voice, const juce::Array<juce::File>& files, juce::AudioFormatManager& fm)
{
    int added = 0;
    for (auto& f : files)
    {
        if (! f.existsAsFile() || ! isAudioFile (f) || f.getSize() > 30 * 1024 * 1024) continue;
        const int v = voice >= 0 ? voice : classifyFile (f, fm);
        if (! juce::isPositiveAndBelow (v, numVoices)) continue;
        const auto dir = kitFolder.getChildFile (voiceFolder (v));
        dir.createDirectory();
        if (f.copyFileTo (uniqueTarget (dir, f))) ++added;
    }
    return added;
}

juce::File importFolder (const juce::File& folder, juce::AudioFormatManager& fm, int& numImported)
{
    juce::Array<juce::File> files;
    for (auto& f : folder.findChildFiles (juce::File::findFiles, true))
    {
        if (isAudioFile (f)) files.add (f);
        if (files.size() >= 200) break;
    }
    numImported = 0;
    if (files.isEmpty()) return {};
    const auto kit = create (folder.getFileName());

    // a folder that is itself named "kick", "snares", ... decides the voice of its files
    juce::Array<juce::File> rest;
    for (auto& f : files)
    {
        const int byFolder = voiceFromName (f.getParentDirectory().getFileName());
        if (f.getParentDirectory() != folder && byFolder >= 0)
            numImported += addFiles (kit, byFolder, { f }, fm);
        else
            rest.add (f);
    }
    numImported += addFiles (kit, -1, rest, fm);
    if (numImported == 0) { kit.deleteRecursively(); return {}; }
    return kit;
}

void clearVoice (const juce::File& kitFolder, int voice)
{
    for (auto& f : soundsIn (kitFolder.getChildFile (voiceFolder (voice))))
        f.deleteFile();
}

bool remove (const juce::File& kitFolder)
{
    if (kitFolder.getParentDirectory() != root()) return false;   // never delete anything else
    return kitFolder.moveToTrash() || kitFolder.deleteRecursively();
}

juce::File saveSounds (const juce::String& name, const std::array<juce::AudioBuffer<float>, numVoices>& sounds, double sampleRate)
{
    const auto kit = create (name);
    for (int v = 0; v < numVoices; ++v)
        if (sounds[(size_t) v].getNumSamples() > 0)
            writeWav (kit.getChildFile (voiceFolder (v)).getChildFile (voiceFolder (v) + ".wav"), sounds[(size_t) v], sampleRate, 0, 0);
    return kit;
}

} // namespace userkits
} // namespace bf

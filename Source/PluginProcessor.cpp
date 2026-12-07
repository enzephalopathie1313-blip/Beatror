#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Engine/Analysis.h"
#include "Engine/Generator.h"

BeatFlipProcessor::BeatFlipProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();
    minBpm = settings().getDoubleValue ("minBpm", 70.0);
    live = settings().getBoolValue ("live", true);
    gainSmoothed.reset (hostRate, 0.05);
    gainSmoothed.setCurrentAndTargetValue (1.0f);
    drumSmoothed.reset (hostRate, 0.05);
    drumSmoothed.setCurrentAndTargetValue (1.0f);
    params.seed = newSeed();
    params.drumSeed = newSeed();
}

BeatFlipProcessor::~BeatFlipProcessor()
{
    alive->store (false);
    ++jobCounter;
    pool.removeAllJobs (true, 10000);
}

juce::uint32 BeatFlipProcessor::newSeed()
{
    return (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;
}

juce::PropertiesFile& BeatFlipProcessor::settings()
{
    if (settingsFile == nullptr)
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "BeatFlip";
        o.filenameSuffix = ".settings";
        o.folderName = "BeatFlip";
        o.osxLibrarySubFolder = "Application Support";
        settingsFile = std::make_unique<juce::PropertiesFile> (o);
    }
    return *settingsFile;
}

//==============================================================================
bool BeatFlipProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void BeatFlipProcessor::prepareToPlay (double sampleRate, int)
{
    const bool rateChanged = std::abs (sampleRate - hostRate) > 1.0;
    hostRate = sampleRate;
    gainSmoothed.reset (sampleRate, 0.05);
    drumSmoothed.reset (sampleRate, 0.05);

    if (rateChanged)
    {
        auto aliveFlag = alive;
        juce::MessageManager::callAsync ([this, aliveFlag]
        {
            if (! aliveFlag->load() || analysis == nullptr || std::abs (analysis->sampleRate - hostRate) < 1.0)
                return;
            auto r = render;
            auto id = currentEntryId;
            loadSampleThen (analysis->file, [this, r, id]
            {
                if (r != nullptr) startGenerate (r->params, id, GenKind::recall, false);
                else sendChangeMessage();
            });
        });
    }
}

void BeatFlipProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    buffer.clear();

    gainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (outGainDb.load(), -60.0f));
    drumSmoothed.setTargetValue (juce::Decibels::decibelsToGain (drumLevelDb.load(), -60.0f));

    bool hostPlaying = false;
    double ppq = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) hostBpm = *b;
            hostPlaying = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) ppq = *q;
        }

    const bool sync = syncHost.load();
    if (sync)
        playing = hostPlaying;

    if (! playing.load())
        return;

    const juce::SpinLock::ScopedTryLockType lock (renderLock);
    if (! lock.isLocked() || audioRender == nullptr)
        return;

    const auto& r = *audioRender;
    const auto stem = (bf::Stem) previewStem.load();
    const bool mixBeat = stem == bf::Stem::beat;
    const auto& src = stem == bf::Stem::noDrums ? r.noDrums
                    : stem == bf::Stem::drums   ? r.drums
                    : stem == bf::Stem::chops   ? r.chops
                                                : r.noDrums;   // beat = noDrums + drums * level
    const int len = src.getNumSamples();
    if (len <= 0) return;

    double pos = playPos.load();
    if (sync && stem != bf::Stem::chops)
    {
        pos = std::fmod (ppq * r.samplesPerBeat, (double) len);
        if (pos < 0) pos += len;
    }

    const int numOut = buffer.getNumSamples();
    const int outCh = buffer.getNumChannels();
    const int srcCh = src.getNumChannels();

    for (int i = 0; i < numOut; ++i)
    {
        int p = (int) pos;
        if (p >= len)
        {
            if (! loop.load() && ! sync) { playing = false; pos = 0; break; }
            pos = 0; p = 0;
        }
        const float g = gainSmoothed.getNextValue();
        const float dg = drumSmoothed.getNextValue();
        for (int ch = 0; ch < outCh; ++ch)
        {
            const int c = std::min (ch, srcCh - 1);
            float v = src.getSample (c, p);
            if (mixBeat) v += r.drums.getSample (c, p) * dg;
            buffer.setSample (ch, i, v * g);
        }
        pos += 1.0;
    }
    playPos = pos;
}

//==============================================================================
void BeatFlipProcessor::setBusy (Busy b, const juce::String& text)
{
    busy = b;
    status = text;
    sendChangeMessage();
}

void BeatFlipProcessor::setLive (bool b)
{
    live = b;
    settings().setValue ("live", b);
    settings().saveIfNeeded();
}

void BeatFlipProcessor::setDrumLevelDb (float db)
{
    drumLevelDb = db;
}

void BeatFlipProcessor::loadSample (const juce::File& file)
{
    loadSampleThen (file, nullptr);
}

void BeatFlipProcessor::loadSampleThen (const juce::File& file, std::function<void()> then)
{
    const int job = ++jobCounter;
    error.clear();
    setBusy (Busy::loading, "ANALYSING " + file.getFileName().toUpperCase() + " ...");

    auto aliveFlag = alive;
    const double rate = hostRate, mb = minBpm;

    pool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, file, job, aliveFlag, rate, mb, then]
    {
        juce::String err;
        std::shared_ptr<const bf::Analysis> a = bf::loadAndAnalyse (file, formats, rate, mb,
            [this, job, aliveFlag] { return ! aliveFlag->load() || jobCounter.load() != job; }, err);

        juce::MessageManager::callAsync ([this, aliveFlag, a, err, job, then]
        {
            if (! aliveFlag->load() || job != jobCounter.load())
                return;
            if (a == nullptr)
            {
                error = err;
                setBusy (Busy::idle, {});
                return;
            }
            analysis = a;
            setBusy (Busy::idle, {});
            if (then) then();
        });
        return juce::ThreadPoolJob::jobHasFinished;
    }));
}

void BeatFlipProcessor::generateNew()
{
    params.seed = newSeed();
    params.drumSeed = newSeed();
    startGenerate (params, {}, GenKind::fresh, true);
}

void BeatFlipProcessor::rerollDrums()
{
    auto p = params;
    if (render != nullptr) { p.seed = render->params.seed; p.avoidBars = render->params.avoidBars; }
    p.drumSeed = newSeed();
    params.drumSeed = p.drumSeed;
    startGenerate (p, {}, GenKind::fresh, true);
}

void BeatFlipProcessor::rerollChops()
{
    auto p = params;
    if (render != nullptr) p.drumSeed = render->params.drumSeed;
    p.seed = newSeed();
    params.seed = p.seed;
    startGenerate (p, {}, GenKind::fresh, true);
}

void BeatFlipProcessor::mutate()
{
    auto p = render != nullptr ? render->params : params;
    auto& rng = juce::Random::getSystemRandom();

    // always change something about the material
    if (rng.nextFloat() < 0.55f) p.seed = newSeed();
    else p.drumSeed = newSeed();
    if (rng.nextFloat() < 0.3f) p.drumSeed = newSeed();

    // nudge the lab; sometimes wake up a sleeping effect
    for (int i = 0; i < bf::Lab::numParams; ++i)
        if (p.lab[i] > 0.0f)
            p.lab[i] = juce::jlimit (0.0f, 1.0f, p.lab[i] + (rng.nextFloat() - 0.5f) * 0.3f);
    if (rng.nextFloat() < 0.35f)
    {
        const int i = rng.nextInt (bf::Lab::numParams);
        p.lab[i] = juce::jlimit (0.0f, 1.0f, p.lab[i] + 0.15f + 0.25f * rng.nextFloat());
    }

    if (rng.nextFloat() < 0.25f) p.structure = rng.nextInt (bf::structureNames().size());
    if (rng.nextFloat() < 0.2f)  { const int l[] = { 0, 1, 2, 4 }; p.loopBars = l[rng.nextInt (4)]; }
    if (rng.nextFloat() < 0.2f)  p.groove = (bf::Groove) rng.nextInt ((int) bf::Groove::numGrooves);
    if (rng.nextFloat() < 0.15f) p.mode = p.mode == bf::Mode::beat ? bf::Mode::chops : bf::Mode::beat;
    if (rng.nextFloat() < 0.15f && p.drums != bf::DrumsMode::none) p.kit = 1 + rng.nextInt (8);

    // keep the user's global choices
    p.bpm = params.bpm;
    p.totalBars = params.totalBars;
    p.stereo = params.stereo;
    params = p;
    ++paramsVersion;
    startGenerate (p, {}, GenKind::fresh, true);
}

void BeatFlipProcessor::rerender()
{
    if (render == nullptr || analysis == nullptr || busy == Busy::loading)
        return;
    auto p = params;
    p.seed = render->params.seed;
    p.drumSeed = render->params.drumSeed;
    p.avoidBars = render->params.avoidBars;
    startGenerate (p, currentEntryId, GenKind::rerender, isPlaying());
}

void BeatFlipProcessor::recall (const HistoryEntry& entry)
{
    const juce::File f (entry.samplePath);
    const auto p = entry.params;
    const auto id = entry.id;

    if (analysis != nullptr && analysis->file == f)
        startGenerate (p, id, GenKind::recall, true);
    else if (f.existsAsFile())
        loadSampleThen (f, [this, p, id] { startGenerate (p, id, GenKind::recall, true); });
    else
    {
        error = "Sample not found: " + entry.samplePath;
        sendChangeMessage();
    }
}

void BeatFlipProcessor::startGenerate (bf::GenParams p, const juce::String& existingId, GenKind kind, bool autoplay)
{
    if (analysis == nullptr)
    {
        error = "Load a sample first.";
        sendChangeMessage();
        return;
    }

    const auto path = analysis->file.getFullPathName();
    if (kind == GenKind::fresh)
    {
        p.avoidBars.assign (recentSegments[path].begin(), recentSegments[path].end());
        if (p.bpm < 0)
            p.bpm = hostBpm.load() > 20 ? juce::roundToInt (hostBpm.load()) : 0;
    }
    else if (p.bpm < 0)
    {
        p.bpm = hostBpm.load() > 20 ? juce::roundToInt (hostBpm.load()) : 0;
    }

    const int job = ++jobCounter;
    error.clear();
    setBusy (Busy::generating, kind == GenKind::rerender ? "RENDERING ..." : "GENERATING ...");

    auto aliveFlag = alive;
    auto a = analysis;

    pool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, a, p, job, aliveFlag, existingId, kind, autoplay, path]
    {
        std::shared_ptr<const bf::Render> r = bf::generate (*a, p,
            [this, job, aliveFlag] { return ! aliveFlag->load() || jobCounter.load() != job; });

        juce::MessageManager::callAsync ([this, aliveFlag, a, r, job, existingId, kind, autoplay, path]
        {
            if (! aliveFlag->load() || job != jobCounter.load())
                return;
            if (r == nullptr)
            {
                error = "Could not generate a beat from this sample.";
                setBusy (Busy::idle, {});
                return;
            }

            HistoryEntry e;
            if (auto* existing = history.find (existingId)) e = *existing;
            e.bars = r->numBars;
            e.bpm = r->bpm;
            e.kit = r->kit;
            e.params = r->params;

            if (kind == GenKind::fresh || existingId.isEmpty() || history.find (existingId) == nullptr)
            {
                e.id = juce::Uuid().toString();
                e.samplePath = path;
                e.sampleName = a->name;
                e.time = juce::Time::currentTimeMillis();
                e.number = history.nextNumberFor (path);
                e.favourite = false;
                history.add (e);

                auto& recent = recentSegments[path];
                for (int b : r->usedSegmentBars) recent.push_back (b);
                while (recent.size() > 12) recent.pop_front();
            }
            else if (kind == GenKind::rerender)
            {
                history.update (e);
            }
            currentEntryId = e.id;

            const double oldPos = playPos.load();
            setRender (r);
            if (kind == GenKind::rerender)
                playPos = std::fmod (oldPos, std::max (1.0, getPreviewLength()));
            else
                playPos = 0.0;
            if (autoplay) playing = true;
            setBusy (Busy::idle, {});
        });
        return juce::ThreadPoolJob::jobHasFinished;
    }));
}

void BeatFlipProcessor::setRender (std::shared_ptr<const bf::Render> r)
{
    render = r;
    stemFiles.clear();
    auto toSwap = r;
    {
        const juce::SpinLock::ScopedLockType l (renderLock);
        std::swap (audioRender, toSwap);
    }
    // the previous render is released here, on the message thread
}

//==============================================================================
void BeatFlipProcessor::setPlaying (bool shouldPlay)
{
    if (shouldPlay && render == nullptr) return;
    playing = shouldPlay;
}

void BeatFlipProcessor::seekToSample (double pos)
{
    playPos = juce::jlimit (0.0, std::max (0.0, getPreviewLength() - 1), pos);
}

void BeatFlipProcessor::setPreviewStem (bf::Stem s)
{
    if (bf::isMidi (s)) return;
    previewStem = (int) s;
    if (playPos.load() >= getPreviewLength()) playPos = 0.0;
    sendChangeMessage();
}

double BeatFlipProcessor::getPreviewLength() const
{
    if (render == nullptr) return 0;
    return getPreviewStem() == bf::Stem::chops ? render->chops.getNumSamples() : render->beat.getNumSamples();
}

void BeatFlipProcessor::setMinBpm (double v)
{
    minBpm = v;
    settings().setValue ("minBpm", v);
    settings().saveIfNeeded();
    if (analysis != nullptr)
        loadSample (analysis->file);
}

//==============================================================================
juce::File BeatFlipProcessor::getRenderFolder() const
{
    auto* self = const_cast<BeatFlipProcessor*> (this);
    const auto path = self->settings().getValue ("renderFolder");
    if (path.isNotEmpty() && juce::File::isAbsolutePath (path))
        return juce::File (path);
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("BeatFlip");
}

void BeatFlipProcessor::setRenderFolder (const juce::File& f)
{
    settings().setValue ("renderFolder", f.getFullPathName());
    settings().saveIfNeeded();
    stemFiles.clear();
}

static juce::String baseNameFor (const bf::Render& r, const HistoryEntry* e)
{
    return r.sampleName + " #" + juce::String (e != nullptr ? e->number : 1) + " " + juce::String (juce::roundToInt (r.bpm)) + "bpm";
}

juce::File BeatFlipProcessor::getStemFile (bf::Stem stem)
{
    if (render == nullptr) return {};
    const float level = drumLevelDb.load();
    if (std::abs (level - stemFilesDrumLevel) > 0.01f)
    {
        stemFiles.erase ((int) bf::Stem::beat);
        stemFilesDrumLevel = level;
    }

    auto it = stemFiles.find ((int) stem);
    if (it != stemFiles.end() && it->second.existsAsFile())
        return it->second;

    const auto folder = getRenderFolder().getChildFile (juce::File::createLegalFileName (render->sampleName));
    auto f = bf::writeStem (*render, stem, folder, baseNameFor (*render, getCurrentEntry()),
                            juce::Decibels::decibelsToGain (level, -60.0f));
    if (f != juce::File())
        stemFiles[(int) stem] = f;
    else
    {
        error = "Could not write to " + folder.getFullPathName();
        sendChangeMessage();
    }
    return f;
}

bool BeatFlipProcessor::exportAll (const juce::File& folder)
{
    if (render == nullptr) return false;
    bool ok = true;
    const float g = juce::Decibels::decibelsToGain (drumLevelDb.load(), -60.0f);
    for (auto s : { bf::Stem::beat, bf::Stem::noDrums, bf::Stem::drums, bf::Stem::chops, bf::Stem::chopsMidi, bf::Stem::drumsMidi })
        ok = bf::writeStem (*render, s, folder, baseNameFor (*render, getCurrentEntry()), g) != juce::File() && ok;
    return ok;
}

//==============================================================================
void BeatFlipProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("BeatFlip");
    xml.setAttribute ("version", 2);
    xml.setAttribute ("params", juce::JSON::toString (params.toVar(), true));
    xml.setAttribute ("gain", (double) outGainDb.load());
    xml.setAttribute ("drumLevel", (double) drumLevelDb.load());
    xml.setAttribute ("loop", loop.load());
    xml.setAttribute ("sync", syncHost.load());
    xml.setAttribute ("stem", previewStem.load());

    if (analysis != nullptr)
        xml.setAttribute ("sample", analysis->file.getFullPathName());
    else if (pendingStateSample != juce::File())
        xml.setAttribute ("sample", pendingStateSample.getFullPathName());

    if (render != nullptr)
    {
        xml.setAttribute ("render", juce::JSON::toString (render->params.toVar(), true));
        xml.setAttribute ("entry", currentEntryId);
    }
    else if (! pendingStateParams.isVoid())
        xml.setAttribute ("render", juce::JSON::toString (pendingStateParams, true));

    copyXmlToBinary (xml, dest);
}

void BeatFlipProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("BeatFlip"))
        return;

    auto apply = [this, x = *xml]
    {
        params = bf::GenParams::fromVar (juce::JSON::parse (x.getStringAttribute ("params")));
        ++paramsVersion;
        outGainDb = (float) x.getDoubleAttribute ("gain", 0.0);
        drumLevelDb = (float) x.getDoubleAttribute ("drumLevel", 0.0);
        loop = x.getBoolAttribute ("loop", true);
        syncHost = x.getBoolAttribute ("sync", false);
        previewStem = juce::jlimit (0, 3, x.getIntAttribute ("stem", 0));

        const juce::File sample (x.getStringAttribute ("sample"));
        const auto renderVar = x.hasAttribute ("render") ? juce::JSON::parse (x.getStringAttribute ("render")) : juce::var();
        const auto entry = x.getStringAttribute ("entry");

        if (sample.existsAsFile())
        {
            pendingStateSample = sample;
            pendingStateParams = renderVar;
            loadSampleThen (sample, [this, renderVar, entry]
            {
                pendingStateSample = juce::File();
                pendingStateParams = juce::var();
                if (renderVar.isObject())
                    startGenerate (bf::GenParams::fromVar (renderVar), entry, GenKind::recall, false);
                else
                    sendChangeMessage();
            });
        }
        else if (sample != juce::File())
        {
            error = "Sample not found: " + sample.getFullPathName();
        }
        sendChangeMessage();
    };

    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        apply();
    else
    {
        auto aliveFlag = alive;
        juce::MessageManager::callAsync ([aliveFlag, apply] { if (aliveFlag->load()) apply(); });
    }
}

juce::AudioProcessorEditor* BeatFlipProcessor::createEditor()
{
    return new BeatFlipEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BeatFlipProcessor();
}

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Engine/Analysis.h"
#include "Engine/Generator.h"
#include "Engine/Separator.h"
#include "Engine/DrumSynth.h"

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
    autoSeparate = settings().getBoolValue ("autoSeparate2", false);   // heavy: only on request by default
    params.seed = newSeed();
    params.drumSeed = newSeed();
    taste.fromVar (juce::JSON::parse (tasteFile()));
    rescanKits();
}

BeatFlipProcessor::~BeatFlipProcessor()
{
    alive->store (false);
    ++jobCounter;
    ++sepJob;
    download.reset();
    pool.removeAllJobs (true, 10000);
    kitPool.removeAllJobs (true, 10000);
    sepPool.removeAllJobs (true, 30000);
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
    bus.prepare (sampleRate);
    busRender = nullptr;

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

    // kit editor audition (independent of the transport)
    {
        const juce::SpinLock::ScopedTryLockType al (auditionLock);
        if (al.isLocked() && audition != nullptr)
        {
            const auto& a = *audition;
            const double step = auditionRate / hostRate;
            const int n = a.getNumSamples();
            for (int i = 0; i < buffer.getNumSamples() && auditionPos < n - 1; ++i, auditionPos += step)
            {
                const int p0 = (int) auditionPos;
                const float f = (float) (auditionPos - p0);
                const float v = (a.getSample (0, p0) * (1 - f) + a.getSample (0, p0 + 1) * f) * 0.8f;
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch) buffer.addSample (ch, i, v);
            }
            if (auditionPos >= n - 1) audition.reset();
        }
    }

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
    if (busRender != &r || std::abs (busDrive - r.busDriveDb) > 1.0e-4f)
    {
        busDrive = r.busDriveDb;
        busRender = &r;
        bus.reset();
        bus.setDriveDb (r.busDriveDb);
    }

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
        if (mixBeat)
        {
            // beat = sample + drums at the live level, through the master bus
            const int c1 = std::min (1, srcCh - 1);
            float l = src.getSample (0, p) + r.drums.getSample (0, p) * dg;
            float rr = src.getSample (c1, p) + r.drums.getSample (std::min (1, r.drums.getNumChannels() - 1), p) * dg;
            bus.process (l, rr);
            buffer.addSample (0, i, l * g);
            if (outCh > 1) buffer.addSample (1, i, rr * g);
        }
        else
            for (int ch = 0; ch < outCh; ++ch)
                buffer.addSample (ch, i, src.getSample (std::min (ch, srcCh - 1), p) * g);
        pos += 1.0;
    }
    playPos = pos;
    samplesPlayedThisBeat += numOut;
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
            onAnalysisLoaded();
            if (then) then();
        });
        return juce::ThreadPoolJob::jobHasFinished;
    }));
}

void BeatFlipProcessor::generateNew()
{
    noteLeavingCurrentBeat();
    params.seed = newSeed();
    params.drumSeed = newSeed();
    params.decisions.clear();
    startGenerate (params, {}, GenKind::fresh, true);
}

/** Decisions of one half (drums or sample) of a beat. */
static std::map<juce::String, int> decisionsOf (const std::map<juce::String, int>& all, bool drums)
{
    std::map<juce::String, int> out;
    for (auto& [k, v] : all)
        if (k != "sampleKey" && bf::Taste::isDrumDecision (k) == drums)
            out[k] = v;
    return out;
}

void BeatFlipProcessor::rerollDrums()
{
    auto p = params;
    p.decisions.clear();
    if (render != nullptr)
    {
        // the user keeps the sample part and rejects the drums
        feedback (currentEntryId, "rerollDrums", -0.4f, bf::Taste::Part::drums);
        feedback (currentEntryId, "keptSample", 0.3f, bf::Taste::Part::sample);
        p.seed = render->params.seed;
        p.avoidBars = render->params.avoidBars;
        p.decisions = decisionsOf (render->params.decisions, false);
    }
    p.drumSeed = newSeed();
    params.drumSeed = p.drumSeed;
    startGenerate (p, {}, GenKind::fresh, true);
}

void BeatFlipProcessor::rerollChops()
{
    auto p = params;
    p.decisions.clear();
    if (render != nullptr)
    {
        feedback (currentEntryId, "rerollChops", -0.4f, bf::Taste::Part::sample);
        feedback (currentEntryId, "keptDrums", 0.3f, bf::Taste::Part::drums);
        p.drumSeed = render->params.drumSeed;
        p.decisions = decisionsOf (render->params.decisions, true);
    }
    p.seed = newSeed();
    params.seed = p.seed;
    startGenerate (p, {}, GenKind::fresh, true);
}

void BeatFlipProcessor::mutate()
{
    feedback (currentEntryId, "mutate", 0.15f);
    noteLeavingCurrentBeat();
    auto p = render != nullptr ? render->params : params;
    p.decisions.clear();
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
    p.decisions = render->params.decisions;   // tweaking settings must not re-roll the automatic choices
    startGenerate (p, currentEntryId, GenKind::rerender, isPlaying());
}

void BeatFlipProcessor::recall (const HistoryEntry& entry)
{
    if (entry.id != currentEntryId)
    {
        noteLeavingCurrentBeat();
        feedback (entry.id, "recall", 0.3f);
    }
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
    auto tasteSnapshot = std::make_shared<bf::Taste> (taste);
    auto kitsSnapshot = std::make_shared<bf::CustomKitList> (userKits);

    pool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, a, p, job, aliveFlag, existingId, kind, autoplay, path, tasteSnapshot, kitsSnapshot]
    {
        std::shared_ptr<const bf::Render> r = bf::generate (*a, p,
            [this, job, aliveFlag] { return ! aliveFlag->load() || jobCounter.load() != job; },
            tasteSnapshot.get(), kitsSnapshot.get());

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
            if (kind != GenKind::rerender) samplesPlayedThisBeat = 0;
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

    feedback (currentEntryId, "used", 0.8f);   // dragged into the DAW: the strongest implicit "like"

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
    feedback (currentEntryId, "used", 0.8f);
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
        params.decisions.clear();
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

//==============================================================================
// AI stems
void BeatFlipProcessor::setStemState (StemState st, const juce::String& message)
{
    stemState = st;
    stemMessage = message;
    sendChangeMessage();
}

void BeatFlipProcessor::setAutoSeparate (bool b)
{
    autoSeparate = b;
    settings().setValue ("autoSeparate2", b);
    settings().saveIfNeeded();
    if (b && analysis != nullptr && analysis->stems == nullptr && stemState != StemState::separating)
        startSeparation();
}

void BeatFlipProcessor::onAnalysisLoaded()
{
    const int job = ++sepJob;
    auto a = analysis;
    if (a == nullptr) return;
    if (a->stems != nullptr) { setStemState (StemState::ready); return; }

    setStemState (StemState::loadingCache, "LOADING STEMS");
    auto aliveFlag = alive;
    sepPool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, a, job, aliveFlag]
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        auto cached = bf::separator::loadCached (a->file, fm);
        std::shared_ptr<const bf::Analysis> withStems;
        if (cached != nullptr && aliveFlag->load() && sepJob.load() == job)
            withStems = bf::separator::attachStems (*a, cached);

        juce::MessageManager::callAsync ([this, aliveFlag, a, job, withStems]
        {
            if (! aliveFlag->load() || job != sepJob.load()) return;
            if (withStems != nullptr) { finishStems (withStems, a); return; }
            if (autoSeparate) startSeparation();
            else setStemState (StemState::off);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    }));
}

void BeatFlipProcessor::startSeparation()
{
    auto a = analysis;
    if (a == nullptr) return;
    if (a->stems != nullptr) { setStemState (StemState::ready); return; }
    if (download != nullptr) return;

    const auto model = bf::separator::findModel();
    if (! model.existsAsFile())
    {
        setStemState (StemState::noModel, "AI MODEL NOT INSTALLED");
        return;
    }

    const int job = ++sepJob;
    stemProgress = 0.0f;
    setStemState (StemState::separating, "SEPARATING STEMS");
    auto aliveFlag = alive;
    sepPool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, a, job, aliveFlag, model]
    {
        juce::String err;
        auto stems = bf::separator::separate (model, a->audio, a->sampleRate, [this, job, aliveFlag] (float p)
        {
            stemProgress = p;
            return aliveFlag->load() && sepJob.load() == job;
        }, err);

        std::shared_ptr<const bf::Analysis> withStems;
        if (stems != nullptr && aliveFlag->load() && sepJob.load() == job)
        {
            bf::separator::saveCache (a->file, *stems);
            withStems = bf::separator::attachStems (*a, stems);
        }

        juce::MessageManager::callAsync ([this, aliveFlag, a, job, withStems, err]
        {
            if (! aliveFlag->load() || job != sepJob.load()) return;
            if (withStems != nullptr) finishStems (withStems, a);
            else setStemState (StemState::failed, err.toUpperCase());
        });
        return juce::ThreadPoolJob::jobHasFinished;
    }));
}

void BeatFlipProcessor::cancelSeparation()
{
    ++sepJob;
    if (download != nullptr)
    {
        download.reset();
        downloadTemp.deleteFile();
    }
    setStemState (StemState::off, "CANCELLED");
}

void BeatFlipProcessor::finishStems (std::shared_ptr<const bf::Analysis> withStems, std::shared_ptr<const bf::Analysis> basedOn)
{
    if (analysis != basedOn)   // the sample was reloaded meanwhile
        return;
    analysis = withStems;
    const int found = withStems->sampleKit != nullptr ? withStems->sampleKit->numFound() : 0;
    setStemState (StemState::ready, "STEMS READY, " + juce::String (found) + " ONE-SHOTS FOUND");

    // re-render the current beat with the stems (same seeds, let it pick the source and kit again)
    if (render != nullptr && busy == Busy::idle
        && params.source != bf::Source::full)
    {
        auto p = params;
        p.seed = render->params.seed;
        p.drumSeed = render->params.drumSeed;
        p.avoidBars = render->params.avoidBars;
        p.decisions = render->params.decisions;
        for (auto it = p.decisions.begin(); it != p.decisions.end();)
            it = (it->first == "source" || it->first == "kit" || it->first.startsWith ("bar.")) ? p.decisions.erase (it) : std::next (it);
        startGenerate (p, currentEntryId, GenKind::rerender, isPlaying());
    }
}

void BeatFlipProcessor::downloadModel()
{
    if (download != nullptr) return;
    const auto target = bf::separator::userModelFile();
    target.getParentDirectory().createDirectory();
    downloadTemp = target.getSiblingFile (target.getFileName() + ".part");
    downloadTemp.deleteFile();
    stemProgress = 0.0f;
    setStemState (StemState::downloading, "DOWNLOADING AI MODEL (84 MB)");
    download = bf::separator::modelUrl().downloadToFile (downloadTemp, juce::URL::DownloadTaskOptions().withListener (&downloadListener));
    if (download == nullptr)
        setStemState (StemState::failed, "DOWNLOAD FAILED. PUT " + bf::separator::modelFileName().toUpperCase() + " INTO " + target.getParentDirectory().getFullPathName());
}

void BeatFlipProcessor::DownloadListener::progress (juce::URL::DownloadTask*, juce::int64 done, juce::int64 total)
{
    owner.stemProgress = (float) done / (float) std::max<juce::int64> (1, total > 0 ? total : bf::separator::modelSizeBytes());
}

void BeatFlipProcessor::DownloadListener::finished (juce::URL::DownloadTask* task, bool success)
{
    const bool ok = success && ! task->hadError() && task->statusCode() < 400;
    auto aliveFlag = owner.alive;
    auto* self = &owner;
    juce::MessageManager::callAsync ([self, aliveFlag, ok]
    {
        if (! aliveFlag->load()) return;
        self->download.reset();
        const auto target = bf::separator::userModelFile();
        if (ok && self->downloadTemp.getSize() > bf::separator::modelSizeBytes() / 2 && self->downloadTemp.moveFileTo (target))
        {
            self->setStemState (StemState::off, "MODEL INSTALLED");
            self->startSeparation();
        }
        else
        {
            self->downloadTemp.deleteFile();
            self->setStemState (StemState::failed, "DOWNLOAD FAILED. PUT " + bf::separator::modelFileName().toUpperCase()
                                                   + " INTO " + target.getParentDirectory().getFullPathName());
        }
    });
}

//==============================================================================
// taste
juce::File BeatFlipProcessor::tasteFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("BeatFlip").getChildFile ("taste.json");
}

void BeatFlipProcessor::saveTaste()
{
    tasteFile().getParentDirectory().createDirectory();
    tasteFile().replaceWithText (juce::JSON::toString (taste.toVar()));
}

void BeatFlipProcessor::resetTaste()
{
    taste.reset();
    feedbackGiven.clear();
    saveTaste();
    sendChangeMessage();
}

void BeatFlipProcessor::feedback (const juce::String& entryId, const juce::String& kind, float amount, bf::Taste::Part part)
{
    if (entryId.isEmpty()) return;
    const auto* e = history.find (entryId);
    if (e == nullptr || e->params.decisions.empty()) return;
    auto& given = feedbackGiven[entryId];
    if (given.count (kind)) return;
    given.insert (kind);
    taste.reward (e->params.decisions, amount, part);
    saveTaste();
    sendChangeMessage();
}

void BeatFlipProcessor::noteLeavingCurrentBeat()
{
    if (render == nullptr || currentEntryId.isEmpty()) return;
    const double secs = (double) samplesPlayedThisBeat.load() / std::max (1.0, hostRate);
    const auto& given = feedbackGiven[currentEntryId];
    if (secs < 4.0 && given.empty())
        feedback (currentEntryId, "skip", -0.25f);      // skipped almost immediately
    else if (secs >= 30.0)
        feedback (currentEntryId, "listened", 0.2f);    // listened for a while
}

void BeatFlipProcessor::toggleFavourite (const juce::String& id)
{
    const auto* e = history.find (id);
    if (e == nullptr) return;
    const bool nowFavourite = ! e->favourite;
    // a star is +1; removing it takes the like back
    feedbackGiven[id].erase (nowFavourite ? "unstar" : "star");
    feedback (id, nowFavourite ? "star" : "unstar", nowFavourite ? 1.0f : -1.0f);
    history.toggleFavourite (id);
}

void BeatFlipProcessor::deleteEntry (const juce::String& id)
{
    feedback (id, "delete", -0.6f);
    history.remove (id);
}

void BeatFlipProcessor::nope()
{
    if (render == nullptr) return;
    feedback (currentEntryId, "nope", -1.0f);
    feedbackGiven[currentEntryId].insert ("skip");
    generateNew();
}

juce::AudioProcessorEditor* BeatFlipProcessor::createEditor()
{
    return new BeatFlipEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BeatFlipProcessor();
}

//==============================================================================
// user kits
const bf::userkits::Info* BeatFlipProcessor::getUserKitInfo (int id) const
{
    for (auto& k : kitInfos) if (k.id == id) return &k;
    return nullptr;
}

std::shared_ptr<const bf::CustomKit> BeatFlipProcessor::getUserKit (int id) const
{
    for (auto& k : userKits) if (k != nullptr && k->id == id) return k;
    return {};
}

void BeatFlipProcessor::runKitTask (const juce::String& busyText, std::function<juce::String (juce::String&)> task)
{
    ++kitTasks;
    kitMessage = busyText;
    sendChangeMessage();
    auto aliveFlag = alive;
    kitPool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, aliveFlag, task]
    {
        juce::String select;
        const auto message = task != nullptr ? task (select) : juce::String();

        // reload: kits whose files did not change come from the cache
        auto infos = bf::userkits::scan();
        bf::CustomKitList kits;
        std::map<juce::String, std::pair<juce::String, std::shared_ptr<const bf::CustomKit>>> cache;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        for (auto& info : infos)
        {
            juce::String sig;
            for (int v = 0; v < bf::userkits::numVoices; ++v)
                for (auto& f : info.folder.getChildFile (bf::userkits::voiceFolder (v)).findChildFiles (juce::File::findFiles, false))
                    sig << f.getFileName() << f.getSize() << f.getLastModificationTime().toMilliseconds() << ";";
            const auto key = info.folder.getFullPathName();
            std::shared_ptr<const bf::CustomKit> k;
            if (auto it = kitCache.find (key); it != kitCache.end() && it->second.first == sig)
                k = it->second.second;
            else
                k = bf::userkits::load (info, fm);
            cache[key] = { sig, k };
            kits.push_back (k);
        }
        kitCache = std::move (cache);

        juce::MessageManager::callAsync ([this, aliveFlag, infos, kits, select, message]
        {
            if (aliveFlag->load()) setUserKits (infos, kits, select, message);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    }));
}

void BeatFlipProcessor::setUserKits (std::vector<bf::userkits::Info> infos, bf::CustomKitList kits,
                                     const juce::String& selectKit, const juce::String& message)
{
    // the kit of the current beat changed on disk: hear the change at once
    int playingKit = render != nullptr ? render->kit : 0;
    std::shared_ptr<const bf::CustomKit> before = playingKit >= bf::userkits::firstUserKitId ? getUserKit (playingKit) : nullptr;

    kitInfos = std::move (infos);
    userKits = std::move (kits);
    if (selectKit.isNotEmpty())
        for (auto& k : kitInfos) if (k.name == selectKit) editedKit = k.id;
    if (getUserKitInfo (editedKit) == nullptr)
        editedKit = kitInfos.empty() ? 0 : kitInfos.front().id;
    if (params.kit >= bf::userkits::firstUserKitId && getUserKitInfo (params.kit) == nullptr)
        params.kit = 0, ++paramsVersion;

    --kitTasks;
    kitMessage = message;
    ++kitsVersion;
    sendChangeMessage();

    if (before != nullptr && getUserKit (playingKit) != before && busy == Busy::idle && render != nullptr)
        startGenerate (render->params, currentEntryId, GenKind::rerender, false);
}

void BeatFlipProcessor::rescanKits()
{
    runKitTask ({}, nullptr);
}

void BeatFlipProcessor::createKit (const juce::String& name)
{
    runKitTask ("CREATING KIT ...", [name] (juce::String& select)
    {
        const auto dir = bf::userkits::create (name);
        select = dir.getFileName();
        return "Kit '" + select + "' created: drop one-shots on its rows.";
    });
}

void BeatFlipProcessor::importKitFolder (const juce::File& folder)
{
    runKitTask ("IMPORTING " + folder.getFileName().toUpperCase() + " ...", [this, folder] (juce::String& select)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        int n = 0;
        const auto dir = bf::userkits::importFolder (folder, fm, n);
        if (! dir.isDirectory()) return juce::String ("No usable one-shots in " + folder.getFileName() + ".");
        select = dir.getFileName();
        return "Imported " + juce::String (n) + " sounds as kit '" + select + "'.";
    });
}

void BeatFlipProcessor::addKitSounds (int kitId, int voice, const juce::Array<juce::File>& files)
{
    auto* info = getUserKitInfo (kitId);
    if (info == nullptr) return;
    const auto folder = info->folder;
    runKitTask ("ADDING SOUNDS ...", [folder, voice, files] (juce::String&)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        juce::Array<juce::File> all;
        for (auto& f : files)
        {
            if (f.isDirectory())
            {
                for (auto& c : f.findChildFiles (juce::File::findFiles, true))
                    if (bf::userkits::isAudioFile (c) && all.size() < 200) all.add (c);
            }
            else all.add (f);
        }
        const int n = bf::userkits::addFiles (folder, voice, all, fm);
        return n > 0 ? "Added " + juce::String (n) + (n == 1 ? " sound." : " sounds.") : juce::String ("No audio files added.");
    });
}

void BeatFlipProcessor::clearKitVoice (int kitId, int voice)
{
    auto* info = getUserKitInfo (kitId);
    if (info == nullptr) return;
    const auto folder = info->folder;
    runKitTask ({}, [folder, voice] (juce::String&)
    {
        bf::userkits::clearVoice (folder, voice);
        return juce::String();
    });
}

void BeatFlipProcessor::deleteKit (int kitId)
{
    auto* info = getUserKitInfo (kitId);
    if (info == nullptr) return;
    const auto folder = info->folder;
    const auto name = info->name;
    runKitTask ({}, [folder, name] (juce::String&)
    {
        return bf::userkits::remove (folder) ? "Kit '" + name + "' moved to the trash." : juce::String ("Could not delete the kit.");
    });
}

bool BeatFlipProcessor::canSaveSampleKit() const
{
    return analysis != nullptr && analysis->sampleKit != nullptr && analysis->sampleKit->numFound() > 0;
}

void BeatFlipProcessor::saveSampleKitAsKit()
{
    if (! canSaveSampleKit()) return;
    auto sk = analysis->sampleKit;
    const auto name = analysis->name;
    runKitTask ("SAVING KIT ...", [sk, name] (juce::String& select)
    {
        const auto dir = bf::userkits::saveSounds (name, sk->sounds, sk->sampleRate);
        select = dir.getFileName();
        return "Saved the one-shots of the sample as kit '" + select + "'.";
    });
}

void BeatFlipProcessor::auditionKitVoice (int kitId, int voice)
{
    auto kit = getUserKit (kitId);
    if (kit == nullptr || ! juce::isPositiveAndBelow (voice, bf::userkits::numVoices) || kit->sounds[(size_t) voice].empty())
        return;
    const auto& vars = kit->sounds[(size_t) voice];
    int& next = auditionNext[{ kitId, voice }];
    auto sound = std::make_shared<const juce::AudioBuffer<float>> (vars[(size_t) (next++ % (int) vars.size())]);
    const juce::SpinLock::ScopedLockType l (auditionLock);
    audition = sound;
    auditionRate = kit->sampleRate;
    auditionPos = 0;
}

void BeatFlipProcessor::stopAudition()
{
    const juce::SpinLock::ScopedLockType l (auditionLock);
    audition.reset();
}

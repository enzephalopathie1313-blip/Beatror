#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Engine/Analysis.h"
#include "Engine/Generator.h"

BeatFlipProcessor::BeatFlipProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();
    minBpm = settings().getDoubleValue ("minBpm", 70.0);
    gainSmoothed.reset (hostRate, 0.05);
    gainSmoothed.setCurrentAndTargetValue (1.0f);
}

BeatFlipProcessor::~BeatFlipProcessor()
{
    alive->store (false);
    ++jobCounter;
    pool.removeAllJobs (true, 10000);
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
                if (r != nullptr) startGenerate (r->params, id, false);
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

    if (! playing.load())
        return;

    const juce::SpinLock::ScopedTryLockType lock (renderLock);
    if (! lock.isLocked() || audioRender == nullptr)
        return;

    const auto& r = *audioRender;
    const auto stem = previewStem.load();
    const auto& src = stem == 1 ? r.noDrums : (stem == 2 ? r.chops : r.beat);
    const int len = src.getNumSamples();
    if (len <= 0) return;

    double pos = playPos.load();
    const int numOut = buffer.getNumSamples();
    const int outCh = buffer.getNumChannels();
    int written = 0;

    while (written < numOut)
    {
        int p = (int) pos;
        if (p >= len)
        {
            if (! loop.load()) { playing = false; pos = 0; break; }
            p = 0; pos = 0;
        }
        const int n = std::min (numOut - written, len - p);
        for (int ch = 0; ch < outCh; ++ch)
            buffer.copyFrom (ch, written, src, std::min (ch, src.getNumChannels() - 1), p, n);
        written += n;
        pos += n;
    }

    for (int i = 0; i < numOut; ++i)
    {
        const float g = gainSmoothed.getNextValue();
        for (int ch = 0; ch < outCh; ++ch)
            buffer.getWritePointer (ch)[i] *= g;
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

void BeatFlipProcessor::loadSample (const juce::File& file)
{
    loadSampleThen (file, nullptr);
}

void BeatFlipProcessor::loadSampleThen (const juce::File& file, std::function<void()> then)
{
    const int job = ++jobCounter;
    error.clear();
    setBusy (Busy::loading, "Analysing " + file.getFileName() + " ...");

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
    params.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;
    startGenerate (params, {}, true);
}

void BeatFlipProcessor::recall (const HistoryEntry& entry)
{
    const juce::File f (entry.samplePath);
    const auto p = entry.params;
    const auto id = entry.id;

    if (analysis != nullptr && analysis->file == f)
        startGenerate (p, id, true);
    else if (f.existsAsFile())
        loadSampleThen (f, [this, p, id] { startGenerate (p, id, true); });
    else
    {
        error = "Sample not found: " + entry.samplePath;
        sendChangeMessage();
    }
}

void BeatFlipProcessor::startGenerate (const bf::GenParams& p, const juce::String& existingId, bool autoplay)
{
    if (analysis == nullptr)
    {
        error = "Load a sample first.";
        sendChangeMessage();
        return;
    }

    const int job = ++jobCounter;
    error.clear();
    setBusy (Busy::generating, "Generating ...");

    auto aliveFlag = alive;
    auto a = analysis;

    pool.addJob (std::function<juce::ThreadPoolJob::JobStatus()> ([this, a, p, job, aliveFlag, existingId, autoplay]
    {
        std::shared_ptr<const bf::Render> r = bf::generate (*a, p,
            [this, job, aliveFlag] { return ! aliveFlag->load() || jobCounter.load() != job; });

        juce::MessageManager::callAsync ([this, aliveFlag, a, r, job, existingId, autoplay]
        {
            if (! aliveFlag->load() || job != jobCounter.load())
                return;
            if (r == nullptr)
            {
                error = "Could not generate a beat from this sample.";
                setBusy (Busy::idle, {});
                return;
            }

            auto id = existingId;
            if (id.isEmpty() || history.find (id) == nullptr)
            {
                HistoryEntry e;
                e.id = juce::Uuid().toString();
                e.samplePath = a->file.getFullPathName();
                e.sampleName = a->name;
                e.time = juce::Time::currentTimeMillis();
                e.number = history.nextNumberFor (e.samplePath);
                e.bars = r->numBars;
                e.bpm = r->bpm;
                e.kit = r->kit;
                e.params = r->params;
                history.add (e);
                id = e.id;
            }
            currentEntryId = id;
            setRender (r);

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
    if (s == bf::Stem::chopsMidi) return;
    previewStem = (int) s;
    if (playPos.load() >= getPreviewLength()) playPos = 0.0;
    sendChangeMessage();
}

double BeatFlipProcessor::getPreviewLength() const
{
    if (render == nullptr) return 0;
    const auto s = getPreviewStem();
    if (s == bf::Stem::noDrums) return render->noDrums.getNumSamples();
    if (s == bf::Stem::chops)   return render->chops.getNumSamples();
    return render->beat.getNumSamples();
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
    auto it = stemFiles.find ((int) stem);
    if (it != stemFiles.end() && it->second.existsAsFile())
        return it->second;

    const auto folder = getRenderFolder().getChildFile (juce::File::createLegalFileName (render->sampleName));
    auto f = bf::writeStem (*render, stem, folder, baseNameFor (*render, getCurrentEntry()));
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
    for (auto s : { bf::Stem::beat, bf::Stem::noDrums, bf::Stem::chops, bf::Stem::chopsMidi })
        ok = bf::writeStem (*render, s, folder, baseNameFor (*render, getCurrentEntry())) != juce::File() && ok;
    return ok;
}

//==============================================================================
void BeatFlipProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("BeatFlip");
    xml.setAttribute ("version", 1);
    xml.setAttribute ("params", juce::JSON::toString (params.toVar(), true));
    xml.setAttribute ("gain", (double) outGainDb.load());
    xml.setAttribute ("loop", loop.load());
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
        outGainDb = (float) x.getDoubleAttribute ("gain", 0.0);
        loop = x.getBoolAttribute ("loop", true);
        previewStem = juce::jlimit (0, 2, x.getIntAttribute ("stem", 0));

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
                    startGenerate (bf::GenParams::fromVar (renderVar), entry, false);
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

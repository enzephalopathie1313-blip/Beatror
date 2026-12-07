#pragma once

#include "Engine/MasterBus.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine/Types.h"
#include "Engine/Export.h"
#include "Engine/Taste.h"
#include "Engine/UserKits.h"
#include "History.h"
#include <deque>
#include <set>

class BeatFlipProcessor : public juce::AudioProcessor,
                          public juce::ChangeBroadcaster
{
public:
    BeatFlipProcessor();
    ~BeatFlipProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "BeatFlip"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    // Message-thread API used by the editor
    enum class Busy { idle, loading, generating };

    bf::GenParams params;                       // what the next generation uses
    int getParamsVersion() const noexcept { return paramsVersion; }   // bumped when the processor changes params

    void loadSample (const juce::File&);
    void generateNew();       // new arrangement + new drums
    void rerollDrums();       // keep the arrangement, new drums
    void rerollChops();       // keep the drums, new arrangement
    void mutate();            // small random step away from the current beat
    void rerender();          // same seeds, current settings (live editing)
    void recall (const HistoryEntry&);

    bool getLive() const noexcept { return live; }
    void setLive (bool);

    std::shared_ptr<const bf::Analysis> getAnalysis() const { return analysis; }
    std::shared_ptr<const bf::Render> getRender() const { return render; }
    juce::String getCurrentEntryId() const { return currentEntryId; }
    const HistoryEntry* getCurrentEntry() const { return history.find (currentEntryId); }

    Busy getBusy() const noexcept { return busy; }
    juce::String getStatus() const { return status; }
    juce::String getError() const { return error; }

    /** Writes the stem (once per render) and returns its file, or {} if nothing is rendered. */
    juce::File getStemFile (bf::Stem);
    bool exportAll (const juce::File& folder);
    juce::File getRenderFolder() const;
    void setRenderFolder (const juce::File&);

    // transport
    void setPlaying (bool);
    bool isPlaying() const noexcept { return playing.load(); }
    void togglePlay() { setPlaying (! isPlaying()); }
    void seekToSample (double pos);
    double getPlayPosition() const noexcept { return playPos.load(); }
    void setLoop (bool b) { loop = b; }
    bool getLoop() const noexcept { return loop.load(); }
    void setOutputGainDb (float db) { outGainDb = db; }
    float getOutputGainDb() const noexcept { return outGainDb.load(); }
    void setDrumLevelDb (float db);
    float getDrumLevelDb() const noexcept { return drumLevelDb.load(); }
    void setSyncToHost (bool b) { syncHost = b; }
    bool getSyncToHost() const noexcept { return syncHost.load(); }
    double getHostBpm() const noexcept { return hostBpm.load(); }
    void setPreviewStem (bf::Stem);
    bf::Stem getPreviewStem() const noexcept { return (bf::Stem) previewStem.load(); }
    double getPreviewLength() const;

    // global settings
    bool getProMode() { return settings().getBoolValue ("proMode", false); }
    void setProMode (bool b) { settings().setValue ("proMode", b); }
    double getUiScale() { return settings().getDoubleValue ("uiScale", 1.0); }
    void setUiScale (double s) { if (std::abs (s - getUiScale()) > 0.001) settings().setValue ("uiScale", s); }
    double getMinBpm() const noexcept { return minBpm; }
    void setMinBpm (double);

    //==============================================================================
    // AI stems (Demucs)
    enum class StemState { off, noModel, downloading, loadingCache, separating, ready, failed };
    StemState getStemState() const noexcept { return stemState; }
    float getStemProgress() const noexcept { return stemProgress.load(); }
    juce::String getStemMessage() const { return stemMessage; }
    bool getAutoSeparate() const noexcept { return autoSeparate; }
    void setAutoSeparate (bool);
    void startSeparation();      // separates the current sample (asks for the model if it is missing)
    void cancelSeparation();
    void downloadModel();

    //==============================================================================
    // taste learning
    const bf::Taste& getTaste() const noexcept { return taste; }
    void resetTaste();
    void toggleFavourite (const juce::String& entryId);   // star = strong like
    void deleteEntry (const juce::String& entryId);       // delete = dislike
    void nope();                                          // dislike the current beat and make the next one

    //==============================================================================
    // the user's own drum kits (folders of one-shots, see Engine/UserKits.h)
    const std::vector<bf::userkits::Info>& getUserKitInfos() const noexcept { return kitInfos; }
    const bf::userkits::Info* getUserKitInfo (int id) const;
    std::shared_ptr<const bf::CustomKit> getUserKit (int id) const;
    int getKitsVersion() const noexcept { return kitsVersion; }      // bumped whenever the kit list changes
    bool isKitTaskRunning() const noexcept { return kitTasks.load() > 0; }
    juce::String getKitMessage() const { return kitMessage; }
    int getEditedKit() const noexcept { return editedKit; }
    void setEditedKit (int id) { editedKit = id; sendChangeMessage(); }

    void rescanKits();
    void createKit (const juce::String& name);
    void importKitFolder (const juce::File& folder);
    void addKitSounds (int kitId, int voice, const juce::Array<juce::File>& files);   // voice -1: sort each file
    void clearKitVoice (int kitId, int voice);
    void deleteKit (int kitId);
    bool canSaveSampleKit() const;
    void saveSampleKitAsKit();
    /** Plays one sound of a kit voice (the next variation on every call) without touching the transport. */
    void auditionKitVoice (int kitId, int voice);
    void stopAudition();

    History history;

private:
    enum class GenKind { fresh, recall, rerender };

    void startGenerate (bf::GenParams, const juce::String& existingEntryId, GenKind, bool autoplay);
    void onAnalysisLoaded();
    void finishStems (std::shared_ptr<const bf::Analysis> withStems, std::shared_ptr<const bf::Analysis> basedOn);
    void setStemState (StemState, const juce::String& message = {});
    /** kind: one feedback of each kind per beat counts. */
    void feedback (const juce::String& entryId, const juce::String& kind, float amount, bf::Taste::Part = bf::Taste::Part::all);
    void noteLeavingCurrentBeat();
    void saveTaste();
    /** Runs a kit change on the kit thread, then reloads the kits; selectKit: name of a kit to edit afterwards. */
    void runKitTask (const juce::String& busyText, std::function<juce::String (juce::String& selectKit)> task);
    void setUserKits (std::vector<bf::userkits::Info>, bf::CustomKitList, const juce::String& selectKit, const juce::String& message);
    static juce::File tasteFile();

    struct DownloadListener : juce::URL::DownloadTaskListener
    {
        BeatFlipProcessor& owner;
        explicit DownloadListener (BeatFlipProcessor& o) : owner (o) {}
        void finished (juce::URL::DownloadTask*, bool success) override;
        void progress (juce::URL::DownloadTask*, juce::int64 done, juce::int64 total) override;
    };
    void setRender (std::shared_ptr<const bf::Render>);
    void loadSampleThen (const juce::File&, std::function<void()> then);
    void setBusy (Busy, const juce::String& statusText);
    juce::PropertiesFile& settings();
    static juce::uint32 newSeed();

    juce::AudioFormatManager formats;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("BeatFlip worker")
                                                  .withDesiredThreadPriority (juce::Thread::Priority::low) };
    juce::ThreadPool sepPool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("BeatFlip separation")
                                                     .withDesiredThreadPriority (juce::Thread::Priority::background) };
    std::atomic<int> sepJob { 0 };
    StemState stemState = StemState::off;
    std::atomic<float> stemProgress { 0.0f };
    juce::String stemMessage;
    bool autoSeparate = false;
    DownloadListener downloadListener { *this };
    std::unique_ptr<juce::URL::DownloadTask> download;
    juce::File downloadTemp;

    juce::ThreadPool kitPool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("BeatFlip kits") };
    std::vector<bf::userkits::Info> kitInfos;
    bf::CustomKitList userKits;
    std::map<juce::String, std::pair<juce::String, std::shared_ptr<const bf::CustomKit>>> kitCache;   // kit thread only
    std::atomic<int> kitTasks { 0 };
    int kitsVersion = 0, editedKit = 0;
    juce::String kitMessage;

    std::shared_ptr<const juce::AudioBuffer<float>> audition;   // guarded by auditionLock
    double auditionPos = 0, auditionRate = 44100.0;
    juce::SpinLock auditionLock;
    std::map<std::pair<int, int>, int> auditionNext;

    bf::Taste taste;
    std::map<juce::String, std::set<juce::String>> feedbackGiven;   // entry id -> kinds already counted
    std::atomic<juce::int64> samplesPlayedThisBeat { 0 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<int> jobCounter { 0 };

    std::shared_ptr<const bf::Analysis> analysis;
    std::shared_ptr<const bf::Render> render;          // message thread copy
    std::shared_ptr<const bf::Render> audioRender;     // guarded by renderLock
    juce::SpinLock renderLock;

    juce::String currentEntryId;
    std::map<int, juce::File> stemFiles;               // written stems for the current render
    float stemFilesDrumLevel = 0.0f;
    std::map<juce::String, std::deque<int>> recentSegments;   // per sample path: source bars used lately

    Busy busy = Busy::idle;
    juce::String status, error;
    int paramsVersion = 0;
    bool live = true;

    std::atomic<bool> playing { false }, loop { true }, syncHost { false };
    std::atomic<double> playPos { 0.0 }, hostBpm { 0.0 };
    std::atomic<float> outGainDb { 0.0f }, drumLevelDb { 0.0f };
    std::atomic<int> previewStem { 0 };
    juce::SmoothedValue<float> gainSmoothed, drumSmoothed;
    bf::MasterBus bus;                        // live master bus of the Beat preview (audio thread)
    const bf::Render* busRender = nullptr;    // the render the bus was last set up for
    float busDrive = 0.0f;

    double hostRate = 44100.0;
    double minBpm = 70.0;
    std::unique_ptr<juce::PropertiesFile> settingsFile;

    juce::File pendingStateSample;
    juce::var pendingStateParams;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatFlipProcessor)
};

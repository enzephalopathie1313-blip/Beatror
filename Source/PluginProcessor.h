#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine/Types.h"
#include "Engine/Export.h"
#include "Engine/Taste.h"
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
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("BeatFlip worker") };
    juce::ThreadPool sepPool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("BeatFlip separation") };
    std::atomic<int> sepJob { 0 };
    StemState stemState = StemState::off;
    std::atomic<float> stemProgress { 0.0f };
    juce::String stemMessage;
    bool autoSeparate = true;
    DownloadListener downloadListener { *this };
    std::unique_ptr<juce::URL::DownloadTask> download;
    juce::File downloadTemp;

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

    double hostRate = 44100.0;
    double minBpm = 70.0;
    std::unique_ptr<juce::PropertiesFile> settingsFile;

    juce::File pendingStateSample;
    juce::var pendingStateParams;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatFlipProcessor)
};

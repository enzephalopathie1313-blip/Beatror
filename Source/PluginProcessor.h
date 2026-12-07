#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine/Types.h"
#include "Engine/Export.h"
#include "History.h"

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

    bf::GenParams params;                       // what the next "Generate" uses

    void loadSample (const juce::File&);
    void generateNew();
    void recall (const HistoryEntry&);

    std::shared_ptr<const bf::Analysis> getAnalysis() const { return analysis; }
    std::shared_ptr<const bf::Render> getRender() const { return render; }
    juce::String getCurrentEntryId() const { return currentEntryId; }
    const HistoryEntry* getCurrentEntry() const { return history.find (currentEntryId); }

    Busy getBusy() const noexcept { return busy; }
    juce::String getStatus() const { return status; }
    juce::String getError() const { return error; }

    /** Writes the stem (once per render) and returns its file, or {} if nothing is rendered. */
    juce::File getStemFile (bf::Stem);
    /** Writes all stems into a folder. */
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
    void setPreviewStem (bf::Stem);
    bf::Stem getPreviewStem() const noexcept { return (bf::Stem) previewStem.load(); }
    double getPreviewLength() const;

    // global settings
    double getMinBpm() const noexcept { return minBpm; }
    void setMinBpm (double);

    History history;

private:
    void startGenerate (const bf::GenParams&, const juce::String& existingEntryId, bool autoplay);
    void setRender (std::shared_ptr<const bf::Render>);
    void loadSampleThen (const juce::File&, std::function<void()> then);
    void setBusy (Busy, const juce::String& statusText);
    juce::PropertiesFile& settings();

    juce::AudioFormatManager formats;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("BeatFlip worker") };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<int> jobCounter { 0 };

    std::shared_ptr<const bf::Analysis> analysis;
    std::shared_ptr<const bf::Render> render;          // message thread copy
    std::shared_ptr<const bf::Render> audioRender;     // guarded by renderLock
    juce::SpinLock renderLock;

    juce::String currentEntryId;
    std::map<int, juce::File> stemFiles;               // written stems for the current render

    Busy busy = Busy::idle;
    juce::String status, error;

    std::atomic<bool> playing { false }, loop { true };
    std::atomic<double> playPos { 0.0 };
    std::atomic<float> outGainDb { 0.0f };
    std::atomic<int> previewStem { 0 };
    juce::SmoothedValue<float> gainSmoothed;

    double hostRate = 44100.0;
    double minBpm = 70.0;
    std::unique_ptr<juce::PropertiesFile> settingsFile;

    juce::File pendingStateSample;
    juce::var pendingStateParams;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatFlipProcessor)
};

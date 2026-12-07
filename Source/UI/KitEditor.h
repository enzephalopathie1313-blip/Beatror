#pragma once

#include "Theme.h"
#include "PluginProcessor.h"

/** The user's drum kits: list on the left, the five voices of the selected kit on the right.
    Drop a folder anywhere to import it as a kit, drop files on a voice row to add them there
    (or anywhere else in the panel to sort them automatically). */
class KitEditor : public juce::Component,
                  public juce::FileDragAndDropTarget,
                  private juce::ListBoxModel,
                  private juce::ChangeListener
{
public:
    explicit KitEditor (BeatFlipProcessor&);
    ~KitEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

    std::function<void()> onClose;
    std::function<void (int kitId)> onUseKit;     // the editor makes it the kit of the beat

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override { dropHover = false; hoverVoice = -1; repaint(); }

private:
    /** One voice of the kit: its sounds as little waveforms, play / add / clear. */
    class VoiceRow : public juce::Component
    {
    public:
        VoiceRow (KitEditor&, int voice);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseUp (const juce::MouseEvent&) override;

        juce::TextButton playBtn { "Play" }, addBtn { "Add" }, clearBtn { "Clear" };

    private:
        KitEditor& owner;
        int voice;
    };

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void newKit();
    void importFolder();
    void addFilesTo (int voice);
    void deleteKit();
    int voiceAt (juce::Point<int>) const;

    BeatFlipProcessor& proc;
    juce::ListBox list;
    juce::TextButton newBtn { "New" }, importBtn { "Import folder" }, sampleBtn { "Save SAMPLE kit" },
                     deleteBtn { "Delete" }, folderBtn { "Open folder" }, rescanBtn { "Rescan" },
                     useBtn { "Use this kit" }, closeBtn { "Close" };
    std::vector<std::unique_ptr<VoiceRow>> rows;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> listArea, kitArea, titleArea, messageArea;
    int seenVersion = -1;
    bool dropHover = false;
    int hoverVoice = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KitEditor)
};

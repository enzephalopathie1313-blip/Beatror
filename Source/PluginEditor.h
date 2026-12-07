#pragma once

#include "PluginProcessor.h"
#include "UI/Theme.h"
#include "UI/WaveformView.h"
#include "UI/HistoryPanel.h"
#include "UI/KitEditor.h"

/** Button that paints a vector icon. */
class IconButton : public juce::Button
{
public:
    enum class Icon { toStart, prev, play, stop, next, toEnd, heart, cross };
    explicit IconButton (Icon i) : juce::Button ({}), icon (i) {}
    void setIcon (Icon i) { if (i != icon) { icon = i; repaint(); } }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool primary = false;
    bool filled = false;          // heart: liked

private:
    Icon icon;
};

/** A stem: click to preview, drag into the DAW to drop the rendered file. */
class StemButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    StemButton (BeatFlipProcessor&, bf::Stem);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    BeatFlipProcessor& proc;
    bf::Stem stem;
    bool dragging = false;
};

/** Rotary knob with a caption and a value readout. */
class Knob : public juce::Component
{
public:
    Knob (const juce::String& name, juce::Colour colour);
    void resized() override;
    void paint (juce::Graphics&) override;
    juce::Slider slider;

private:
    juce::String name;
    juce::Colour colour;
};

class Logo : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};

/** AI stem separation status: click to start, download the model or cancel. */
class StemsBadge : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StemsBadge (BeatFlipProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    BeatFlipProcessor& proc;
};

/** What the plugin has learned about the user's taste. */
class TastePanel : public juce::Component
{
public:
    explicit TastePanel (BeatFlipProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

    juce::Slider amount;
    std::function<void()> onAmountChanged;

private:
    BeatFlipProcessor& proc;
    juce::TextButton resetBtn { "Reset" };
    juce::Label amountLabel { {}, "TASTE" }, amountValue;
};

/** LCD-style read-out of the current beat. */
class LcdDisplay : public juce::Component
{
public:
    explicit LcdDisplay (BeatFlipProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;

private:
    BeatFlipProcessor& proc;
};

//==============================================================================
class BeatFlipEditor : public juce::AudioProcessorEditor,
                       public juce::FileDragAndDropTarget,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    explicit BeatFlipEditor (BeatFlipProcessor&);
    ~BeatFlipEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refreshFromProcessor();
    void syncControlsFromParams();
    void paramsEdited();           // schedules a live re-render
    void chooseSample();
    void exportAll();
    void showSettings();
    void jumpSection (int direction);
    void diceLab();
    void zeroLab();
    void likeCurrent();
    void rebuildKitBox();
    void showKits (bool);
    void setProMode (bool);
    void addMyKit();
    void showHistory (bool);
    bool proMode = false;
    float uiScale = 1.0f;
    void layout();
    bool shownNoKitHelp = false;

    BeatFlipProcessor& proc;
    theme::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };

    Logo logo;
    juce::TextButton modeBeat { "Loop" }, modeChops { "Chops" };
    LcdDisplay lcd;
    juce::TextButton settingsBtn { "Settings" }, kitsBtn { "Kits" }, libraryBtn { "Library" }, historyBtn { "History" };
    IconButton likeBtn { IconButton::Icon::heart }, nopeBtn { IconButton::Icon::cross };

    IconButton toStart { IconButton::Icon::toStart }, prevBtn { IconButton::Icon::prev },
               playBtn { IconButton::Icon::play }, nextBtn { IconButton::Icon::next }, toEnd { IconButton::Icon::toEnd };
    juce::TextButton loopBtn { "Loop" }, syncBtn { "Host sync" }, liveBtn { "Live" }, proBtn { "More" };
    juce::Label outLabel { {}, "Output" }, outValue, drumLabel { {}, "Drum level" }, drumValue;
    juce::Slider outSlider, drumSlider;

    juce::TextButton loadBtn { "Open" }, generateBtn { "Generate" }, mutateBtn { "Mutate" },
                     rerollDrumsBtn { "New drums" }, rerollChopsBtn { "New chops" };
    juce::Label fileLabel;
    StemsBadge stemsBadge;

    juce::Label drumsLabel { {}, "Drums" }, bpmLabel { {}, "Tempo" }, loopLabel { {}, "Loop" },
                varLabel { {}, "Fills" }, secLabel { {}, "Form" }, grooveLabel { {}, "Groove" },
                lengthLabel { {}, "Bars" }, outputLabel { {}, "Width" }, sourceLabel { {}, "Source" },
                styleLabel { {}, "Drum style" };
    juce::TextButton drumsKit { "Kit" }, drumsBreak { "Break" }, drumsOff { "Off" };
    juce::ComboBox kitBox, bpmBox, loopBox, varBox, secBox, grooveBox, lengthBox, sourceBox;
    juce::TextButton stereoBtn { "Stereo" }, monoBtn { "Mono" };
    juce::Label pitchLabel { {}, "Pitch" }, pitchValue;
    juce::Slider pitchSlider;
    juce::TextButton pitchTape { "Tape" }, pitchKey { "Key" };

    std::vector<std::unique_ptr<Knob>> labKnobs;
    juce::TextButton diceBtn { "Dice" }, zeroBtn { "Zero" };

    WaveformView waveform;
    OverviewView overview;

    std::vector<std::unique_ptr<StemButton>> stemButtons;
    juce::TextButton exportBtn { "Export all" };
    juce::Label statusLabel;

    HistoryPanel historyPanel;
    TastePanel tastePanel;
    KitEditor kitEditor;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> engineModule, labModule, outputModule, stageArea;
    bool dropHover = false;
    bool wasPlaying = false;
    int seenParamsVersion = -1;
    juce::uint32 rerenderAt = 0;
    int devTicks = -1;
    int seenKitsVersion = -1;
    static constexpr int manageKitsItem = 2000000, addKitItem = 2000001, noDrumsItem = 2000002;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatFlipEditor)
};

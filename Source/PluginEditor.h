#pragma once

#include "PluginProcessor.h"
#include "UI/Theme.h"
#include "UI/WaveformView.h"
#include "UI/HistoryPanel.h"

/** Button that paints a vector icon. */
class IconButton : public juce::Button
{
public:
    enum class Icon { toStart, prev, play, stop, next, toEnd };
    explicit IconButton (Icon i) : juce::Button ({}), icon (i) {}
    void setIcon (Icon i) { if (i != icon) { icon = i; repaint(); } }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    juce::Colour fill = theme::panel2;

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

class Logo : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};

class InfoBox : public juce::Component
{
public:
    explicit InfoBox (BeatFlipProcessor& p) : proc (p) {}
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
    void chooseSample();
    void exportAll();
    void showSettings();
    void jumpSection (int direction);

    BeatFlipProcessor& proc;
    theme::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };

    Logo logo;
    juce::TextButton modeBeat { "Beat" }, modeChops { "Chops" };
    InfoBox info;
    juce::TextButton settingsBtn { "Settings" }, libraryBtn { "Library" };

    IconButton toStart { IconButton::Icon::toStart }, prevBtn { IconButton::Icon::prev },
               playBtn { IconButton::Icon::play }, nextBtn { IconButton::Icon::next }, toEnd { IconButton::Icon::toEnd };
    juce::TextButton loopBtn { "Loop" };
    juce::Label outLabel { {}, "Out" }, outDb;
    juce::Slider outSlider;

    juce::Label sampleLabel { {}, "Sample" }, fileLabel;
    juce::TextButton loadBtn { "Load sample" }, generateBtn { "Generate" };

    juce::Label drumsLabel { {}, "DRUMS" }, bpmLabel { {}, "BPM" }, loopLabel { {}, "LOOP" },
                varLabel { {}, "VARIATION" }, secLabel { {}, "SECTIONS" }, outputLabel { {}, "OUTPUT" };
    juce::TextButton drumsKit { "Kit" }, drumsBreak { "Break" }, drumsOff { "Off" };
    juce::ComboBox kitBox, bpmBox, loopBox, varBox, secBox;
    juce::TextButton stereoBtn { "Stereo" }, monoBtn { "Mono" };

    WaveformView waveform;
    OverviewView overview;

    StemButton stemBeat, stemNoDrums, stemChops, stemMidi;
    juce::TextButton exportBtn { "Export..." };
    juce::Label statusLabel;

    HistoryPanel historyPanel;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> samplePanel;
    bool dropHover = false;
    int devTicks = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatFlipEditor)
};

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace theme
{
    inline const juce::Colour bg      { 0xff121318 };
    inline const juce::Colour panel   { 0xff1b1d24 };
    inline const juce::Colour panel2  { 0xff242731 };
    inline const juce::Colour outline { 0xff323644 };
    inline const juce::Colour text    { 0xffe9e9ef };
    inline const juce::Colour dim     { 0xff8a8fa3 };
    inline const juce::Colour accent  { 0xffff6a3d };   // generate / play
    inline const juce::Colour accent2 { 0xff3fb6a8 };   // selection

    juce::Colour sectionColour (char letter);
    juce::Font font (float height, bool bold = false);

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
        juce::Font getPopupMenuFont() override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        juce::Font getLabelFont (juce::Label&) override;
        void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
        juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
        void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
        void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    };
}

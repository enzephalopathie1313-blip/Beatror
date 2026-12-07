#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Minimal look: neutral graphite, one warm accent, plain sans text, no outlines. */
namespace theme
{
    inline const juce::Colour bg       { 0xff111113 };
    inline const juce::Colour panel    { 0xff18181b };
    inline const juce::Colour panel2   { 0xff222226 };
    inline const juce::Colour outline  { 0xff2c2c31 };
    inline const juce::Colour text     { 0xffeeeef0 };
    inline const juce::Colour dim      { 0xff85858f };
    inline const juce::Colour accent   { 0xfff0b14a };   // warm amber: generate, play, selection
    inline const juce::Colour accent2  { 0xffe8746a };   // soft coral: like, errors
    inline const juce::Colour lcd      { 0xff151517 };   // waveform background
    inline const juce::Colour lcdText  { 0xffd9d9de };

    juce::Colour sectionColour (char letter);
    juce::Font font (float height, bool bold = false);
    juce::Font mono (float height, bool bold = false);

    /** Plain rounded panel (the caption is ignored: kept for older call sites). */
    void drawModule (juce::Graphics&, juce::Rectangle<int>, const juce::String& caption, juce::Colour captionColour);

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
        juce::Font getPopupMenuFont() override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
        juce::Font getLabelFont (juce::Label&) override;
        void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
        juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
        void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
        void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    };
}

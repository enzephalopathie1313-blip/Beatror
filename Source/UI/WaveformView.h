#pragma once

#include "Theme.h"
#include "Engine/Types.h"
#include "Engine/Export.h"

/** Min/max peaks of a buffer, one pair per pixel column. */
struct Peaks
{
    std::vector<float> lo, hi;
    const void* key = nullptr;
    int width = 0;

    void compute (const juce::AudioBuffer<float>& b, int numColumns, const void* newKey);
};

/** Main display: the generated beat coloured by section, or the loaded sample before generation. */
class WaveformView : public juce::Component
{
public:
    WaveformView();
    void resized() override { placePlayhead(); }
    void setSource (std::shared_ptr<const bf::Analysis>);
    void setRender (std::shared_ptr<const bf::Render>, bf::Stem);
    void setPlayhead (double samplePos);
    void setBusyText (const juce::String&);

    std::function<void (double)> onSeek;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    const juce::AudioBuffer<float>* currentBuffer() const;
    void seekFrom (const juce::MouseEvent&);
    void placePlayhead();

    /** The playhead is its own little component: moving it repaints a few pixels, while the
        waveform underneath stays a cached image (it used to be redrawn 30 times a second). */
    struct PlayheadLine : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::text.withAlpha (0.12f));
            g.fillRect (0, 0, getWidth() - 2, getHeight());
            g.setColour (theme::text);
            g.fillRect (getWidth() - 2, 0, 2, getHeight());
        }
    } playheadLine;

    std::shared_ptr<const bf::Analysis> analysis;
    std::shared_ptr<const bf::Render> render;
    bf::Stem stem = bf::Stem::beat;
    double playhead = 0;
    juce::String busyText;
    Peaks peaks;
};

/** Thin strip showing the whole source sample and where the chops come from. */
class OverviewView : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setSource (std::shared_ptr<const bf::Analysis>);
    void setRender (std::shared_ptr<const bf::Render>, bf::Stem);
    void setPlayhead (double samplePos);
    void paint (juce::Graphics&) override;

private:
    int activeChop() const;

    std::shared_ptr<const bf::Analysis> analysis;
    std::shared_ptr<const bf::Render> render;
    bf::Stem stem = bf::Stem::beat;
    std::vector<char> chopLetters;
    double playhead = 0;
    int lastActive = -2;
    Peaks peaks;
};

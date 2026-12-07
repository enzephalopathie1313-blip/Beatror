#include "Theme.h"

namespace theme
{

juce::Colour sectionColour (char letter)
{
    switch (letter)
    {
        case 'A': return juce::Colour (0xffc6f135);
        case 'B': return juce::Colour (0xff34d3e6);
        case 'C': return juce::Colour (0xffff3e8a);
        default:  return juce::Colour (0xffffae2b);
    }
}

juce::Font font (float height, bool bold)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font mono (float height, bool bold)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height,
                                          bold ? juce::Font::bold : juce::Font::plain));
}

void drawModule (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& caption, juce::Colour captionColour)
{
    auto f = r.toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (f, 4.0f);

    // dot grid texture
    g.setColour (juce::Colours::white.withAlpha (0.025f));
    for (int y = r.getY() + 8; y < r.getBottom() - 4; y += 10)
        for (int x = r.getX() + 8; x < r.getRight() - 4; x += 10)
            g.fillRect (x, y, 1, 1);

    g.setColour (outline);
    g.drawRoundedRectangle (f.reduced (0.5f), 4.0f, 1.0f);

    if (caption.isNotEmpty())
    {
        g.setFont (mono (10.5f, true));
        const int w = juce::GlyphArrangement::getStringWidthInt (mono (10.5f, true), caption) + 14;
        auto tag = juce::Rectangle<int> (r.getRight() - w - 8, r.getY() - 7, w, 14);
        g.setColour (bg);
        g.fillRect (tag);
        g.setColour (captionColour);
        g.drawText (caption, tag, juce::Justification::centred);
    }
}

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, bg);
    setColour (juce::TextButton::buttonColourId, panel2);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, bg);
    setColour (juce::ComboBox::backgroundColourId, panel2);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::outlineColourId, outline);
    setColour (juce::ComboBox::arrowColourId, dim);
    setColour (juce::PopupMenu::backgroundColourId, panel2);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, bg);
    setColour (juce::Label::textColourId, text);
    setColour (juce::TextEditor::backgroundColourId, panel2);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, outline);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ScrollBar::thumbColourId, outline);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff20261c));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, dim);
    setColour (juce::Slider::rotarySliderFillColourId, accent);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : base;
    if (! b.isEnabled()) c = c.withMultipliedAlpha (0.4f);
    if (down) c = c.darker (0.2f);
    else if (over) c = c.brighter (0.1f);

    const float radius = 3.0f;
    juce::Path p;
    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius,
                           ! b.isConnectedOnLeft() && ! b.isConnectedOnTop(),
                           ! b.isConnectedOnRight() && ! b.isConnectedOnTop(),
                           ! b.isConnectedOnLeft() && ! b.isConnectedOnBottom(),
                           ! b.isConnectedOnRight() && ! b.isConnectedOnBottom());
    g.setColour (c);
    g.fillPath (p);
    g.setColour (b.getToggleState() ? c : outline.brighter (0.15f));
    g.strokePath (p, juce::PathStrokeType (1.0f));
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    auto c = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    g.setColour (b.isEnabled() ? c : c.withMultipliedAlpha (0.45f));
    g.drawText (b.getButtonText().toUpperCase(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, false);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return mono (juce::jmin (13.0f, (float) h * 0.42f), true);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.45f));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (box.hasKeyboardFocus (false) ? accent : outline.brighter (0.15f));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);

    juce::Path arrow;
    const float cx = (float) w - 11.0f, cy = (float) h * 0.5f;
    arrow.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.setColour (box.isEnabled() ? accent : dim);
    g.fillPath (arrow);
}

juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox&) { return mono (13.0f); }

void LookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 22, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font LookAndFeel::getPopupMenuFont() { return mono (13.0f); }

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                    juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f;
    const auto c = s.findColour (juce::Slider::rotarySliderFillColourId);
    g.setColour (outline);
    g.fillRect ((float) x, cy - 1.5f, (float) w, 3.0f);
    g.setColour (c);
    g.fillRect ((float) x, cy - 1.5f, pos - (float) x, 3.0f);
    g.setColour (text);
    g.fillRect (pos - 3.0f, cy - 8.0f, 6.0f, 16.0f);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto c = s.findColour (juce::Slider::rotarySliderFillColourId);
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float size = std::min (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (size, size);
    const auto centre = r.getCentre();
    const float radius = size * 0.5f;
    const float angle = start + pos * (end - start);

    // ticks
    g.setColour (outline.brighter (0.2f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (end - start) * (float) i / 10.0f;
        const auto p1 = centre.getPointOnCircumference (radius, a);
        const auto p2 = centre.getPointOnCircumference (radius - 3.0f, a);
        g.drawLine ({ p1, p2 }, 1.0f);
    }

    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, radius - 6, radius - 6, 0, start, end, true);
    g.setColour (outline);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    if (pos > 0.001f)
    {
        value.addCentredArc (centre.x, centre.y, radius - 6, radius - 6, 0, start, angle, true);
        g.setColour (c);
        g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    const float inner = radius - 11.0f;
    g.setColour (panel2.brighter (0.05f));
    g.fillEllipse (centre.x - inner, centre.y - inner, inner * 2, inner * 2);
    g.setColour (outline.brighter (0.3f));
    g.drawEllipse (centre.x - inner, centre.y - inner, inner * 2, inner * 2, 1.0f);
    g.setColour (pos > 0.001f ? c : dim);
    g.drawLine ({ centre.getPointOnCircumference (inner * 0.25f, angle), centre.getPointOnCircumference (inner - 2.0f, angle) }, 2.2f);
}

juce::Font LookAndFeel::getLabelFont (juce::Label& l) { return l.getFont(); }

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h)
{
    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRect (0, 0, w, h);
    g.setColour (accent);
    g.drawRect (0, 0, w, h, 1);
    g.setColour (text);
    g.setFont (mono (12.0f));
    g.drawText (t, 0, 0, w, h, juce::Justification::centred);
}

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& t, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    const int w = juce::GlyphArrangement::getStringWidthInt (mono (12.0f), t) + 20, h = 24;
    return juce::Rectangle<int> (pos.x + 12, pos.y + 16, w, h).constrainedWithin (parent);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 3.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.hasKeyboardFocus (true) ? accent : outline.brighter (0.15f));
    g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 3.0f, 1.0f);
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    auto r = b.getLocalBounds();
    auto box = r.removeFromLeft (r.getHeight()).reduced (5).toFloat();
    g.setColour (outline.brighter (0.2f));
    g.drawRect (box, 1.0f);
    if (b.getToggleState())
    {
        g.setColour (accent);
        g.fillRect (box.reduced (3.0f));
    }
    g.setColour (text);
    g.setFont (mono (12.5f));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (4), juce::Justification::centredLeft);
}

} // namespace theme

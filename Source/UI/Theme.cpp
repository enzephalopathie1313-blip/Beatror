#include "Theme.h"

namespace theme
{

juce::Colour sectionColour (char letter)
{
    switch (letter)
    {
        case 'A': return juce::Colour (0xfff0b14a);
        case 'B': return juce::Colour (0xff8fb8de);
        case 'C': return juce::Colour (0xffc99be0);
        default:  return juce::Colour (0xff9fd0a8);
    }
}

juce::Font font (float height, bool bold)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font mono (float height, bool bold)
{
    // the whole interface uses one sans face now; "mono" stays as a name for the old call sites
    return font (height, bold);
}

void drawModule (juce::Graphics& g, juce::Rectangle<int> r, const juce::String&, juce::Colour)
{
    g.setColour (panel);
    g.fillRoundedRectangle (r.toFloat(), 10.0f);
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
    setColour (juce::ComboBox::focusedOutlineColourId, juce::Colours::transparentBlack);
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
    setColour (juce::ScrollBar::thumbColourId, panel2.brighter (0.15f));
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff2a2a2f));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, dim);
    setColour (juce::Slider::rotarySliderFillColourId, accent);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat();
    auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : base;
    if (! b.isEnabled()) c = c.withMultipliedAlpha (0.4f);
    if (down) c = c.darker (0.15f);
    else if (over) c = c.brighter (0.08f);

    const float radius = juce::jmin (8.0f, r.getHeight() * 0.5f);
    juce::Path p;
    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius,
                           ! b.isConnectedOnLeft() && ! b.isConnectedOnTop(),
                           ! b.isConnectedOnRight() && ! b.isConnectedOnTop(),
                           ! b.isConnectedOnLeft() && ! b.isConnectedOnBottom(),
                           ! b.isConnectedOnRight() && ! b.isConnectedOnBottom());
    g.setColour (c);
    g.fillPath (p);
    if (b.isConnectedOnRight() && ! b.getToggleState())
    {
        g.setColour (bg.withAlpha (0.6f));     // hairline between segmented buttons
        g.fillRect (r.getRight() - 1.0f, r.getY() + 7.0f, 1.0f, r.getHeight() - 14.0f);
    }
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    auto c = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    g.setColour (b.isEnabled() ? c : c.withMultipliedAlpha (0.45f));
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, false);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return font (juce::jmin (14.0f, (float) h * 0.42f));
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h);
    auto c = box.findColour (juce::ComboBox::backgroundColourId);
    if (box.isMouseOver (true)) c = c.brighter (0.08f);
    g.setColour (c.withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.45f));
    g.fillRoundedRectangle (r, juce::jmin (8.0f, r.getHeight() * 0.5f));

    juce::Path arrow;
    const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
    arrow.startNewSubPath (cx - 3.5f, cy - 1.5f);
    arrow.lineTo (cx, cy + 2.0f);
    arrow.lineTo (cx + 3.5f, cy - 1.5f);
    g.setColour (dim);
    g.strokePath (arrow, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox&) { return font (14.0f); }

void LookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font LookAndFeel::getPopupMenuFont() { return font (14.0f); }

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                    juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f;
    const auto c = s.findColour (juce::Slider::rotarySliderFillColourId);
    g.setColour (panel2.brighter (0.06f));
    g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);

    // bipolar ranges (pitch, levels around 0) fill from zero, the others from the left
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float zero = bipolar ? (float) x + (float) w * (float) ((0.0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) : (float) x;
    g.setColour (c.withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.4f));
    g.fillRoundedRectangle (juce::jmin (zero, pos), cy - 2.0f, std::abs (pos - zero), 4.0f, 2.0f);
    if (bipolar)
    {
        g.setColour (dim.withAlpha (0.6f));
        g.fillRect (zero - 0.5f, cy - 5.0f, 1.0f, 10.0f);
    }
    const float r = s.isMouseOverOrDragging() ? 7.5f : 6.5f;
    g.setColour (text);
    g.fillEllipse (pos - r, cy - r, r * 2.0f, r * 2.0f);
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

    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, radius - 6, radius - 6, 0, start, end, true);
    g.setColour (panel2.brighter (0.06f));
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    if (pos > 0.001f)
    {
        value.addCentredArc (centre.x, centre.y, radius - 6, radius - 6, 0, start, angle, true);
        g.setColour (c);
        g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    const float inner = radius - 11.0f;
    g.setColour (panel2);
    g.fillEllipse (centre.x - inner, centre.y - inner, inner * 2, inner * 2);
    g.setColour (pos > 0.001f ? c : dim);
    g.drawLine ({ centre.getPointOnCircumference (inner * 0.25f, angle), centre.getPointOnCircumference (inner - 2.0f, angle) }, 2.2f);
}

juce::Font LookAndFeel::getLabelFont (juce::Label& l) { return l.getFont(); }

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h)
{
    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 6.0f);
    g.setColour (text);
    g.setFont (font (13.0f));
    g.drawText (t, 0, 0, w, h, juce::Justification::centred);
}

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& t, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    const int w = juce::GlyphArrangement::getStringWidthInt (font (13.0f), t) + 24, h = 28;
    return juce::Rectangle<int> (pos.x + 12, pos.y + 16, w, h).constrainedWithin (parent);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0.0f, 0.0f, (float) w, (float) h, 8.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    if (e.hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.7f));
        g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 8.0f, 1.0f);
    }
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    // a small switch
    auto r = b.getLocalBounds();
    auto sw = r.removeFromLeft (34).withSizeKeepingCentre (30, 16).toFloat();
    const bool on = b.getToggleState();
    g.setColour (on ? accent : panel2.brighter (0.08f));
    g.fillRoundedRectangle (sw, 8.0f);
    g.setColour (on ? bg : dim);
    const float d = 12.0f;
    g.fillEllipse (on ? sw.getRight() - d - 2.0f : sw.getX() + 2.0f, sw.getCentreY() - d * 0.5f, d, d);
    g.setColour (text);
    g.setFont (font (13.5f));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (6), juce::Justification::centredLeft);
}

} // namespace theme

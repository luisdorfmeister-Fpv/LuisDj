#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "BinaryData.h"

namespace theme
{
// flaches, neutrales Grau; Farbe nur dort, wo sie etwas bedeutet (cyan = Deck 1, pink = Deck 2)
const juce::Colour bg(0xff0c0c0d), panel(0xff161617), panelLight(0xff2a2a2d), outline(0xff3a3a3e),
                   text(0xffe6e6e8), dim(0xff8c8c92), cyan(0xff2196f3), violet(0xff46586a), pink(0xffe5322d);
}

// Einheitliches Aussehen fuer Knoepfe, Drehregler und Fader
class LuisLook : public juce::LookAndFeel_V4
{
public:
    LuisLook()
    {
        using namespace theme;
        setColour(juce::TextButton::buttonColourId, panelLight);
        setColour(juce::TextButton::textColourOffId, text);
        setColour(juce::ComboBox::backgroundColourId, panelLight);
        setColour(juce::ComboBox::outlineColourId, outline);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::Label::textColourId, dim);
        setColour(juce::ListBox::backgroundColourId, panel);
        setColour(juce::TextEditor::backgroundColourId, panel);
        setColour(juce::TextEditor::outlineColourId, outline);
        setColour(juce::TextEditor::focusedOutlineColourId, violet);
        setColour(juce::TextEditor::textColourId, text);
        setColour(juce::PopupMenu::backgroundColourId, panelLight);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, violet);
        setColour(juce::TooltipWindow::backgroundColourId, panelLight);
        setColour(juce::TooltipWindow::textColourId, text);
        setColour(juce::Slider::rotarySliderFillColourId, cyan);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(colour.brighter(down ? 0.3f : over ? 0.12f : 0.0f));
        g.fillRoundedRectangle(r, 2.0f);
    }
    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setFont(getTextButtonFont(b, b.getHeight()));
        g.setColour(b.findColour(juce::TextButton::textColourOffId));
        g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(2, 1), juce::Justification::centred, 2, 0.6f);
    }
    juce::Font getTextButtonFont(juce::TextButton&, int height) override
    {
        return juce::FontOptions(juce::jmin(12.0f, height * 0.55f), juce::Font::bold);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float from, float to, juce::Slider& s) override
    {
        const float size = (float) juce::jmin(w, h) - 4.0f, radius = size * 0.5f;
        const float cx = x + w * 0.5f, cy = y + h * 0.5f, angle = from + pos * (to - from);
        const auto fill = s.findColour(juce::Slider::rotarySliderFillColourId);
        juce::Path back, value;
        back.addCentredArc(cx, cy, radius - 2, radius - 2, 0, from, to, true);
        // Regler mit Mittelstellung (EQ, Filter, Tempo) fuellen sich von der Mitte aus
        const bool centred = std::abs(s.getDoubleClickReturnValue() - (s.getMinimum() + s.getMaximum()) * 0.5) < 0.001
                             && s.getDoubleClickReturnValue() != s.getMinimum();
        value.addCentredArc(cx, cy, radius - 2, radius - 2, 0, centred ? (from + to) * 0.5f : from, angle, true);
        const juce::PathStrokeType stroke(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour(theme::outline); g.strokePath(back, stroke);
        g.setColour(fill);           g.strokePath(value, stroke);
        const float body = radius - 6.0f;
        g.setColour(juce::Colour(0xff222225));
        g.fillEllipse(cx - body, cy - body, body * 2, body * 2);
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -body + 1.0f, 3.0f, body * 0.6f, 1.5f);
        g.setColour(juce::Colours::white);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(cx, cy));
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                          juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = y + h * 0.5f;
        g.setColour(theme::outline);
        g.fillRoundedRectangle((float) x, cy - 2, (float) w, 4, 2);
        g.setColour(juce::Colour(0xff77777d));
        g.fillRoundedRectangle((float) x, cy - 2, juce::jmax(0.0f, pos - x), 4, 2);
        g.setColour(juce::Colours::white);
        g.fillRoundedRectangle(pos - 4, cy - 9, 8, 18, 3);
    }
};

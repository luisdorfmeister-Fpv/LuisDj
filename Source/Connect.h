#pragma once
#include "Look.h"

// Animation beim Anstecken eines Controllers (schematische Zeichnung)
class ConnectAnimation : public juce::Component, private juce::Timer
{
public:
    ConnectAnimation() { setVisible(false); }

    void show(const juce::String& deviceName, bool fourChannels)
    {
        name = deviceName; channels = fourChannels ? 4 : 2;
        start = juce::Time::getMillisecondCounter();
        setVisible(true); toFront(false); setAlpha(1.0f);
        startTimerHz(60);
    }
    void mouseDown(const juce::MouseEvent&) override { finish(); }

    void paint(juce::Graphics& g) override
    {
        const float t = (juce::Time::getMillisecondCounter() - start) / 1000.0f;
        g.fillAll(juce::Colour(0xf0101011));
        auto ease = [](float x) { x = juce::jlimit(0.0f, 1.0f, x); return 1.0f - std::pow(1.0f - x, 3.0f); };

        const float w = 640.0f, h = 300.0f;
        const float x = (getWidth() - w) / 2, y = (getHeight() - h) / 2 - 30 + (1.0f - ease(t / 0.5f)) * 220.0f;

        // USB-Kabel steckt sich ein
        const float plug = ease((t - 0.35f) / 0.45f);
        const float px = x + w / 2, py = y - 16 - (1.0f - plug) * 90.0f;
        g.setColour(juce::Colour(0xff6a6a70));
        g.fillRect(px - 3, 0.0f, 6.0f, juce::jmax(0.0f, py - 18));
        g.fillRoundedRectangle(px - 13, py - 20, 26, 26, 3);
        g.setColour(juce::Colour(0xffb8b8bd));
        g.fillRect(px - 8, py + 6, 16.0f, 10.0f);

        const bool on = t > 0.8f;
        g.setColour(juce::Colour(0xff232326));
        g.fillRoundedRectangle(x, y, w, h, 14);
        g.setColour(on ? juce::Colours::white.withAlpha(0.7f) : juce::Colour(0xff4a4a50));
        g.drawRoundedRectangle(x, y, w, h, 14, 2);

        const float spin = juce::jmax(0.0f, t - 0.8f) * 4.0f;
        for (int side = 0; side < 2; ++side)
        {
            const auto colour = side == 0 ? theme::cyan : theme::pink;
            const float cx = x + (side == 0 ? 120.0f : w - 120.0f), cy = y + 112, r = 80;
            g.setColour(juce::Colour(0xff0e0e10)); g.fillEllipse(cx - r, cy - r, r * 2, r * 2);
            g.setColour(juce::Colour(0xff3a3a40)); g.drawEllipse(cx - r + 12, cy - r + 12, (r - 12) * 2, (r - 12) * 2, 1.5f);
            if (on)
            {
                juce::Path ring;
                ring.addCentredArc(cx, cy, r - 4, r - 4, 0, 0, juce::MathConstants<float>::twoPi * ease((t - 0.8f) / 0.7f), true);
                g.setColour(colour); g.strokePath(ring, juce::PathStrokeType(4.0f));
                g.drawLine(cx, cy, cx + std::sin(spin) * (r - 14), cy - std::cos(spin) * (r - 14), 3.0f);
            }
            g.setColour(juce::Colour(0xff2c2c30)); g.fillEllipse(cx - 24, cy - 24, 48, 48);
            for (int p = 0; p < 8; ++p) // Pads leuchten nacheinander auf
            {
                const bool lit = t > 1.0f + 0.07f * (side * 8 + p);
                g.setColour(lit ? colour : juce::Colour(0xff121214));
                g.fillRoundedRectangle(cx - 76 + (p % 4) * 39.0f, y + 212 + (p / 4) * 36.0f, 34, 31, 3);
            }
        }
        for (int c = 0; c < channels; ++c) // Mischpult in der Mitte
        {
            const float cx = x + w / 2 + (c - (channels - 1) * 0.5f) * 40.0f;
            for (int k = 0; k < 4; ++k)
            {
                g.setColour(juce::Colour(0xff0e0e10)); g.fillEllipse(cx - 9, y + 26 + k * 30.0f, 18, 18);
                g.setColour(on ? juce::Colours::white : juce::Colour(0xff55555a)); g.fillRect(cx - 1, y + 28 + k * 30.0f, 2.0f, 7.0f);
            }
            g.setColour(juce::Colour(0xff0e0e10)); g.fillRect(cx - 2, y + 160, 4.0f, 90.0f);
            const float level = ease((t - 0.9f - 0.1f * c) / 0.6f);
            g.setColour(juce::Colour(0xffc8c8cc)); g.fillRoundedRectangle(cx - 12, y + 232 - level * 58, 24, 11, 2);
        }
        g.setColour(juce::Colour(0xff0e0e10)); g.fillRect(x + w / 2 - 60, y + 274, 120.0f, 4.0f);
        g.setColour(juce::Colour(0xffc8c8cc));
        g.fillRoundedRectangle(x + w / 2 - 6 + std::sin(spin * 0.7f) * 48 * ease((t - 1.0f) / 0.5f), y + 264, 12, 24, 2);

        g.setColour(theme::text.withAlpha(ease((t - 1.0f) / 0.4f)));
        g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
        g.drawText(name + " verbunden", 0, (int) (y + h + 24), getWidth(), 36, juce::Justification::centred);
        g.setColour(theme::dim.withAlpha(ease((t - 1.3f) / 0.4f)));
        g.setFont(juce::FontOptions(15.0f));
        g.drawText("Bereit zum Mixen", 0, (int) (y + h + 62), getWidth(), 22, juce::Justification::centred);
    }

private:
    void finish() { stopTimer(); setVisible(false); }
    void timerCallback() override
    {
        const float t = (juce::Time::getMillisecondCounter() - start) / 1000.0f;
        if (t > 3.6f) { finish(); return; }
        setAlpha(juce::jlimit(0.0f, 1.0f, (3.6f - t) / 0.4f));
        repaint();
    }
    juce::String name;
    juce::uint32 start = 0;
    int channels = 4;
};

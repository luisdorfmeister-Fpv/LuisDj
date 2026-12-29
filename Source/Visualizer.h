#pragma once
#include "Engine.h"
#include "Look.h"
#include <juce_dsp/juce_dsp.h>

// Visualizer: Klick = naechster Stil, F oder Rechtsklick = Vollbild, Esc = schliessen
class Visualizer : public juce::Component, private juce::Timer
{
public:
    Visualizer(Mixer& m, std::function<juce::String()> title) : mixer(m), nowPlaying(std::move(title))
    {
        logo = juce::ImageCache::getFromMemory(BinaryData::logo_png, BinaryData::logo_pngSize);
        setWantsKeyboardFocus(true);
        setOpaque(true);
        setSize(960, 560);
        startTimerHz(50);
    }
    std::function<void()> onFullscreen, onClose;
    int mode = 0;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onFullscreen) onFullscreen(); }
        else mode = (mode + 1) % 3;
    }
    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k.getTextCharacter() == 'f' || k == juce::KeyPress::F11Key) { if (onFullscreen) onFullscreen(); return true; }
        if (k == juce::KeyPress::escapeKey) { if (onClose) onClose(); return true; }
        if (k == juce::KeyPress::spaceKey) { mode = (mode + 1) % 3; return true; }
        return false;
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const float w = area.getWidth(), h = area.getHeight(), cx = w / 2, cy = h / 2;
        g.setGradientFill({ juce::Colour(0xff151517).interpolatedWith(juce::Colour(0xff26262a), bass), cx, cy,
                            theme::bg, 0.0f, 0.0f, true });
        g.fillAll();
        auto colourAt = [](float f) { return f < 0.5f ? theme::cyan.interpolatedWith(theme::violet, f * 2)
                                                      : theme::violet.interpolatedWith(theme::pink, f * 2 - 1); };
        if (mode == 0) // Balken
        {
            const float bw = w / bands;
            for (int i = 0; i < bands; ++i)
            {
                const float bh = levels[i] * h * 0.62f + 3;
                g.setColour(colourAt(i / (float) bands));
                g.fillRoundedRectangle(i * bw + 2, h * 0.76f - bh, bw - 4, bh, 3);
                g.setColour(colourAt(i / (float) bands).withAlpha(0.18f));
                g.fillRoundedRectangle(i * bw + 2, h * 0.76f + 4, bw - 4, bh * 0.3f, 3);
            }
        }
        else if (mode == 1) // Kreis
        {
            const float inner = h * (0.19f + 0.04f * bass);
            for (int i = 0; i < bands * 2; ++i)
            {
                const int b = i < bands ? i : bands * 2 - 1 - i;
                const float a = juce::MathConstants<float>::twoPi * i / (bands * 2);
                const float len = levels[b] * h * 0.24f + 3;
                g.setColour(colourAt(b / (float) bands));
                g.drawLine(cx + std::sin(a) * inner, cy - std::cos(a) * inner,
                           cx + std::sin(a) * (inner + len), cy - std::cos(a) * (inner + len), juce::jmax(2.0f, h / 160));
            }
            g.drawEllipse(cx - inner + 8, cy - inner + 8, (inner - 8) * 2, (inner - 8) * 2, 2.0f);
        }
        else // Welle
        {
            juce::Path p;
            for (int i = 0; i < 1024; ++i)
            {
                const float x = w * i / 1023, y = cy - wave[(size_t) i] * h * 0.32f;
                if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
            }
            g.setColour(theme::violet.withAlpha(0.3f)); g.strokePath(p, juce::PathStrokeType(9.0f));
            g.setGradientFill({ theme::cyan, 0, cy, theme::pink, w, cy, false });
            g.strokePath(p, juce::PathStrokeType(2.5f));
        }
        const float lw = juce::jmin(260.0f, w * 0.28f), lh = lw * logo.getHeight() / juce::jmax(1, logo.getWidth());
        g.setOpacity(1.0f);
        g.drawImage(logo, { 20, 16, lw, lh }, juce::RectanglePlacement::centred);
        g.setColour(theme::text);
        g.setFont(juce::FontOptions(juce::jmax(15.0f, h / 30), juce::Font::bold));
        g.drawText(nowPlaying(), getLocalBounds().reduced(20).removeFromBottom(34), juce::Justification::centred);
    }

private:
    void timerCallback() override
    {
        std::array<float, 4096> data {};
        const int end = mixer.vizWrite.load();
        for (int i = 0; i < 2048; ++i)
        {
            const float x = mixer.vizRing[(size_t) ((end + i) % 2048)].load();
            if (i >= 1024) wave[(size_t) (i - 1024)] = x;
            data[(size_t) i] = x * (0.5f - 0.5f * std::cos(6.2831853f * i / 2047));
        }
        fft.performFrequencyOnlyForwardTransform(data.data());
        const double hzPerBin = mixer.rate / 2048.0;
        for (int b = 0; b < bands; ++b)
        {
            const int lo = juce::jlimit(1, 1022, (int) (40.0 * std::pow(400.0, b / (double) bands) / hzPerBin));
            const int hi = juce::jlimit(lo + 1, 1023, (int) (40.0 * std::pow(400.0, (b + 1) / (double) bands) / hzPerBin));
            float peak = 0;
            for (int i = lo; i < hi; ++i) peak = std::max(peak, data[(size_t) i]);
            const float db = juce::Decibels::gainToDecibels(peak / 512.0f, -80.0f);
            const float v = juce::jlimit(0.0f, 1.0f, (db + 55.0f + b * 0.25f) / 55.0f);
            levels[b] = v > levels[b] ? v : levels[b] * 0.86f;
        }
        bass = (levels[0] + levels[1] + levels[2] + levels[3]) / 4;
        repaint();
    }

    static constexpr int bands = 48;
    Mixer& mixer;
    std::function<juce::String()> nowPlaying;
    juce::dsp::FFT fft { 11 };
    juce::Image logo;
    float levels[bands] {}, bass = 0;
    std::array<float, 1024> wave {};
};

struct VisualizerWindow : juce::DocumentWindow
{
    VisualizerWindow(Mixer& m, std::function<juce::String()> title)
        : DocumentWindow("LuisDJ Visualizer", theme::bg, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        auto* v = new Visualizer(m, std::move(title));
        v->onFullscreen = [this] { setFullScreen(! isFullScreen()); };
        v->onClose = [this] { setVisible(false); };
        setContentOwned(v, true);
        setResizable(true, false);
        centreWithSize(getWidth(), getHeight());
    }
    void closeButtonPressed() override { setVisible(false); }
    void show() { setVisible(true); toFront(true); getContentComponent()->grabKeyboardFocus(); }
};

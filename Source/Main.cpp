#include <juce_audio_utils/juce_audio_utils.h>
#include "Midi.h"
#include "Look.h"
#include "Visualizer.h"
#include "Connect.h"

namespace
{
const juce::Colour colours[] { theme::cyan, theme::pink, juce::Colour(0xff3cc45a), juce::Colour(0xfff0a020) };
}

// Grosse, durchlaufende Wellenform (Bass blau, Mitten orange, Hoehen weiss)
class WaveView : public juce::Component
{
public:
    WaveView(Mixer& m, int i) : mixer(m), deck(m.decks[(size_t) i]), index(i) { setOpaque(true); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff050609));
        const auto s = deck.snapshot();
        const int w = getWidth();
        const float mid = getHeight() * 0.5f;
        if (s.track != nullptr)
        {
            const auto& t = *s.track;
            const int total = (int) t.peaks.size();
            const double perPixel = t.sampleRate * s.speed / Track::hop / 150.0; // gleiches Tempo = gleicher Abstand
            const double centre = s.pos / Track::hop;
            for (int x = 0; x < w; ++x)
            {
                const int i = (int) std::floor(centre + (x - w / 2) * perPixel);
                if (i < 0 || i >= total) continue;
                Track::Peak p;
                for (int k = i; k < std::min(total, i + std::max(1, (int) std::ceil(perPixel))); ++k)
                {
                    const auto& q = t.peaks[(size_t) k];
                    p.low = std::max(p.low, q.low); p.mid = std::max(p.mid, q.mid); p.high = std::max(p.high, q.high);
                }
                auto bar = [&](float v, juce::Colour c)
                {
                    const float h = std::min(1.0f, v) * (mid - 2);
                    g.setColour(c);
                    g.drawVerticalLine(x, mid - h, mid + h + 1);
                };
                bar(p.low, juce::Colour(0xffd9302c));
                bar(p.mid * 0.8f, juce::Colour(0xff38c94f));
                bar(p.high * 0.6f, juce::Colour(0xff4aa8ff));
                const double sample = i * (double) Track::hop;
                if (s.loopEnd > s.loopStart && s.loopStart >= 0 && sample >= s.loopStart && sample < s.loopEnd)
                {
                    g.setColour(juce::Colours::yellow.withAlpha(0.25f));
                    g.drawVerticalLine(x, 0.0f, (float) getHeight());
                }
            }
            const double beat = s.beat;
            if (beat > 0)
            {
                const double samplesPerPixel = perPixel * Track::hop;
                double n = std::ceil((s.pos - w / 2 * samplesPerPixel - t.firstBeat) / beat);
                for (;; n += 1.0)
                {
                    const int x = (int) (w / 2 + (t.firstBeat + n * beat - s.pos) / samplesPerPixel);
                    if (x > w) break;
                    const bool bar = ((int) n % 4) == 0;
                    g.setColour(bar ? juce::Colours::white : juce::Colours::white.withAlpha(0.3f));
                    g.fillRect(x, 0, 1, bar ? 12 : 7);
                    g.fillRect(x, getHeight() - (bar ? 12 : 7), 1, bar ? 12 : 7);
                }
            }
        }
        g.setColour(juce::Colours::white);
        g.fillRect(w / 2 - 1, 0, 2, getHeight());
        g.setColour(colours[index]);
        g.drawText(juce::String(index + 1) + (mixer.leader == index ? "  MASTER" : ""), 6, 2, 100, 16, juce::Justification::topLeft);
    }

private:
    Mixer& mixer;
    Deck& deck;
    const int index;
};

// Taste, die Druecken und Loslassen meldet
struct HoldButton : juce::TextButton
{
    std::function<void()> onDown, onUp;
    void mouseDown(const juce::MouseEvent& e) override { juce::TextButton::mouseDown(e); if (onDown) onDown(); }
    void mouseUp(const juce::MouseEvent& e) override { juce::TextButton::mouseUp(e); if (onUp) onUp(); }
};

class DeckView : public juce::Component,
                 public juce::DragAndDropTarget,
                 public juce::FileDragAndDropTarget
{
public:
    std::function<void(const juce::File&)> onDropFile;
    bool isInterestedInDragSource(const SourceDetails& d) override { return d.description.isString(); }
    void itemDropped(const SourceDetails& d) override { dragOver = false; if (onDropFile) onDropFile(juce::File(d.description.toString())); }
    void itemDragEnter(const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { dragOver = false; repaint(); }
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& f, int, int) override { if (onDropFile && f.size() > 0) onDropFile(juce::File(f[0])); }

    DeckView(Mixer& m, MidiMapper& mm, int i) : mixer(m), deck(m.decks[(size_t) i]), mapper(mm), index(i)
    {
        const char* names[] { "PLAY", "CUE", "SYNC", "PFL", "LOAD", "IN", "OUT", "EXIT", "LOOP 4", "8 %", "HOT CUE" };
        for (int b = 0; b < 11; ++b)
        {
            const char* tips[] { "Start / Pause", "Cue setzen bzw. zurueck zum Cue", "Tempo und Beat angleichen",
                "Deck im Kopfhoerer vorhoeren", "Markierten Titel laden", "Loop-Anfang", "Loop-Ende", "Loop verlassen / wiederholen",
                "4-Beat-Loop an/aus", "Regelbereich des Tempos", "Belegung der 8 Pads wechseln" };
            buttons[b].setButtonText(names[b]);
            buttons[b].setTooltip(tips[b]);
            buttons[b].setWantsKeyboardFocus(false);
            addAndMakeVisible(buttons[b]);
        }
        buttons[0].onClick = [this] { mixer.togglePlay(index); };
        buttons[1].onClick = [this] { deck.cue(); };
        buttons[2].onClick = [this] { mixer.toggleSync(index); };
        buttons[3].onClick = [this] { deck.pfl = ! deck.pfl; };
        buttons[4].onClick = [this] { if (mapper.onLoad) mapper.onLoad(index); };
        buttons[5].onClick = [this] { deck.loopIn(); };
        buttons[6].onClick = [this] { deck.loopOut(); };
        buttons[7].onClick = [this] { deck.reloopOrExit(); };
        buttons[10].onClick = [this] { padMode = (padMode + 1) % 4; };
        buttons[8].onClick = [this] { deck.beatLoop(4.0); };
        buttons[9].onClick = [this] { const juce::ScopedLock sl(deck.lock);
                                      deck.tempoRange = deck.tempoRange < 0.1 ? 0.16 : deck.tempoRange < 0.2 ? 0.5 : 0.08; };
        fxType.onClick = [this] { mixer.nextFx(index, 1); };
        fxButton.onClick = [this] { mixer.toggleFx(index); };
        fxKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        fxKnob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        fxKnob.setRange(0.0, 1.0);
        fxKnob.setColour(juce::Slider::rotarySliderFillColourId, theme::pink);
        fxKnob.onValueChange = [this] { const juce::ScopedLock sl(deck.lock); deck.fx.amount = (float) fxKnob.getValue(); };
        addAndMakeVisible(fxType); addAndMakeVisible(fxButton); addAndMakeVisible(fxKnob);
        for (int h = 0; h < 8; ++h)
        {
            pads[h].setButtonText(juce::String(h + 1));
            pads[h].onDown = [this, h]
            {
                const double beats[] { -1, 1, -2, 2, -4, 4, -8, 8 };
                if (padMode == 0)      mixer.hotcue(index, h, juce::ModifierKeys::currentModifiers.isShiftDown());
                else if (padMode == 1) deck.padFxDown(h, mixer.rate);
                else if (padMode == 2) deck.jump(beats[h]);
                else                   deck.beatLoop(0.25 * (1 << h));
            };
            pads[h].onUp = [this, h] { deck.padFxUp(h, mixer.rate); };
            addAndMakeVisible(pads[h]);
        }
        const char* knobNames[] { "GAIN", "HOCH", "MITTE", "TIEF", "FILTER", "VOL", "TEMPO" };
        for (int k = 0; k < 7; ++k)
        {
            auto& s = knobs[k];
            s.setColour(juce::Slider::rotarySliderFillColourId, colours[i]);
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            s.setRange(k == 6 ? -1.0 : 0.0, 1.0);
            s.setDoubleClickReturnValue(true, k == 6 ? 0.0 : k == 5 ? 1.0 : 0.5);
            s.onValueChange = [this, k]
            {
                const juce::ScopedLock sl(deck.lock);
                const float v = (float) knobs[k].getValue();
                float* target[] { &deck.gain, &deck.hi, &deck.mid, &deck.low, &deck.filter, &deck.volume };
                if (k < 6) *target[k] = v; else deck.tempo = v;
            };
            addAndMakeVisible(s);
            labels[k].setText(knobNames[k], juce::dontSendNotification);
            labels[k].setJustificationType(juce::Justification::centred);
            labels[k].setFont(juce::FontOptions(11.0f));
            addAndMakeVisible(labels[k]);
        }
    }

    void refresh()
    {
        {
            const juce::ScopedLock sl(deck.lock);
            const double values[] { deck.gain, deck.hi, deck.mid, deck.low, deck.filter, deck.volume, deck.tempo };
            for (int k = 0; k < 7; ++k) knobs[k].setValue(values[k], juce::dontSendNotification);
            auto on = [](juce::Button& b, bool state, juce::Colour c)
            { b.setColour(juce::TextButton::buttonColourId, state ? c : theme::panelLight); };
            on(buttons[0], deck.playing, juce::Colour(0xff17a05a));
            on(buttons[2], deck.synced && deck.track != nullptr, colours[index]);
            on(fxButton, deck.fx.active, juce::Colours::deeppink);
            fxType.setButtonText(MergeFx::name(deck.fx.type));
            fxKnob.setValue(deck.fx.amount, juce::dontSendNotification);
            on(buttons[3], deck.pfl, juce::Colours::darkorange);
            on(buttons[8], deck.loopBeats > 0, juce::Colours::darkorange);
            buttons[9].setButtonText(juce::String(juce::roundToInt(deck.tempoRange * 100)) + " %");
            const char* modes[] { "HOT CUE", "PAD FX", "B.JUMP", "B.LOOP" };
            buttons[10].setButtonText(modes[padMode]);
            const char* text[4][8] { { "1", "2", "3", "4", "5", "6", "7", "8" },
                { "ROLL 1/2", "ROLL 1/4", "ROLL 1/8", "TRANS", "ECHO", "REVERB", "FLANGER", "BRAKE" },
                { "-1", "+1", "-2", "+2", "-4", "+4", "-8", "+8" },
                { "1/4", "1/2", "1", "2", "4", "8", "16", "32" } };
            for (int h = 0; h < 8; ++h)
            {
                pads[h].setButtonText(text[padMode][h]);
                const bool lit = padMode == 0 ? deck.hotcues[(size_t) h] >= 0
                               : padMode == 1 ? deck.padFxHeld == h
                               : padMode == 3 && std::abs(deck.loopBeats - 0.25 * (1 << h)) < 1.0e-6;
                on(pads[h], lit, colours[index]);
            }
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto s = deck.snapshot();
        auto box = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(theme::panel);
        g.fillRect(box);
        g.setColour(colours[index]);
        g.fillRect(box.withHeight(3.0f));
        if (dragOver) { g.setColour(juce::Colours::white); g.drawRect(box, 2.0f); }
        drawPlatter(g, s);
        auto head = getLocalBounds().reduced(10, 7).removeFromTop(20);
        g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        juce::String info = "--- BPM";
        if (s.track != nullptr)
        {
            const double rest = (s.track->audio.getNumSamples() - s.pos) / s.track->sampleRate / s.speed;
            info = s.track->key + "   " + juce::String(s.bpm, 1) + " BPM  " + juce::String(s.tempo * s.tempoRange * 100, 1)
                 + " %  -" + juce::String((int) rest / 60) + ":" + juce::String((int) rest % 60).paddedLeft('0', 2);
        }
        g.setColour(colours[index]);
        g.drawText(info, head.removeFromRight(300), juce::Justification::centredRight);
        g.setColour(theme::text);
        g.drawText("DECK " + juce::String(index + 1) + "   " + (s.track != nullptr ? s.track->name : juce::String()),
                   head, juce::Justification::centredLeft);
        if (s.track == nullptr)
        {
            g.setColour(theme::dim);
            g.drawText("Titel hierher ziehen oder LOAD druecken", overview, juce::Justification::centred);
            return;
        }
        const auto& t = *s.track;
        const int total = (int) t.peaks.size();
        for (int x = 0; x < overview.getWidth(); ++x)
        {
            const int i = x * total / std::max(1, overview.getWidth());
            if (i >= total) break;
            const float h = t.peaks[(size_t) i].all * overview.getHeight();
            g.setColour(i * (double) Track::hop < s.pos ? theme::outline : colours[index]);
            g.drawVerticalLine(overview.getX() + x, overview.getBottom() - h, (float) overview.getBottom());
        }
    }

    // Teller wie bei Serato: Markierung dreht sich mit 33 1/3 U/min, aussen der Fortschritt
    void drawPlatter(juce::Graphics& g, const DeckView_& s)
    {
        if (platter.isEmpty()) return;
        const float size = (float) juce::jmin(platter.getWidth(), platter.getHeight()) - 4.0f, r = size / 2;
        const float cx = (float) platter.getCentreX(), cy = (float) platter.getCentreY();
        g.setColour(juce::Colour(0xff050506)); g.fillEllipse(cx - r, cy - r, size, size);
        g.setColour(theme::outline); g.drawEllipse(cx - r, cy - r, size, size, 4.0f);
        juce::String bpm = "--", time = "--:--";
        if (s.track != nullptr)
        {
            const double seconds = s.pos / s.track->sampleRate;
            const float angle = (float) (seconds * juce::MathConstants<double>::twoPi * (100.0 / 3.0) / 60.0);
            juce::Path progress;
            progress.addCentredArc(cx, cy, r, r, 0, 0,
                                   (float) (s.pos / juce::jmax(1, s.track->audio.getNumSamples()) * juce::MathConstants<double>::twoPi), true);
            g.setColour(colours[index]); g.strokePath(progress, juce::PathStrokeType(4.0f));
            g.setColour(juce::Colours::white);
            g.drawLine(cx + std::sin(angle) * r * 0.66f, cy - std::cos(angle) * r * 0.66f,
                       cx + std::sin(angle) * (r - 4), cy - std::cos(angle) * (r - 4), 3.0f);
            bpm = juce::String(s.bpm, 1);
            time = juce::String((int) seconds / 60) + ":" + juce::String((int) seconds % 60).paddedLeft('0', 2);
        }
        g.setColour(theme::text);
        g.setFont(juce::FontOptions(r * 0.34f, juce::Font::bold));
        g.drawText(bpm, platter.withSizeKeepingCentre(platter.getWidth(), (int) (r * 0.4f)).translated(0, (int) (-r * 0.12f)), juce::Justification::centred);
        g.setColour(theme::dim);
        g.setFont(juce::FontOptions(r * 0.22f));
        g.drawText(time, platter.withSizeKeepingCentre(platter.getWidth(), (int) (r * 0.3f)).translated(0, (int) (r * 0.24f)), juce::Justification::centred);
        g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const juce::ScopedLock sl(deck.lock);
        if (deck.track != nullptr && overview.contains(e.getPosition()))
        {
            deck.seek((double) (e.x - overview.getX()) / overview.getWidth() * deck.track->audio.getNumSamples());
            if (deck.synced && deck.playing) mixer.align(index); // nach dem Sprung wieder im Takt
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(8);
        r.removeFromTop(22);
        const int side = juce::jmin(132, r.getHeight()); // Teller aussen: Deck links = links
        platter = index % 2 == 0 ? r.removeFromLeft(side) : r.removeFromRight(side);
        if (index % 2 == 0) r.removeFromLeft(6); else r.removeFromRight(6);
        const bool compact = getHeight() < 180; // 4-Deck-Ansicht
        auto knobRow = r.removeFromBottom(compact ? 48 : 58);
        auto padRow = r.removeFromBottom(compact ? 24 : 28);
        auto buttonRow = r.removeFromBottom(compact ? 26 : 30);
        overview = r;
        const int bw = buttonRow.getWidth() / 11, pw = padRow.getWidth() / 8, kw = knobRow.getWidth() / 10;
        for (auto& b : buttons) b.setBounds(buttonRow.removeFromLeft(bw).reduced(2));
        for (auto& p : pads) p.setBounds(padRow.removeFromLeft(pw).reduced(2));
        for (int k = 0; k < 7; ++k)
        {
            auto cell = knobRow.removeFromLeft(kw);
            labels[k].setBounds(cell.removeFromBottom(14));
            knobs[k].setBounds(cell);
        }
        fxType.setBounds(knobRow.removeFromLeft(kw).reduced(2, compact ? 10 : 14));
        fxButton.setBounds(knobRow.removeFromLeft(kw).reduced(2, compact ? 10 : 14));
        fxKnob.setBounds(knobRow);
    }

private:
    Mixer& mixer;
    Deck& deck;
    MidiMapper& mapper;
    juce::TextButton fxType, fxButton { "MERGE FX" };
    juce::Slider fxKnob;
    const int index;
    juce::TextButton buttons[11];
    HoldButton pads[8];
    int padMode = 0;
    juce::Slider knobs[7];
    juce::Label labels[7];
    juce::Rectangle<int> overview, platter;
    bool dragOver = false;
};

// Ordner-Spalte ("Crates"): Unterordner des Musikordners
struct CrateList : juce::ListBoxModel
{
    juce::Array<juce::File> folders;
    juce::ListBox box;
    std::function<void(int)> onSelect;
    ~CrateList() override { box.setModel(nullptr); }
    int getNumRows() override { return folders.size() + 1; }
    void selectedRowsChanged(int row) override { if (row >= 0 && onSelect) onSelect(row); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (selected) g.fillAll(theme::violet);
        g.setColour(theme::text);
        g.drawText(row == 0 ? juce::String("Alle Titel") : folders[row - 1].getFileName(), 10, 0, w - 14, h, juce::Justification::centredLeft);
    }
};

struct FileList : juce::ListBoxModel
{
    juce::Array<juce::File> files;
    juce::ListBox box;
    std::function<void()> onDouble, onClick;
    std::function<juce::String(const juce::File&)> info; // "BPM|Tonart|Laenge"
    FileList() { box.setModel(this); box.setRowHeight(24); }
    ~FileList() override { box.setModel(nullptr); }
    int getNumRows() override { return files.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (selected) g.fillAll(theme::violet.withAlpha(0.35f));
        else if (row % 2 == 1) g.fillAll(juce::Colours::white.withAlpha(0.025f));
        g.setColour(theme::text);
        if (juce::isPositiveAndBelow(row, files.size()))
            {
            const int extra = info ? 210 : 0;
            g.drawText(files[row].getFileNameWithoutExtension(), 10, 0, w - 16 - extra, h, juce::Justification::centredLeft);
            if (info)
            {
                const auto parts = juce::StringArray::fromTokens(info(files[row]), "|", "");
                g.setColour(theme::dim);
                for (int c = 0; c < juce::jmin(3, parts.size()); ++c)
                    g.drawText(parts[c], w - 210 + c * 70, 0, 66, h, juce::Justification::centredLeft);
            }
        }
    }
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override { return files[rows[0]].getFullPathName(); }
    void listBoxItemClicked(int, const juce::MouseEvent&) override { if (onClick) onClick(); }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { if (onDouble) onDouble(); }
    void set(juce::Array<juce::File> f) { files = f; files.sort(); box.updateContent(); box.selectRow(0); box.repaint(); }
    void move(int step) { if (! files.isEmpty()) box.selectRow(juce::jlimit(0, files.size() - 1, box.getSelectedRow() + step)); }
    juce::File selected() const { return files[box.getSelectedRow()]; }
};

// Sample-Pad: Linksklick spielt (Shift = Stopp), Rechtsklick legt das markierte Sample drauf
struct SamplePad : juce::TextButton, juce::DragAndDropTarget
{
    std::function<void(const juce::File&)> onDrop;
    bool isInterestedInDragSource(const SourceDetails& d) override { return d.description.isString(); }
    void itemDropped(const SourceDetails& d) override { if (onDrop) onDrop(juce::File(d.description.toString())); }
    std::function<void(bool)> onPad;
    void clicked(const juce::ModifierKeys& mods) override { if (onPad) onPad(mods.isPopupMenu()); }
};

class MainComponent : public juce::Component,
                      public juce::DragAndDropContainer,
                      private juce::MidiInputCallback,
                      private juce::Timer
{
public:
    MainComponent()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "LuisDJ"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
        props.setStorageParameters(o);
        formats.registerBasicFormats();

        for (int i = 0; i < 4; ++i)
        {
            views[i] = std::make_unique<DeckView>(mixer, mapper, i);
            views[i]->onDropFile = [this, i](const juce::File& f) { loadFile(f, i); };
            addChildComponent(*views[i]);
            waves[i] = std::make_unique<WaveView>(mixer, i);
            addChildComponent(*waves[i]);
        }
        mapper.onLoad = [this](int d) { loadSelected(d); };
        mapper.onBrowse = [this](int step) { (sampleFocus ? sampleList : trackList).move(step); };
        mapper.onBrowsePress = [this] { setFocusList(! sampleFocus); };
        mapper.onBack = [this] { setFocusList(false); };
        trackList.info = [this](const juce::File& f) { return trackInfo[f.getFullPathName()]; };
        crates.box.setModel(&crates);
        crates.onSelect = [this](int row) { crate = row; filterTracks(); };
        addAndMakeVisible(crates.box);
        trackList.onClick = [this] { setFocusList(false); };
        sampleList.onClick = [this] { setFocusList(true); };
        trackList.onDouble = [this]
        {
            for (int d = 0; d < (fourDecks ? 4 : 2); ++d)
                if (! mixer.decks[(size_t) d].playing) { loadSelected(d); return; }
        };
        for (int i = 0; i < 16; ++i)
        {
            samplePads[i].onPad = [this, i](bool assign)
            {
                if (assign) { if (juce::isPositiveAndBelow(sampleList.box.getSelectedRow(), sampleList.files.size())) loadSample(sampleList.selected(), i); }
                else mixer.triggerSample(i, juce::ModifierKeys::currentModifiers.isShiftDown());
            };
            samplePads[i].onDrop = [this, i](const juce::File& f) { loadSample(f, i); };
            samplePads[i].setTooltip("Klick: Start, Shift+Klick: Stopp. Sample hierher ziehen zum Belegen.");
            samplePads[i].setWantsKeyboardFocus(false);
            addAndMakeVisible(samplePads[i]);
        }
        for (auto* b : { &sampleButton, &autoSyncButton, &fxModeButton }) addAndMakeVisible(b);
        sampleButton.onClick = [this] { chooseFolder(true); };
        autoSyncButton.onClick = [this] { mixer.autoSync = ! mixer.autoSync;
                                          for (auto& d : mixer.decks) d.synced = mixer.autoSync;
                                          if (mixer.autoSync) for (int i = 0; i < 4; ++i) if (mixer.decks[(size_t) i].playing) mixer.align(i); };
        fxModeButton.onClick = [this] { mixer.fxEndStops = ! mixer.fxEndStops; };
        for (int n = 0; n < 2; ++n)
        {
            auto& u = fxBars[n];
            for (auto* b : { &u.type, &u.minus, &u.plus, &u.on }) addAndMakeVisible(b);
            u.type.onClick = [this, n] { mixer.nextBeatFx(n, juce::ModifierKeys::currentModifiers.isShiftDown() ? -1 : 1); };
            u.minus.onClick = [this, n] { mixer.changeBeat(n, -1); };
            u.plus.onClick = [this, n] { mixer.changeBeat(n, 1); };
            u.on.onClick = [this, n] { mixer.toggleBeatFx(n); };
            const char* targets[] { "Deck 1", "Deck 2", "Deck 3", "Deck 4", "Master" };
            for (int i = 0; i < 5; ++i) u.target.addItem(targets[i], i + 1);
            u.target.onChange = [this, n] { mixer.setBeatTarget(n, fxBars[n].target.getSelectedId() - 1); };
            u.level.setSliderStyle(juce::Slider::LinearHorizontal);
            u.level.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            u.level.setRange(0.0, 1.0);
            u.level.onValueChange = [this, n] { mixer.setBeatLevel(n, (float) fxBars[n].level.getValue()); };
            u.title.setText("FX " + juce::String(n + 1), juce::dontSendNotification);
            addAndMakeVisible(u.title); addAndMakeVisible(u.target); addAndMakeVisible(u.level);
        }
        addAndMakeVisible(tapButton);
        tapButton.onClick = [this]
        {
            if (juce::ModifierKeys::currentModifiers.isShiftDown()) mixer.tapAuto();
            else mixer.tapTempo(juce::Time::getMillisecondCounter());
        };
        addAndMakeVisible(trackList.box); addAndMakeVisible(sampleList.box);
        sampleVolume.setSliderStyle(juce::Slider::LinearHorizontal);
        sampleVolume.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        sampleVolume.setRange(0.0, 1.0);
        sampleVolume.setValue(0.8, juce::dontSendNotification);
        sampleVolume.onValueChange = [this] { mixer.sampleVol = (float) sampleVolume.getValue(); };
        addAndMakeVisible(sampleVolume);

        logo = juce::ImageCache::getFromMemory(BinaryData::logo_png, BinaryData::logo_pngSize);
        icon = juce::ImageCache::getFromMemory(BinaryData::icon_png, BinaryData::icon_pngSize);
        cover.image = juce::ImageCache::getFromMemory(BinaryData::cover_png, BinaryData::cover_pngSize);
        for (auto* b : { &folderButton, &deckButton, &visualButton, &helpButton, &settingsButton }) addAndMakeVisible(b);
        folderButton.onClick = [this] { chooseFolder(false); };
        deckButton.onClick = [this] { fourDecks = ! fourDecks; resized(); };
        visualButton.onClick = [this] { openVisualizer(); };
        helpButton.onClick = [this] { showHelp(); };
        settingsButton.onClick = [this] { showSettingsMenu(); };
                visualButton.setTooltip("Visualizer in eigenem Fenster oeffnen");
        deckButton.setTooltip("Zwischen 2 und 4 Decks wechseln");
        addAndMakeVisible(status);
        search.setTextToShowWhenEmpty("Titel suchen...", theme::dim);
        search.onTextChange = [this] { filterTracks(); };
        search.onEscapeKey = [this] { search.clear(); filterTracks(); grabKeyboardFocus(); };
        search.onReturnKey = [this] { setFocusList(false); grabKeyboardFocus(); };
        addAndMakeVisible(search);

        const char* n[] { "CROSSFADER", "MASTER", "KOPFH. MIX", "KOPFH. LAUT" };
        for (int i = 0; i < 4; ++i)
        {
            sliders[i].setSliderStyle(juce::Slider::LinearHorizontal);
            sliders[i].setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            sliders[i].setRange(0.0, 1.0);
            sliderLabels[i].setText(n[i], juce::dontSendNotification);
            sliderLabels[i].setFont(juce::FontOptions(11.0f));
            addAndMakeVisible(sliders[i]); addAndMakeVisible(sliderLabels[i]);
        }
        sliders[0].onValueChange = [this] { mixer.crossfader = (float) sliders[0].getValue(); };
        sliders[1].onValueChange = [this] { mixer.master = (float) sliders[1].getValue(); };
        sliders[2].onValueChange = [this] { mixer.headMix = (float) sliders[2].getValue(); };
        sliders[3].onValueChange = [this] { mixer.headVol = (float) sliders[3].getValue(); };

        auto* settings = props.getUserSettings();
        loadLearned();
        for (auto& line : juce::StringArray::fromLines(settings->getValue("trackInfo")))
            if (line.containsChar('\t')) trackInfo.set(line.upToFirstOccurrenceOf("\t", false, false), line.fromFirstOccurrenceOf("\t", false, false));
        scanFolder(juce::File(settings->getValue("folder",
                   juce::File::getSpecialLocation(juce::File::userMusicDirectory).getFullPathName())));
        if (settings->containsKey("samples")) scanSamples(juce::File(settings->getValue("samples")));
        setFocusList(false);

        const auto saved = settings->getXmlValue("pcAudio");
        devices.initialise(0, 4, saved.get(), true);
        if (saved == nullptr) usePcOutput();
        devices.addAudioCallback(&mixer);
        for (auto* c : getChildren())
            if (auto* b = dynamic_cast<juce::Button*>(c)) b->setWantsKeyboardFocus(false);
        setWantsKeyboardFocus(true);
        addAndMakeVisible(cover); // Startbild liegt ueber allem und verschwindet von selbst
        addChildComponent(connectAnimation);
        setSize(1400, 900);
        startTimerHz(30);
    }

    ~MainComponent() override
    {
        stopTimer();
        for (auto& in : inputs) in->stop();
        devices.removeAudioCallback(&mixer);
        if (auto xml = devices.createStateXml()) props.getUserSettings()->setValue("pcAudio", xml.get());
        pool.removeAllJobs(true, 10000);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::bg);
        g.drawImage(icon, { 8, 8, 34, 34 });
        g.drawImage(logo, { 46, 9, 150, 32 }, juce::RectanglePlacement::xLeft);
        g.setColour(theme::outline);
        g.fillRect(0, 48, getWidth(), 1);
    }

    void resized() override
    {
        cover.setBounds(getLocalBounds());
        connectAnimation.setBounds(getLocalBounds());
        auto r = getLocalBounds().reduced(8);
        auto top = r.removeFromTop(46).removeFromTop(34);
        top.removeFromLeft(200);
        autoSyncButton.setBounds(top.removeFromLeft(130).reduced(3, 1));
        deckButton.setBounds(top.removeFromLeft(90).reduced(3, 1));
        fxModeButton.setBounds(top.removeFromLeft(170).reduced(3, 1));
        visualButton.setBounds(top.removeFromLeft(130).reduced(3, 1));
        settingsButton.setBounds(top.removeFromRight(130).reduced(3, 1));
        helpButton.setBounds(top.removeFromRight(80).reduced(3, 1));
        status.setBounds(top.reduced(8, 0));

        const int decks = fourDecks ? 4 : 2, rows = fourDecks ? 2 : 1;
        const int waveHeight = fourDecks ? 40 : 70;
        for (int i = 0; i < 4; ++i)
        {
            views[i]->setVisible(i < decks);
            waves[i]->setVisible(i < decks);
            if (i < decks) waves[i]->setBounds(r.removeFromTop(waveHeight).withTrimmedBottom(2));
        }
        const int deckHeight = fourDecks ? 166 : 194;
        auto deckArea = r.removeFromTop(deckHeight * rows);
        for (int i = 0; i < 4; ++i)
            views[i]->setBounds(deckArea.getX() + (i % 2) * deckArea.getWidth() / 2,
                                deckArea.getY() + (i / 2) * deckHeight, deckArea.getWidth() / 2 - 3, deckHeight - 3);
        auto mix = r.removeFromTop(28);
        for (int i = 0; i < 4; ++i)
        {
            auto cell = mix.removeFromLeft(getWidth() / 4 - 4);
            sliderLabels[i].setBounds(cell.removeFromLeft(90));
            sliders[i].setBounds(cell);
        }
        auto bar = r.removeFromTop(30);
        tapButton.setBounds(bar.removeFromRight(110).reduced(2));
        const int half = bar.getWidth() / 2;
        for (int n = 0; n < 2; ++n)
        {
            auto& u = fxBars[n];
            auto area = bar.removeFromLeft(half).withTrimmedRight(12);
            u.title.setBounds(area.removeFromLeft(44));
            u.type.setBounds(area.removeFromLeft(110).reduced(2));
            u.target.setBounds(area.removeFromLeft(96).reduced(2));
            u.minus.setBounds(area.removeFromLeft(30).reduced(2));
            u.plus.setBounds(area.removeFromLeft(90).reduced(2));
            u.on.setBounds(area.removeFromLeft(60).reduced(2));
            u.level.setBounds(area);
        }
        for (int row = 0; row < 2; ++row)
        {
            auto line = r.removeFromTop(28);
            const int w = line.getWidth() / 8;
            for (int i = 0; i < 8; ++i) samplePads[row * 8 + i].setBounds(line.removeFromLeft(w).reduced(2));
        }
        auto header = r.removeFromTop(30);
        auto left = header.removeFromLeft(getWidth() * 3 / 5);
        folderButton.setBounds(left.removeFromLeft(130).reduced(2));
        search.setBounds(left.reduced(4, 3));
        sampleButton.setBounds(header.removeFromLeft(140).reduced(2));
        sampleVolume.setBounds(header);
        auto library = r.removeFromLeft(getWidth() * 3 / 5);
        crates.box.setBounds(library.removeFromLeft(150).reduced(2));
        trackList.box.setBounds(library.reduced(2));
        sampleList.box.setBounds(r.reduced(2));
    }

    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::spaceKey)  { mixer.togglePlay(0); return true; }
        if (k == juce::KeyPress::returnKey) { mixer.togglePlay(1); return true; }
        return false;
    }

    void loadFile(const juce::File& file, int d)
    {
        if (mixer.decks[(size_t) d].playing)
        {
            status.setText("Deck " + juce::String(d + 1) + " laeuft - erst stoppen", juce::dontSendNotification);
            return;
        }
        if (d > 1 && ! fourDecks) { fourDecks = true; resized(); }
        status.setText("Lade " + file.getFileName() + " ...", juce::dontSendNotification);
        juce::Component::SafePointer<MainComponent> safe(this);
        pool.addJob([this, safe, file, d]
        {
            std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
            Track::Ptr t;
            // Grenze: 30 Minuten, damit der Arbeitsspeicher reicht
            if (reader != nullptr && reader->lengthInSamples > 0 && reader->lengthInSamples < (juce::int64) (reader->sampleRate * 1800))
            {
                t = new Track();
                t->name = file.getFileNameWithoutExtension();
                t->sampleRate = reader->sampleRate;
                t->audio.setSize(2, (int) reader->lengthInSamples);
                reader->read(&t->audio, 0, (int) reader->lengthInSamples, 0, true, true);
                t->analyse();
            }
            juce::MessageManager::callAsync([safe, t, d, file]
            {
                if (safe == nullptr) return;
                if (t == nullptr) { safe->status.setText("Datei kann nicht geladen werden", juce::dontSendNotification); return; }
                if (safe->mixer.decks[(size_t) d].playing) return;
                safe->mixer.decks[(size_t) d].load(t);
                safe->remember(file, *t);
                safe->mixer.decks[(size_t) d].synced = safe->mixer.autoSync;
                safe->status.setText("Geladen: " + t->name, juce::dontSendNotification);
            });
        });
    }

private:
    struct Cover : juce::Component
    {
        juce::Image image;
        int age = 0;
        void paint(juce::Graphics& g) override
        {
            g.fillAll(theme::bg);
            g.drawImage(image, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
        }
        void mouseDown(const juce::MouseEvent&) override { setVisible(false); }
    };
    void openVisualizer()
    {
        if (visualizer == nullptr)
            visualizer = std::make_unique<VisualizerWindow>(mixer, [this]
            {
                mixer.chooseLeader();
                if (mixer.leader < 0) return juce::String();
                const auto s = mixer.decks[(size_t) mixer.leader].snapshot();
                return s.track != nullptr ? s.track->name + "   |   " + juce::String(s.bpm, 1) + " BPM" : juce::String();
            });
        visualizer->show();
    }
    void showHelp()
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::NoIcon, "So geht's",
            "1. MUSIKORDNER waehlen (unten links).\n"
            "2. Titel auf ein Deck ziehen, oder markieren und LOAD druecken.\n"
            "3. PLAY. Mit AUTO SYNC passen Tempo und Beat von selbst.\n"
            "4. SAMPLE-ORDNER waehlen, dann liegen die Samples auf den Pads.\n"
            "5. VISUALIZER: Klick = Stil wechseln, F = Vollbild, Esc = zu.\n\n"
            "Tastatur: Leertaste = Deck 1, Enter = Deck 2\n"
            "Doppelklick auf einen Regler = Mittelstellung");
    }
    void showSettingsMenu()
    {
        juce::PopupMenu menu, learn;
        const auto names = MidiMapper::actionNames();
        for (int d = 0; d < 4; ++d)
        {
            juce::PopupMenu sub;
            for (int a = 0; a < names.size(); ++a) sub.addItem(100 + d * 100 + a, names[a]);
            learn.addSubMenu("Deck " + juce::String(d + 1), sub);
        }
        menu.addItem(1, "Audio-Ausgabe...");
        menu.addSubMenu("MIDI lernen", learn);
        menu.addItem(2, "Eigene MIDI-Belegung loeschen");
        menu.addItem(3, "Anstecken-Animation ansehen");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(settingsButton), [this](int id)
        {
            if (id == 1) showAudioSettings();
            else if (id == 2) { mapper.learned.clear(); saveLearned(); status.setText("Eigene Belegung geloescht", juce::dontSendNotification); }
            else if (id == 3) connectAnimation.show("DDJ-FLX6", true);
            else if (id >= 100)
            {
                learning = true; learnDeck = id / 100 - 1; learnAction = id % 100;
                status.setText("Jetzt Taste oder Regler am Controller bewegen...", juce::dontSendNotification);
            }
        });
    }
    // BPM, Tonart und Laenge merken, damit sie in der Liste stehen
    void remember(const juce::File& file, const Track& t)
    {
        const int sec = (int) (t.audio.getNumSamples() / t.sampleRate);
        trackInfo.set(file.getFullPathName(), juce::String(t.bpm, 1) + "|" + t.key.fromLastOccurrenceOf(" ", false, false) + "|"
                      + juce::String(sec / 60) + ":" + juce::String(sec % 60).paddedLeft('0', 2));
        juce::StringArray lines;
        for (juce::HashMap<juce::String, juce::String>::Iterator it(trackInfo); it.next();) lines.add(it.getKey() + "\t" + it.getValue());
        props.getUserSettings()->setValue("trackInfo", lines.joinIntoString("\n"));
        trackList.box.repaint();
    }
    void filterTracks()
    {
        juce::Array<juce::File> hits;
        for (auto& f : allTracks)
            if ((crate <= 0 || f.isAChildOf(crates.folders[crate - 1]))
                && (search.isEmpty() || f.getFileName().containsIgnoreCase(search.getText()))) hits.add(f);
        trackList.set(hits);
        setFocusList(false);
    }
    void setFocusList(bool samples)
    {
        sampleFocus = samples;
        trackList.box.setColour(juce::ListBox::outlineColourId, samples ? juce::Colours::transparentBlack : juce::Colours::deepskyblue);
        sampleList.box.setColour(juce::ListBox::outlineColourId, samples ? juce::Colours::deepskyblue : juce::Colours::transparentBlack);
        trackList.box.setOutlineThickness(1); sampleList.box.setOutlineThickness(1);
        trackList.box.repaint(); sampleList.box.repaint();
    }
    void loadSelected(int d)
    {
        auto& l = sampleFocus ? sampleList : trackList;
        if (juce::isPositiveAndBelow(l.box.getSelectedRow(), l.files.size())) loadFile(l.selected(), d);
    }
    void chooseFolder(bool samples)
    {
        chooser = std::make_unique<juce::FileChooser>(samples ? "Sample-Ordner waehlen" : "Musikordner waehlen");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [this, samples](const juce::FileChooser& c)
                             {
                                 if (! c.getResult().isDirectory()) return;
                                 if (samples) scanSamples(c.getResult()); else scanFolder(c.getResult());
                             });
    }
    juce::Array<juce::File> audioFiles(const juce::File& dir)
    {
        return dir.findChildFiles(juce::File::findFiles, true, formats.getWildcardForAllFormats());
    }
    void scanFolder(const juce::File& dir)
    {
        allTracks = audioFiles(dir);
        crates.folders = dir.findChildFiles(juce::File::findDirectories, false);
        crates.folders.sort();
        crate = 0;
        crates.box.updateContent(); crates.box.selectRow(0); crates.box.repaint();
        search.clear();
        trackList.set(allTracks);
        props.getUserSettings()->setValue("folder", dir.getFullPathName());
        status.setText(juce::String(allTracks.size()) + " Titel", juce::dontSendNotification);
    }
    void scanSamples(const juce::File& dir)
    {
        sampleList.set(audioFiles(dir));
        props.getUserSettings()->setValue("samples", dir.getFullPathName());
        for (int i = 0; i < 16; ++i)
        {
            mixer.setSample(i, nullptr);
            sampleNames[i].clear();
            if (i < sampleList.files.size()) loadSample(sampleList.files[i], i);
        }
    }
    void loadSample(const juce::File& file, int slot)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        // Samples: hoechstens 60 Sekunden
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > (juce::int64) (reader->sampleRate * 60))
        {
            status.setText("Sample nicht ladbar (max. 60 s): " + file.getFileName(), juce::dontSendNotification);
            return;
        }
        Track::Ptr t = new Track();
        t->sampleRate = reader->sampleRate;
        t->audio.setSize(2, (int) reader->lengthInSamples);
        reader->read(&t->audio, 0, (int) reader->lengthInSamples, 0, true, true);
        mixer.setSample(slot, t);
        sampleNames[slot] = file.getFileNameWithoutExtension();
    }
    // Ton ueber den PC: nie automatisch die Soundkarte des Controllers nehmen
    void usePcOutput()
    {
        auto isController = [](const juce::String& n) { return n.containsIgnoreCase("DDJ") || n.containsIgnoreCase("FLX"); };
        auto* device = devices.getCurrentAudioDevice();
        if (device != nullptr && ! isController(device->getName())) return;
        for (auto* type : devices.getAvailableDeviceTypes())
        {
            if (type->getTypeName() == "ASIO") continue;
            type->scanForDevices();
            for (const auto& name : type->getDeviceNames(false))
                if (! isController(name))
                {
                    devices.setCurrentAudioDeviceType(type->getTypeName(), true);
                    auto setup = devices.getAudioDeviceSetup();
                    setup.outputDeviceName = name;
                    devices.setAudioDeviceSetup(setup, true);
                    return;
                }
        }
    }
    void showAudioSettings()
    {
        auto* sel = new juce::AudioDeviceSelectorComponent(devices, 0, 0, 2, 4, false, false, false, false);
        sel->setSize(500, 450);
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned(sel);
        o.dialogTitle = "Audio-Ausgabe";
        o.launchAsync();
    }

    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override
    {
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::MessageManager::callAsync([safe, m] { if (safe != nullptr) safe->midiOnMessageThread(m); });
    }
    void midiOnMessageThread(const juce::MidiMessage& m)
    {
        if (m.getRawDataSize() < 3) return;
        const int st = m.getRawData()[0], d1 = m.getRawData()[1];
        if (learning)
        {
            if (m.isNoteOff()) return;
            mapper.learned[MidiMapper::keyOf(st, d1)] = { learnAction, learnDeck };
            learning = false;
            saveLearned();
            status.setText("Gelernt: " + juce::String::toHexString(st) + " " + juce::String::toHexString(d1), juce::dontSendNotification);
            return;
        }
        mapper.handle(m);
    }
    void saveLearned()
    {
        juce::StringArray parts;
        for (auto& [key, v] : mapper.learned) parts.add(juce::String(key) + ":" + juce::String(v.first) + ":" + juce::String(v.second));
        props.getUserSettings()->setValue("midi", parts.joinIntoString(";"));
    }
    void loadLearned()
    {
        for (auto& p : juce::StringArray::fromTokens(props.getUserSettings()->getValue("midi"), ";", ""))
        {
            auto f = juce::StringArray::fromTokens(p, ":", "");
            if (f.size() == 3 && juce::isPositiveAndBelow(f[2].getIntValue(), 4))
                mapper.learned[f[0].getIntValue()] = { f[1].getIntValue(), f[2].getIntValue() };
        }
    }

    // Controller automatisch verbinden, auch wenn er spaeter eingesteckt wird
    void scanMidi()
    {
        auto matches = [](const juce::String& n) { return n.containsIgnoreCase("DDJ"); };
        juce::String ids;
        for (auto& d : juce::MidiInput::getAvailableDevices()) if (matches(d.name)) ids << d.identifier;
        if (ids == midiIds) return;
        midiIds = ids;
        inputs.clear(); outputs.clear();
        juce::StringArray names;
        for (auto& d : juce::MidiInput::getAvailableDevices())
            if (matches(d.name))
                if (auto in = juce::MidiInput::openDevice(d.identifier, this))
                {
                    in->start(); inputs.push_back(std::move(in)); names.add(d.name);
                    if (d.name.contains("200")) mapper.ticksPerRev = 128.0;
                    else { mapper.ticksPerRev = 720.0; fourDecks = true; resized(); }
                }
        for (auto& d : juce::MidiOutput::getAvailableDevices())
            if (matches(d.name))
                if (auto out = juce::MidiOutput::openDevice(d.identifier)) outputs.push_back(std::move(out));
        for (auto& l : leds) l = -1;
        if (! names.isEmpty())
        {
            cover.setVisible(false);
            const bool small = names[0].contains("200");
            connectAnimation.show(small ? "DDJ-200" : names[0].contains("FLX6") ? "DDJ-FLX6" : names[0], ! small);
        }
        status.setText(names.isEmpty() ? "Kein DDJ gefunden" : "Verbunden: " + names.joinIntoString(", "), juce::dontSendNotification);
    }
    void sendLed(int slot, int channel, int note, bool on)
    {
        if (leds[slot] == (on ? 1 : 0)) return;
        leds[slot] = on ? 1 : 0;
        for (auto& o : outputs)
            o->sendMessageNow(juce::MidiMessage(0x90 + channel, note, on ? 127 : 0));
    }

    void sendCc(int slot, int status, int cc, int value)
    {
        if (leds[slot] == value) return;
        leds[slot] = value;
        for (auto& o : outputs) o->sendMessageNow(juce::MidiMessage(status, cc, value));
    }

    void timerCallback() override
    {
        {
            const juce::ScopedLock sl(mixer.beatLock);
            for (int n = 0; n < 2; ++n)
            {
                auto& u = fxBars[n];
                const auto& unit = mixer.units[n];
                u.type.setButtonText(MergeFx::name(unit.fx.type));
                u.plus.setButtonText(Mixer::fractionName(unit.index) + " Beat >");
                u.on.setButtonText(unit.fx.active ? "AN" : "AUS");
                u.on.setColour(juce::TextButton::buttonColourId, unit.fx.active ? theme::pink : theme::panelLight);
                u.target.setSelectedId(unit.target + 1, juce::dontSendNotification);
                u.level.setValue(unit.level, juce::dontSendNotification);
                sendLed(98 + n, 4 + n, 0x47, unit.fx.active);
            }
            tapButton.setButtonText(mixer.tapBpm > 0 ? "TAP " + juce::String(mixer.tapBpm, 1) : juce::String("TAP (AUTO)"));
        }
        if (ticks++ % 60 == 0) scanMidi();
        mixer.updateSync();
        if (cover.isVisible() && ++cover.age > 60) cover.setVisible(false);
        const double values[] { mixer.crossfader, mixer.master, mixer.headMix, mixer.headVol };
        for (int i = 0; i < 4; ++i) sliders[i].setValue(values[i], juce::dontSendNotification);
        autoSyncButton.setButtonText(mixer.autoSync ? "AUTO SYNC: AN" : "AUTO SYNC: AUS");
        autoSyncButton.setColour(juce::TextButton::buttonColourId, mixer.autoSync ? juce::Colour(0xff17a05a) : theme::panelLight);
        fxModeButton.setButtonText(mixer.fxEndStops ? "FX aus: Titel ENDET" : "FX aus: laeuft WEITER");

        for (int d = 0; d < 4; ++d)
        {
            auto& deck = mixer.decks[(size_t) d];
            const int base = d * 24;
            sendLed(base + 0, d, 0x0B, deck.playing);
            sendLed(base + 1, d, 0x0C, deck.track != nullptr);
            sendLed(base + 2, d, 0x54, deck.pfl);
            sendLed(base + 3, d, 0x58, deck.synced);
            sendCc(base + 4, 0xB0 + d, 0x02, juce::jlimit(0, 127, (int) (deck.level * deck.volume * 127)));
            const bool looping = deck.loopEnd > deck.loopStart && deck.loopStart >= 0;
            sendLed(base + 21, d, 0x10, looping);
            sendLed(base + 22, d, 0x11, looping);
            for (int h = 0; h < 8; ++h) // Licht fuer Pad FX, Beat Jump und Beat Loop
            {
                sendLed(100 + d * 24 + h, 7 + d * 2, 0x10 + h, deck.padFxHeld == h);
                sendLed(100 + d * 24 + 8 + h, 7 + d * 2, 0x20 + h, deck.track != nullptr);
                sendLed(100 + d * 24 + 16 + h, 7 + d * 2, 0x60 + h, std::abs(deck.loopBeats - 0.25 * (1 << h)) < 1.0e-6);
            }
            for (int h = 0; h < 8; ++h)
            {
                sendLed(base + 5 + h, 7 + d * 2, h, deck.hotcues[(size_t) h] >= 0);
                const int slot = (d % 2) * 4 + h % 4 + (h / 4) * 8;
                sendLed(base + 13 + h, 7 + d * 2, 0x30 + h, sampleNames[slot].isNotEmpty());
            }
        }
        for (int side = 0; side < 2; ++side) // Merge-FX-Licht: blinkt, wenn der Effekt laeuft
        {
            const bool on = mixer.decks[(size_t) mapper.sideDeck[side]].fx.active;
            sendCc(96 + side, 0xB4 + side, 0x10, ! on || (ticks / 8) % 2 == 0 ? 127 : 0);
        }
        for (int i = 0; i < 16; ++i)
        {
            samplePads[i].setButtonText(juce::String(i + 1) + "  " + (sampleNames[i].isEmpty() ? "-" : sampleNames[i]));
            bool playing;
            { const juce::ScopedLock sl(mixer.sampleLock); playing = mixer.samples[(size_t) i].playing; }
            samplePads[i].setColour(juce::TextButton::buttonColourId, playing ? theme::violet : theme::panelLight);
        }
        for (int i = 0; i < 4; ++i)
            if (views[i]->isVisible()) { views[i]->refresh(); waves[i]->repaint(); }
    }

    Mixer mixer;
    MidiMapper mapper { mixer };
    juce::AudioFormatManager formats;
    juce::AudioDeviceManager devices;
    juce::ApplicationProperties props;
    std::unique_ptr<DeckView> views[4];
    std::unique_ptr<WaveView> waves[4];
    FileList trackList, sampleList;
    SamplePad samplePads[16];
    juce::String sampleNames[16];
    juce::TextButton sampleButton { "Sample-Ordner" }, autoSyncButton, fxModeButton;
    struct FxBar { juce::Label title; juce::TextButton type, minus { "<" }, plus, on; juce::ComboBox target; juce::Slider level; };
    FxBar fxBars[2];
    juce::TextButton tapButton;
    juce::Slider sampleVolume;
    bool sampleFocus = false;
    juce::TextButton folderButton { "Musikordner" }, deckButton { "2 / 4 Decks" }, visualButton { "VISUALIZER" },
                     helpButton { "Hilfe" }, settingsButton { "Einstellungen" };
    juce::TextEditor search;
    juce::Array<juce::File> allTracks;
    juce::Image logo, icon;
    Cover cover;
    ConnectAnimation connectAnimation;
    CrateList crates;
    juce::HashMap<juce::String, juce::String> trackInfo;
    int crate = 0;
    std::unique_ptr<VisualizerWindow> visualizer;
    juce::TooltipWindow tooltips { this, 700 };
    int learnAction = 0, learnDeck = 0;
    juce::Label status, sliderLabels[4];
    juce::Slider sliders[4];
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    std::vector<std::unique_ptr<juce::MidiOutput>> outputs;
    juce::String midiIds { "?" };
    int leds[200] {};
    int ticks = 0;
    bool fourDecks = false, learning = false;
    juce::ThreadPool pool { 2 };
};

// Ist das Fenster kleiner als die Oberflaeche braucht (z.B. Laptop mit 150 % Skalierung), wird sie verkleinert
struct Scaler : juce::Component
{
    MainComponent main;
    Scaler() { addAndMakeVisible(main); setSize(1400, 900); }
    void resized() override
    {
        const float s = juce::jmin(1.0f, getWidth() / 1360.0f, getHeight() / 860.0f);
        main.setTransform(juce::AffineTransform::scale(s));
        main.setBounds(0, 0, juce::roundToInt(getWidth() / s), juce::roundToInt(getHeight() / s));
    }
};

class LuisDJ : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "LuisDJ"; }
    const juce::String getApplicationVersion() override { return "1.1.0"; }
    void initialise(const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        window = std::make_unique<Window>();
    }
    void shutdown() override
    {
        window = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

private:
    struct Window : juce::DocumentWindow
    {
        Window() : DocumentWindow("LuisDJ", juce::Colours::black, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar(true);
            setContentOwned(new Scaler(), true);
            setResizable(true, false);
            setResizeLimits(900, 580, 8000, 5000);
            setIcon(juce::ImageCache::getFromMemory(BinaryData::icon_png, BinaryData::icon_pngSize));
            if (auto* screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            {
                const auto a = screen->userBounds.reduced(20);
                centreWithSize(juce::jmin(getWidth(), (int) a.getWidth()), juce::jmin(getHeight(), (int) a.getHeight()));
            }
            setVisible(true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    LuisLook look;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION(LuisDJ)

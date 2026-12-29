#pragma once
#include "Engine.h"
#include <map>

// Uebersetzt MIDI von DDJ-FLX6 / DDJ-200 in Aktionen.
// DDJ-200: Werte aus dem Mixxx-Mapping.
// DDJ-FLX6: Werte aus github.com/jrasko/DDJ-FLX6-Mixxx-mapping (am Geraet gemessen).
struct MidiMapper
{
    enum Action { Play, Cue, Sync, Pfl, Volume, Gain, High, Mid, Low, Filter, Tempo,
                  Crossfader, HeadMix, Load, LoopIn, LoopOut, LoopExit, FxTap, FxAuto, numActions };

    static juce::StringArray actionNames()
    {
        return { "Play", "Cue", "Sync", "Kopfhoerer", "Volume", "Gain", "EQ Hoch", "EQ Mitte", "EQ Tief",
                 "Filter", "Tempo", "Crossfader", "Kopfhoerer-Mix", "Laden", "Loop In", "Loop Out", "Loop Ende", "Beat FX Tap", "Beat FX Auto" };
    }

    Mixer& mixer;
    std::function<void(int)> onLoad;       // Deck
    std::function<void(int)> onBrowse;     // Schritte in der Liste
    std::function<void()> onBrowsePress, onBack;
    int sideDeck[2] { 0, 1 };              // welches Deck die linke/rechte Seite steuert
    std::map<int, std::pair<int, int>> learned; // key -> (Aktion, Deck)
    int msb[16][128] {};
    juce::uint32 inTime[4] {}, holdMs = 500;
    double inPos[4] {};
    bool shift[4] {};
    double ticksPerRev = 720.0;            // DDJ-200: 128

    explicit MidiMapper(Mixer& m) : mixer(m) {}

    static int keyOf(int status, int data1) { return (status << 8) | data1; }

    void apply(int action, int d, float v, bool pressed)
    {
        auto& deck = mixer.decks[(size_t) d];
        const bool button = action <= Pfl || action >= Load;
        if (button && ! pressed) return;
        if (action == Play) { mixer.togglePlay(d); return; }
        if (action == Sync) { mixer.toggleSync(d); return; }
        // ohne Deck-Sperre, sonst koennten sich Audio- und Oberflaechen-Thread blockieren
        if (action == FxTap) { mixer.tapTempo(juce::Time::getMillisecondCounter()); return; }
        if (action == FxAuto) { mixer.tapAuto(); return; }
        const juce::ScopedLock sl(deck.lock);
        switch (action)
        {
            case Cue:        deck.cue(); break;
            case Pfl:        deck.pfl = ! deck.pfl; break;
            case Volume:     deck.volume = v; break;
            case Gain:       deck.gain = v; break;
            case High:       deck.hi = v; break;
            case Mid:        deck.mid = v; break;
            case Low:        deck.low = v; break;
            case Filter:     deck.filter = v; break;
            case Tempo:      deck.tempo = 1.0 - 2.0 * v; break; // wie in Mixxx
            case Crossfader: mixer.crossfader = v; break;
            case HeadMix:    mixer.headMix = v; break;
            case Load:       if (onLoad) onLoad(d); break;
            case LoopIn:     deck.loopIn(); break;
            case LoopOut:    deck.loopOut(); break;
            case LoopExit:   deck.loopExit(); break;
            default: break;
        }
    }
    void handle(const juce::MidiMessage& m)
    {
        if (m.getRawDataSize() < 3) return;
        const int status = m.getRawData()[0], data1 = m.getRawData()[1], data2 = m.getRawData()[2];
        const int type = status & 0xf0, ch = status & 0x0f;
        const bool pressed = type == 0x90 && data2 > 0;

        if (auto it = learned.find(keyOf(status, data1)); it != learned.end())
        {
            apply(it->second.first, it->second.second, data2 / 127.0f, pressed);
            return;
        }
        if (type == 0xB0) controlChange(ch, data1, data2);
        else if (type == 0x90 || type == 0x80) note(ch, data1, pressed);
    }

    void controlChange(int ch, int cc, int value)
    {
        // Jogwheel und Browse-Regler sind relativ
        if (ch < 4 && (cc == 0x21 || cc == 0x22 || cc == 0x23 || cc == 0x29))
        {
            auto& d = mixer.decks[(size_t) ch];
            const int ticks = value - 64;
            if (shift[ch] && ticksPerRev < 200) { if (onBrowse) onBrowse(ticks > 0 ? 1 : -1); return; }
            const juce::ScopedLock sl(d.lock);
            if (d.track == nullptr) return;
            const double perTick = d.track->sampleRate * 1.8 / ticksPerRev; // 33 1/3 U/min
            if (cc == 0x29)        d.seek(d.pos + ticks * perTick * 20.0);
            else if (d.scratching) d.scratchTarget += ticks * perTick;
            else                   d.bend = juce::jlimit(-0.3, 0.3, d.bend + ticks * 0.004);
            return;
        }
        if (ch == 6 && (cc == 0x40 || cc == 0x64)) { if (onBrowse) onBrowse(value < 64 ? value : value - 128); return; }
        if ((ch == 4 || ch == 5) && (cc == 0x02 || cc == 0x04 || cc == 0x06)) // Beat FX LEVEL/DEPTH
        {
            mixer.setBeatLevel(ch - 4, value / 127.0f);
            return;
        }
        if ((ch == 4 || ch == 5) && (cc == 0x08 || cc == 0x28)) // Merge-FX-Regler
        {
            mixer.turnFx(sideDeck[ch - 4], (value < 64 ? value : value - 128) * 0.03f);
            return;
        }

        // 14-Bit-Regler: MSB auf cc, LSB auf cc + 32
        if (cc < 32) msb[ch][cc] = value;
        const int base = cc >= 32 && cc < 64 ? cc - 32 : cc;
        if (base >= 32) return;
        const float v = cc >= 32 ? (float) ((msb[ch][base] << 7) + value) / 16383.0f : value / 127.0f;

        if (ch < 4)
        {
            const int a = base == 0x13 ? Volume : base == 0x04 ? Gain : base == 0x07 ? High
                        : base == 0x0B ? Mid : base == 0x0F ? Low : base == 0x00 ? Tempo : -1;
            if (a >= 0) apply(a, ch, v, false);
        }
        else if (ch == 6)
        {
            if (base == 0x1F)                 apply(Crossfader, 0, v, false);
            else if (base == 0x0C)            apply(HeadMix, 0, v, false);
            else if (base == 0x08)            mixer.master = v;
            else if (base == 0x0D)            mixer.headVol = v;
            else if (base >= 0x17 && base <= 0x1A) apply(Filter, base - 0x17, v, false);
        }
    }

    void note(int ch, int n, bool pressed)
    {
        if (ch < 4)
        {
            auto& d = mixer.decks[(size_t) ch];
            if (n == 0x3F) { shift[ch] = pressed; return; }
            if (n == 0x3C) { if (pressed) sideDeck[ch % 2] = ch; return; }
            if (n == 0x36 || n == 0x67) // Jog beruehrt
            {
                const juce::ScopedLock sl(d.lock);
                d.scratching = pressed && d.track != nullptr;
                d.scratchTarget = d.pos;
                return;
            }
            if (n == 0x10) // IN, lang gehalten = 4-Beat-Loop
            {
                const auto now = juce::Time::getMillisecondCounter();
                if (pressed) { d.loopIn(); inTime[ch] = now; inPos[ch] = d.pos; }
                else if (inTime[ch] != 0 && now - inTime[ch] >= holdMs) d.autoLoop(inPos[ch], 4.0);
                if (! pressed) inTime[ch] = 0;
                return;
            }
            if (! pressed) return;
            if (n == 0x60 && ticksPerRev > 200) { d.cycleTempoRange(); return; }
            if (n == 0x0B) apply(Play, ch, 1, true);
            else if (n == 0x0C) apply(Cue, ch, 1, true);
            else if (n == 0x48) { const juce::ScopedLock sl(d.lock); d.playing = false; d.seek(0); }
            else if (n == 0x58) apply(Sync, ch, 1, true);
            else if (n == 0x54) apply(Pfl, ch, 1, true);
            else if (n == 0x68 && ticksPerRev < 200) apply(Load, ch, 1, true); // DDJ-200: Shift + Kopfhoerer
            else if (n == 0x11) d.loopOut();
            else if (n == 0x4D) d.reloopOrExit();
            else if (n == 0x51) d.resizeLoop(0.5);
            else if (n == 0x53) d.resizeLoop(2.0);
            else if (n == 0x5C) { mixer.leader = ch; d.synced = false; }
        }
        else if (ch >= 7 && ch <= 14 && n >= 0x10 && n < 0x18) // Pad FX (halten)
        {
            auto& d = mixer.decks[(size_t) ((ch - 7) / 2)];
            if (pressed) d.padFxDown(n - 0x10, mixer.rate);
            else d.padFxUp(n - 0x10, mixer.rate);
        }
        else if ((ch == 4 || ch == 5) && n == 0x43) mixer.release(ch - 4, pressed); // Release FX (halten)
        else if (! pressed) return;
        else if ((ch == 4 || ch == 5) && n == 0x47) mixer.toggleBeatFx(ch - 4);
        else if ((ch == 4 || ch == 5) && n == 0x63) mixer.nextBeatFx(ch - 4, 1);
        else if ((ch == 4 || ch == 5) && n == 0x64) mixer.nextBeatFx(ch - 4, -1);
        else if ((ch == 4 || ch == 5) && n == 0x06) mixer.changeBeat(ch - 4, -1);
        else if ((ch == 4 || ch == 5) && n == 0x07) mixer.changeBeat(ch - 4, 1);
        else if ((ch == 4 || ch == 5) && (n == 0x10 || n == 0x11)) mixer.setBeatTarget(ch - 4, n - 0x10);
        else if ((ch == 4 || ch == 5) && n == 0x14) mixer.setBeatTarget(ch - 4, 4);
        else if ((ch == 4 || ch == 5) && n >= 0x1C && n <= 0x1F) mixer.setBeatTarget(ch - 4, n - 0x1C);
        else if (ch == 4 || ch == 5) // Merge FX
        {
            const int deck = sideDeck[ch - 4];
            if (n == 0x2E) mixer.toggleFx(deck);
            else if (n == 0x31) { if (mixer.decks[(size_t) deck].fx.active) mixer.toggleFx(deck, true); }
            else if (n == 0x2F) mixer.nextFx(deck, 1);
            else if (n == 0x30) mixer.nextFx(deck, -1);
        }
        else if (ch == 6 && n == 0x41) { if (onBrowsePress) onBrowsePress(); }
        else if (ch == 6 && n == 0x65) { if (onBack) onBack(); }
        else if (ch == 6 && n >= 0x46 && n <= 0x49) apply(Load, n - 0x46, 1, true);
        else if (ch >= 7 && ch <= 14) // Performance-Pads: 0x97/99/9B/9D, +1 mit Shift
        {
            auto& d = mixer.decks[(size_t) ((ch - 7) / 2)];
            const bool shifted = ((ch - 7) % 2) != 0;
            if (n < 8) mixer.hotcue((ch - 7) / 2, n, shifted);
            else if (n >= 0x20 && n < 0x28) // Beat Jump
            {
                const double beats[] { -1, 1, -2, 2, -4, 4, -8, 8 };
                d.jump(beats[n - 0x20]);
            }
            else if (n >= 0x30 && n < 0x38) // Sampler: links 1-4/9-12, rechts 5-8/13-16
            {
                const int k = n - 0x30;
                mixer.triggerSample((((ch - 7) / 2) % 2) * 4 + k % 4 + (k / 4) * 8, shifted);
            }
            else if (n >= 0x60 && n < 0x68) d.beatLoop(0.25 * (1 << (n - 0x60)));
        }
    }
};

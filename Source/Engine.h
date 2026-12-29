#pragma once
#include "Analysis.h"
#include "Effects.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>

// Ein Deck. Alle Zugriffe laufen ueber "lock".
// Kopie fuers Zeichnen, damit die Oberflaeche das Audio nie blockiert
struct DeckView_
{
    Track::Ptr track;
    double pos = 0, speed = 1, loopStart = -1, loopEnd = -1, beat = 0, bpm = 0, tempo = 0, tempoRange = 0.08;
    bool playing = false;
};

struct Deck
{
    juce::CriticalSection lock;
    Track::Ptr track;
    double pos = 0.0, cuePoint = 0.0, scratchTarget = 0.0, bend = 0.0;
    double loopStart = -1.0, loopEnd = -1.0, loopBeats = 0.0;
    double tempo = 0.0, tempoRange = 0.08;             // tempo: -1..+1
    bool playing = false, scratching = false, pfl = false;
    float gain = 0.5f, hi = 0.5f, mid = 0.5f, low = 0.5f, filter = 0.5f, volume = 1.0f;
    std::array<double, 8> hotcues { -1, -1, -1, -1, -1, -1, -1, -1 };
    juce::IIRFilter eq[2][4];
    float shown[4] { -1, -1, -1, -1 };
    bool synced = false;
    float level = 0.0f;
    MergeFx fx, padFx;
    int padFxHeld = -1;
    bool braking = false;
    double brakeSpeed = 1.0, lastLoopStart = -1.0, lastLoopEnd = -1.0;
    float pendingIn = -1.0f;

    // Pad FX: wirkt nur, solange das Pad gedrueckt ist
    void padFxDown(int pad, double deviceRate)
    {
        const juce::ScopedLock sl(lock);
        const int types[] { MergeFx::Roll, MergeFx::Roll, MergeFx::Roll, MergeFx::Trans,
                            MergeFx::Echo, MergeFx::Reverb, MergeFx::Flanger, -1 };
        const float amounts[] { 0.35f, 0.6f, 0.9f, 1.0f, 0.6f, 0.8f, 0.8f, 0.0f };
        padFxHeld = pad;
        if (types[pad] < 0) { braking = true; return; }
        if (padFx.getSampleRate() != deviceRate) padFx.prepare(deviceRate);
        padFx.type = types[pad];
        padFx.start();
        padFx.amount = amounts[pad];
    }
    void padFxUp(int pad, double deviceRate)
    {
        const juce::ScopedLock sl(lock);
        if (pad != padFxHeld) return;
        padFxHeld = -1; braking = false;
        if (padFx.active) padFx.stop(padFx.hasTail(), fxBeat(deviceRate) * 0.5);
    }
    void jump(double beats)
    {
        const juce::ScopedLock sl(lock);
        const double len = beatLength();
        if (len <= 0) return;
        if (loopEnd > loopStart && loopStart >= 0) { loopStart += beats * len; loopEnd += beats * len; }
        seek(pos + beats * len);
    }
    void rememberLoop() { if (loopEnd > loopStart && loopStart >= 0) { lastLoopStart = loopStart; lastLoopEnd = loopEnd; } }
    void reloopOrExit()
    {
        const juce::ScopedLock sl(lock);
        if (loopEnd > loopStart && loopStart >= 0) { loopExit(); return; }
        if (lastLoopStart < 0) return;
        loopStart = lastLoopStart; loopEnd = lastLoopEnd;
        loopBeats = beatLength() > 0 ? (loopEnd - loopStart) / beatLength() : 0.0;
        seek(loopStart);
    }
    // IN lang gehalten: 4-Beat-Loop ab dem Druckpunkt
    void autoLoop(double start, double beats)
    {
        const juce::ScopedLock sl(lock);
        if (beatLength() <= 0) return;
        loopStart = start; loopEnd = start + beats * beatLength(); loopBeats = beats;
    }
    void cycleTempoRange() { const juce::ScopedLock sl(lock); tempoRange = tempoRange < 0.1 ? 0.16 : tempoRange < 0.2 ? 0.5 : 0.08; }

    // Laenge eines Beats in Ausgabe-Samples
    double fxBeat(double deviceRate) const { return deviceRate * 60.0 / (currentBpm() > 0 ? currentBpm() : 128.0); }
    void matchBpm(double target)
    {
        const juce::ScopedLock sl(lock);
        if (beatLength() <= 0 || target <= 0) return;
        double ratio = target / track->bpm;
        while (ratio > 1.5) ratio /= 2.0;
        while (ratio < 0.67) ratio *= 2.0;
        while (std::abs(ratio - 1.0) > tempoRange && tempoRange < 0.5) tempoRange = tempoRange < 0.1 ? 0.16 : 0.5;
        tempo = juce::jlimit(-1.0, 1.0, (ratio - 1.0) / tempoRange);
    }
    void resizeLoop(double factor)
    {
        const juce::ScopedLock sl(lock);
        if (loopEnd <= loopStart || loopStart < 0) return;
        loopEnd = loopStart + (loopEnd - loopStart) * factor;
        loopBeats *= factor;
    }

    DeckView_ snapshot() const
    {
        const juce::ScopedLock sl(lock);
        return { track, pos, speed(), loopStart, loopEnd, beatLength(), currentBpm(), tempo, tempoRange, playing };
    }
    double speed() const      { return 1.0 + tempo * tempoRange; }
    double currentBpm() const { return track != nullptr ? track->bpm * speed() : 0.0; }
    double beatLength() const { return track != nullptr && track->bpm > 0 ? track->sampleRate * 60.0 / track->bpm : 0.0; }

    void load(Track::Ptr t)
    {
        const juce::ScopedLock sl(lock);
        track = t; pos = cuePoint = scratchTarget = 0.0;
        playing = scratching = braking = false; loopStart = loopEnd = -1.0; loopBeats = 0.0;
        lastLoopStart = lastLoopEnd = -1.0;
        hotcues.fill(-1.0);
    }
    void seek(double p)
    {
        const juce::ScopedLock sl(lock);
        if (track != nullptr) pos = scratchTarget = juce::jlimit(0.0, (double) track->audio.getNumSamples() - 1, p);
    }
    void togglePlay() { const juce::ScopedLock sl(lock); if (track != nullptr) playing = ! playing; }

    // Wie am CDJ: spielt -> zurueck zum Cue und Stopp. Steht -> Cue setzen.
    void cue()
    {
        const juce::ScopedLock sl(lock);
        if (playing) { playing = false; seek(cuePoint); }
        else cuePoint = pos;
    }
    void hotcue(int i, bool clear)
    {
        const juce::ScopedLock sl(lock);
        if (track == nullptr) return;
        auto& h = hotcues[(size_t) i];
        if (clear) h = -1.0;
        else if (h < 0) h = pos;
        else { loopStart = loopEnd = -1.0; loopBeats = 0.0; seek(h); }
    }
    void beatLoop(double beats)
    {
        const juce::ScopedLock sl(lock);
        const double len = beatLength();
        if (len <= 0) return;
        if (std::abs(loopBeats - beats) < 1.0e-9) { rememberLoop(); loopStart = loopEnd = -1.0; loopBeats = 0.0; return; }
        if (loopStart < 0) loopStart = pos;
        loopEnd = loopStart + beats * len;
        loopBeats = beats;
    }
    void loopIn()  { const juce::ScopedLock sl(lock); loopStart = pos; loopEnd = -1.0; loopBeats = 0.0; }
    void loopOut() { const juce::ScopedLock sl(lock); if (loopStart >= 0 && pos > loopStart) loopEnd = pos; }
    void loopExit(){ const juce::ScopedLock sl(lock); rememberLoop(); loopStart = loopEnd = -1.0; loopBeats = 0.0; }

    // Tempo an ein anderes Deck angleichen und Beats uebereinanderlegen.
    void syncTo(Deck& other)
    {
        if (&other == this) return;
        double targetBpm, otherPhase; bool otherPlaying;
        {
            const juce::ScopedLock sl(other.lock);
            const double len = other.beatLength();
            if (len <= 0) return;
            targetBpm = other.currentBpm();
            otherPlaying = other.playing;
            otherPhase = std::fmod((other.pos - other.track->firstBeat) / len + 1000.0, 1.0);
        }
        const juce::ScopedLock sl(lock);
        matchBpm(targetBpm);
        if (otherPlaying && playing && beatLength() > 0)
        {
            const double len = beatLength();
            double diff = otherPhase - std::fmod((pos - track->firstBeat) / len + 1000.0, 1.0);
            diff -= std::round(diff);
            seek(pos + diff * len);
        }
    }

    void updateFilters(double rate)
    {
        const float now[4] { low, mid, hi, filter };
        if (std::equal(now, now + 4, shown)) return;
        std::copy(now, now + 4, shown);
        auto db = [](float v) { return juce::Decibels::decibelsToGain(v < 0.5f ? (v - 0.5f) * 80.0f : (v - 0.5f) * 12.0f); };
        using C = juce::IIRCoefficients;
        for (int ch = 0; ch < 2; ++ch)
        {
            eq[ch][0].setCoefficients(C::makeLowShelf(rate, 250.0, 0.707, db(low)));
            eq[ch][1].setCoefficients(C::makePeakFilter(rate, 1000.0, 0.7, db(mid)));
            eq[ch][2].setCoefficients(C::makeHighShelf(rate, 4000.0, 0.707, db(hi)));
            if (filter < 0.47f)
                eq[ch][3].setCoefficients(C::makeLowPass(rate, 100.0 * std::pow(180.0, filter / 0.47), 1.2));
            else if (filter > 0.53f)
                eq[ch][3].setCoefficients(C::makeHighPass(rate, 20.0 * std::pow(400.0, (filter - 0.53) / 0.47), 1.2));
            else
                eq[ch][3].makeInactive();
        }
    }

    void render(juce::AudioBuffer<float>& out, int num, double deviceRate)
    {
        out.clear();
        const juce::ScopedLock sl(lock);
        if (track == nullptr) { level = 0.0f; return; }
        const auto& a = track->audio;
        const int len = a.getNumSamples();
        const double base = track->sampleRate / deviceRate;
        updateFilters(deviceRate);
        for (int i = 0; i < num; ++i)
        {
            double step = 0.0;
            if (scratching)      step = (scratchTarget - pos) * 0.002;
            else if (playing)    step = (speed() + bend) * base;
            else if (std::abs(bend) > 0.001) step = bend * base * 4.0; // Jog im Stopp
            bend *= 0.9995;
            brakeSpeed = braking ? std::max(0.0, brakeSpeed - 1.0 / (deviceRate * 0.8)) : 1.0;
            if (playing && ! scratching) step *= brakeSpeed;
            if (step == 0.0) continue;

            const int p = (int) pos;
            if (p >= 0 && p + 1 < len)
            {
                const float f = (float) (pos - p);
                for (int ch = 0; ch < 2; ++ch)
                {
                    const int c = std::min(ch, a.getNumChannels() - 1);
                    out.setSample(ch, i, a.getSample(c, p) * (1 - f) + a.getSample(c, p + 1) * f);
                }
            }
            pos += step;
            if (! scratching && loopEnd > loopStart && loopStart >= 0 && pos >= loopEnd) pos -= loopEnd - loopStart;
            if (pos >= len - 1) { pos = len - 1; playing = false; }
            if (pos < 0) pos = 0;
        }
        for (int ch = 0; ch < 2; ++ch)
            for (auto& f : eq[ch]) f.processSamples(out.getWritePointer(ch), num);
        fx.process(out, num, fxBeat(deviceRate));
        padFx.process(out, num, fxBeat(deviceRate));
        level = std::max(out.getMagnitude(0, num), level * 0.85f);
    }
};

struct Mixer : juce::AudioIODeviceCallback
{
    std::array<Deck, 4> decks;
    std::atomic<float> crossfader { 0.5f }, master { 0.8f }, headMix { 0.0f }, headVol { 0.8f };
    double rate = 44100.0;
    juce::AudioBuffer<float> deckBuf, mainBuf, cueBuf;

    struct Sample { Track::Ptr data; double pos = 0.0; bool playing = false; };
    std::array<Sample, 16> samples;
    juce::CriticalSection sampleLock;
    std::atomic<float> sampleVol { 0.8f };
    std::array<std::atomic<float>, 2048> vizRing {};   // letzte Master-Samples fuer den Visualizer
    std::atomic<int> vizWrite { 0 };
    bool autoSync = false, fxEndStops = true;
    int leader = -1;

    void setSample(int i, Track::Ptr t) { const juce::ScopedLock sl(sampleLock); samples[(size_t) i] = { t, 0.0, false }; }
    void triggerSample(int i, bool stop)
    {
        const juce::ScopedLock sl(sampleLock);
        auto& s = samples[(size_t) i];
        if (s.data == nullptr) return;
        s.playing = ! stop; s.pos = 0.0;
    }

    // Beat FX: zwei Einheiten (FX1 / FX2 wie am FLX6), Ziel ist ein Deck (0-3) oder der Master (4)
    struct BeatUnit { MergeFx fx; int target = 0, index = 3; float level = 0.5f; };
    BeatUnit units[2];
    juce::CriticalSection beatLock;
    double tapBpm = 0.0;                 // 0 = AUTO (BPM des Titels)
    juce::uint32 lastTap = 0;

    static float fractionOf(int i) { const float f[] { 0.25f, 0.5f, 0.75f, 1.0f, 4.0f, 8.0f, 16.0f, 32.0f }; return f[i]; }
    static juce::String fractionName(int i) { const char* n[] { "1/4", "1/2", "3/4", "1", "4", "8", "16", "32" }; return n[i]; }
    static void restart(BeatUnit& u) { if (u.fx.active) u.fx.start(); u.fx.amount = u.level; }
    void toggleBeatFx(int n)
    {
        const juce::ScopedLock sl(beatLock);
        auto& u = units[n];
        if (u.fx.active) { u.fx.stop(u.fx.hasTail(), rate * 0.5); return; }
        u.fx.fraction = fractionOf(u.index);
        u.fx.start();
        u.fx.amount = u.level;
    }
    void nextBeatFx(int n, int step)
    {
        const juce::ScopedLock sl(beatLock);
        units[n].fx.type = (units[n].fx.type + step + MergeFx::numTypes) % MergeFx::numTypes;
        restart(units[n]);
    }
    void changeBeat(int n, int step)
    {
        const juce::ScopedLock sl(beatLock);
        auto& u = units[n];
        u.index = juce::jlimit(0, 7, u.index + step);
        u.fx.fraction = fractionOf(u.index);
        restart(u);
    }
    void setBeatTarget(int n, int t)
    {
        const juce::ScopedLock sl(beatLock);
        if (t == units[n].target) return;
        units[n].target = t;
        restart(units[n]);
    }
    void setBeatLevel(int n, float v) { const juce::ScopedLock sl(beatLock); units[n].level = units[n].fx.amount = v; }
    void tapTempo(juce::uint32 now)
    {
        const juce::ScopedLock sl(beatLock);
        const auto gap = now - lastTap;
        lastTap = now;
        if (gap < 250 || gap > 1500) return;
        const double bpm = 60000.0 / gap;
        tapBpm = tapBpm > 0 && std::abs(tapBpm - bpm) < 10 ? tapBpm * 0.6 + bpm * 0.4 : bpm;
    }
    void tapAuto() { const juce::ScopedLock sl(beatLock); tapBpm = 0.0; }
    double beatFxBeat(const Deck& d) const
    {
        const juce::ScopedLock sl(d.lock); // der Titel darf waehrenddessen nicht gewechselt werden
        return tapBpm > 0 ? rate * 60.0 / tapBpm : d.fxBeat(rate);
    }
    // Release FX: die Decks der Einheit bremsen, solange die Taste gehalten wird
    void release(int n, bool held)
    {
        for (int d = 0; d < 4; ++d)
            if (units[n].target == d || units[n].target == 4)
            {
                const juce::ScopedLock sl(decks[(size_t) d].lock);
                decks[(size_t) d].braking = held;
            }
        if (held && units[n].fx.active) toggleBeatFx(n);
    }

    void hotcue(int d, int i, bool clear)
    {
        auto& deck = decks[(size_t) d];
        const bool jumps = ! clear && deck.hotcues[(size_t) i] >= 0;
        deck.hotcue(i, clear);
        if (jumps && deck.playing && deck.synced) align(d); // nach dem Sprung wieder im Takt
    }

    void chooseLeader()
    {
        if (leader >= 0 && decks[(size_t) leader].playing && decks[(size_t) leader].beatLength() > 0) return;
        leader = -1;
        for (int i = 0; i < 4; ++i)
            if (decks[(size_t) i].playing && decks[(size_t) i].beatLength() > 0) { leader = i; return; }
    }
    void align(int d)
    {
        chooseLeader();
        int other = leader;
        if (other == d || other < 0)
            for (int i = 0; i < 4; ++i)
                if (i != d && decks[(size_t) i].playing) { other = i; break; }
        if (other >= 0 && other != d) decks[(size_t) d].syncTo(decks[(size_t) other]);
    }
    void togglePlay(int d)
    {
        chooseLeader();
        auto& deck = decks[(size_t) d];
        deck.togglePlay();
        if (deck.playing && (deck.synced || autoSync)) { deck.synced = true; align(d); }
    }
    void toggleSync(int d)
    {
        auto& deck = decks[(size_t) d];
        deck.synced = ! deck.synced;
        if (deck.synced) align(d);
    }
    // Regelmaessig aufrufen: synchronisierte Decks folgen dem Tempo des Master-Decks.
    void updateSync()
    {
        chooseLeader();
        if (leader < 0) return;
        double target;
        { const juce::ScopedLock sl(decks[(size_t) leader].lock); target = decks[(size_t) leader].currentBpm(); }
        for (int i = 0; i < 4; ++i)
            if (i != leader && (autoSync || decks[(size_t) i].synced)) decks[(size_t) i].matchBpm(target);
    }

    void toggleFx(int d, bool forceContinue = false)
    {
        auto& deck = decks[(size_t) d];
        const juce::ScopedLock sl(deck.lock);
        if (! deck.fx.active) { deck.fx.start(); return; }
        const bool end = fxEndStops && ! forceContinue;
        deck.fx.stop(end, deck.fxBeat(rate));
        if (end) deck.playing = false;
    }
    void nextFx(int d, int step)
    {
        auto& deck = decks[(size_t) d];
        const juce::ScopedLock sl(deck.lock);
        const bool was = deck.fx.active;
        const float amount = deck.fx.amount;
        deck.fx.type = (deck.fx.type + step + MergeFx::numMergeTypes) % MergeFx::numMergeTypes;
        if (was) { deck.fx.start(); deck.fx.amount = amount; }
    }
    void turnFx(int d, float delta)
    {
        auto& deck = decks[(size_t) d];
        const juce::ScopedLock sl(deck.lock);
        deck.fx.amount = juce::jlimit(0.0f, 1.0f, deck.fx.amount + delta);
    }

    void prepare(double sr, int block)
    {
        rate = sr;
        deckBuf.setSize(2, block); mainBuf.setSize(2, block); cueBuf.setSize(2, block);
        for (auto& d : decks) { const juce::ScopedLock sl(d.lock); std::fill(d.shown, d.shown + 4, -1.0f); d.fx.prepare(sr); d.padFx.prepare(sr); }
        { const juce::ScopedLock sl(beatLock); for (auto& u : units) { u.fx.prepare(sr); u.fx.fraction = fractionOf(u.index); } }
    }
    // Ausgang 1/2 = Master, Ausgang 3/4 = Kopfhoerer
    void process(float* const* out, int numOut, int num)
    {
        mainBuf.clear(); cueBuf.clear();
        const float x = crossfader.load();
        for (int d = 0; d < 4; ++d)
        {
            auto& deck = decks[(size_t) d];
            deck.render(deckBuf, num, rate);
            const float trim = deck.gain * 2.0f;
            {
                const juce::ScopedLock sl(beatLock);
                for (auto& u : units) if (u.target == d) u.fx.process(deckBuf, num, beatFxBeat(deck));
            }
            // Deck 1+3 liegen links, 2+4 rechts auf dem Crossfader
            const float xf = std::min(1.0f, (d % 2 == 0 ? 1.0f - x : x) * 2.0f);
            for (int ch = 0; ch < 2; ++ch)
            {
                mainBuf.addFrom(ch, 0, deckBuf, ch, 0, num, trim * deck.volume * deck.volume * xf);
                if (deck.pfl) cueBuf.addFrom(ch, 0, deckBuf, ch, 0, num, trim);
            }
        }
        {
            const juce::ScopedLock sl(sampleLock);
            for (auto& s : samples)
            {
                if (! s.playing || s.data == nullptr) continue;
                const auto& a = s.data->audio;
                const double step = s.data->sampleRate / rate;
                for (int i = 0; i < num; ++i)
                {
                    const int p = (int) s.pos;
                    if (p >= a.getNumSamples()) { s.playing = false; break; }
                    for (int ch = 0; ch < 2; ++ch)
                        mainBuf.addSample(ch, i, a.getSample(ch, p) * sampleVol.load());
                    s.pos += step;
                }
            }
        }
        {
            const juce::ScopedLock sl(beatLock);
            for (auto& u : units)
                if (u.target == 4) u.fx.process(mainBuf, num, beatFxBeat(decks[(size_t) juce::jmax(0, leader)]));
        }
        {
            int w = vizWrite.load();
            for (int i = 0; i < num; ++i, w = (w + 1) % 2048)
                vizRing[(size_t) w] = (mainBuf.getSample(0, i) + mainBuf.getSample(1, i)) * 0.5f * master.load();
            vizWrite = w;
        }
        const float m = master.load(), mix = headMix.load(), hv = headVol.load();
        for (int ch = 0; ch < numOut; ++ch)
        {
            if (out[ch] == nullptr) continue;
            for (int i = 0; i < num; ++i)
            {
                float v = 0.0f;
                if (ch < 2)      v = mainBuf.getSample(ch, i) * m;
                else if (ch < 4) v = (cueBuf.getSample(ch - 2, i) * (1 - mix) + mainBuf.getSample(ch - 2, i) * mix) * hv;
                out[ch][i] = juce::jlimit(-1.0f, 1.0f, v);
            }
        }
    }
    void audioDeviceAboutToStart(juce::AudioIODevice* d) override { prepare(d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples()); }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int numOut, int num,
                                          const juce::AudioIODeviceCallbackContext&) override
    {
        for (int done = 0; done < num;)
        {
            const int n = std::min(num - done, mainBuf.getNumSamples());
            if (n <= 0) return;
            float* part[32] {};
            const int chans = std::min(numOut, 32);
            for (int c = 0; c < chans; ++c) part[c] = out[c] != nullptr ? out[c] + done : nullptr;
            process(part, chans, n);
            done += n;
        }
    }
};

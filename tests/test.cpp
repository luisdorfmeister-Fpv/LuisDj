#include "../Source/Midi.h"
#include <iostream>

static int failed = 0;
#define CHECK(x) do { if (! (x)) { std::cout << "FEHLER Zeile " << __LINE__ << ": " #x "\n"; ++failed; } } while (false)

static Track::Ptr clicks(double bpm)
{
    Track::Ptr t = new Track();
    t->audio.setSize(2, 44100 * 30);
    t->audio.clear();
    for (double p = 0; p < t->audio.getNumSamples() - 2000; p += 44100 * 60 / bpm)
        for (int i = 0; i < 2000; ++i)
            for (int c = 0; c < 2; ++c)
                t->audio.setSample(c, (int) p + i, (float) (std::sin(i * 0.02) * (1.0 - i / 2000.0)));
    t->analyse();
    return t;
}

int main()
{
    Mixer mixer; mixer.prepare(44100, 512);
    MidiMapper midi(mixer);
    auto send = [&](int s, int a, int b) { midi.handle(juce::MidiMessage(s, a, b)); };
    auto a = clicks(128), b = clicks(124);
    std::cout << "BPM " << a->bpm << " / " << b->bpm << "\n";
    CHECK(std::abs(a->bpm - 128) < 0.5);
    CHECK(std::abs(b->bpm - 124) < 0.5);
    mixer.decks[0].load(a); mixer.decks[1].load(b);

    juce::AudioBuffer<float> out(4, 512);
    auto run = [&](int blocks) { float peak = 0; for (int i = 0; i < blocks; ++i) { mixer.process(out.getArrayOfWritePointers(), 4, 512); peak = std::max(peak, out.getMagnitude(0, 0, 512)); } return peak; };

    send(0x90, 0x0B, 127);
    CHECK(mixer.decks[0].playing);
    CHECK(run(100) > 0.1f);
    send(0x91, 0x0B, 127); send(0x91, 0x58, 127);
    CHECK(std::abs(mixer.decks[1].currentBpm() - mixer.decks[0].currentBpm()) < 0.1);

    send(0xB0, 0x13, 0); send(0xB0, 0x33, 0);
    CHECK(mixer.decks[0].volume == 0.0f);
    send(0x97, 0x00, 127);
    CHECK(mixer.decks[0].hotcues[0] >= 0);
    send(0x98, 0x00, 127);
    CHECK(mixer.decks[0].hotcues[0] < 0);
    send(0x97, 0x64, 127);
    CHECK(mixer.decks[0].loopBeats == 4.0);
    send(0xB6, 0x1F, 127);
    CHECK(mixer.crossfader > 0.99f);
    send(0xB6, 0x17, 0);
    CHECK(mixer.decks[0].filter == 0.0f);

    send(0x90, 0x36, 127);
    const double before = mixer.decks[0].pos;
    send(0xB0, 0x22, 40);
    run(50);
    CHECK(mixer.decks[0].pos < before);
    send(0x90, 0x36, 0);
    CHECK(! mixer.decks[0].scratching);

    // Tonart: A-Moll-Kadenz (Am - Dm - E - Am)
    Track::Ptr k = new Track();
    k->audio.setSize(2, 44100 * 16); k->audio.clear();
    const int chords[4][3] { { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 } };
    for (int i = 0; i < k->audio.getNumSamples(); ++i)
    {
        float v = 0;
        for (int note : chords[(i / (44100 * 2)) % 4])
            v += 0.2f * (float) std::sin(6.283185307 * 440.0 * std::pow(2.0, (note - 69) / 12.0) * i / 44100.0);
        k->audio.setSample(0, i, v); k->audio.setSample(1, i, v);
    }
    k->analyseKey();
    std::cout << "Tonart " << k->key << "\n";
    CHECK(k->key == "Am  8A");

    // Auto Sync: zweites Deck folgt dem Tempo des Masters
    Mixer m2; m2.prepare(44100, 512); MidiMapper midi2(m2);
    m2.decks[0].load(a); m2.decks[1].load(b); m2.autoSync = true;
    m2.togglePlay(0); m2.togglePlay(1);
    m2.decks[0].tempo = 0.5; m2.updateSync();
    CHECK(std::abs(m2.decks[1].currentBpm() - m2.decks[0].currentBpm()) < 0.01);

    // Merge FX ueber die FLX6-Tasten
    auto send2 = [&](int s, int x, int y) { midi2.handle(juce::MidiMessage(s, x, y)); };
    auto run2 = [&](int blocks) { float peak = 0; for (int i = 0; i < blocks; ++i) { m2.process(out.getArrayOfWritePointers(), 4, 512); peak = std::max(peak, out.getMagnitude(0, 0, 512)); CHECK(std::isfinite(peak)); } return peak; };
    for (int type = 0; type < MergeFx::numMergeTypes; ++type)
    {
        CHECK(m2.decks[0].fx.type == type);
        send2(0x94, 0x2E, 127); CHECK(m2.decks[0].fx.active);
        send2(0xB4, 0x08, 10);  CHECK(m2.decks[0].fx.amount > 0.55f);
        CHECK(run2(200) > 0.05f);
        send2(0xB4, 0x08, 127 - 4); CHECK(m2.decks[0].fx.amount < 0.55f);
        m2.fxEndStops = false;
        send2(0x94, 0x2E, 127); CHECK(! m2.decks[0].fx.active && m2.decks[0].playing);
        send2(0x94, 0x2F, 127);
    }
    m2.fxEndStops = true;
    m2.decks[1].playing = false;
    send2(0x94, 0x2E, 127); run2(100);
    send2(0x94, 0x2E, 127); CHECK(! m2.decks[0].playing);
    CHECK(run2(20) > 0.01f);    // Ausklang hoerbar
    run2(600); CHECK(run2(20) < 0.001f);

    // Deck-Taste, Browse und Laden
    send2(0x92, 0x3C, 127); CHECK(midi2.sideDeck[0] == 2);
    int moved = 0, loaded = -1;
    midi2.onBrowse = [&](int s) { moved += s; }; midi2.onLoad = [&](int d) { loaded = d; };
    send2(0xB6, 0x40, 1); send2(0xB6, 0x40, 1); send2(0xB6, 0x40, 127); CHECK(moved == 1);
    send2(0x96, 0x47, 127); CHECK(loaded == 1);

    // Sampler-Pad
    Track::Ptr s = new Track(); s->audio.setSize(2, 4000);
    for (int i = 0; i < 4000; ++i) { s->audio.setSample(0, i, 0.5f); s->audio.setSample(1, i, 0.5f); }
    m2.setSample(4, s);
    send2(0x99, 0x30, 127); CHECK(m2.samples[4].playing); CHECK(run2(1) > 0.2f);

    // Pads, Loops und Beat FX ueber die FLX6-Tasten
    Mixer m3; m3.prepare(44100, 512); MidiMapper midi3(m3);
    auto send3 = [&](int st, int x, int y) { midi3.handle(juce::MidiMessage(st, x, y)); };
    auto run3 = [&](int blocks) { float peak = 0; for (int i = 0; i < blocks; ++i) { m3.process(out.getArrayOfWritePointers(), 4, 512); peak = std::max(peak, out.getMagnitude(0, 0, 512)); CHECK(std::isfinite(peak)); } return peak; };
    m3.decks[0].load(a); m3.togglePlay(0); run3(50);
    auto& d0 = m3.decks[0];
    const double beat = d0.beatLength();

    double p0 = d0.pos; send3(0x97, 0x25, 127); CHECK(std::abs(d0.pos - p0 - 4 * beat) < 2);
    send3(0x97, 0x24, 127); CHECK(std::abs(d0.pos - p0) < 2);

    send3(0x97, 0x62, 127); CHECK(d0.loopBeats == 1.0);
    send3(0x90, 0x53, 127); CHECK(d0.loopBeats == 2.0);
    send3(0x90, 0x4D, 127); CHECK(d0.loopEnd < 0);
    send3(0x90, 0x4D, 127); CHECK(d0.loopBeats == 2.0);
    send3(0x90, 0x4D, 127);

    midi3.holdMs = 0;
    send3(0x90, 0x10, 127); juce::Thread::sleep(2); send3(0x90, 0x10, 0); CHECK(d0.loopBeats == 4.0);
    send3(0x90, 0x4D, 127);

    for (int pad = 0; pad < 8; ++pad)
    {
        send3(0x97, 0x10 + pad, 127); CHECK(d0.padFxHeld == pad); run3(30);
        send3(0x97, 0x10 + pad, 0);   CHECK(d0.padFxHeld == -1 && ! d0.padFx.active && ! d0.braking);
        run3(10);
    }

    send3(0x94, 0x1C, 127); CHECK(m3.units[0].target == 0);
    for (int t = 0; t < MergeFx::numTypes; ++t)
    {
        send3(0x94, 0x47, 127); CHECK(m3.units[0].fx.active);
        send3(0xB4, 0x02, 100); send3(0x94, 0x07, 127); send3(0x94, 0x06, 127);
        CHECK(run3(60) > 0.02f);
        send3(0x94, 0x47, 127); CHECK(! m3.units[0].fx.active);
        send3(0x94, 0x63, 127);
    }
    send3(0x94, 0x14, 127); CHECK(m3.units[0].target == 4);
    send3(0x94, 0x47, 127); CHECK(run3(50) > 0.02f);

    // FX2, Beat-Werte, Tap und Release
    send3(0x94, 0x47, 127); run3(1000);
    send3(0x95, 0x1C, 127); send3(0x95, 0x47, 127); CHECK(m3.units[1].fx.active && ! m3.units[0].fx.active);
    CHECK(run3(30) > 0.02f);
    for (int i = 0; i < 10; ++i) send3(0x95, 0x07, 127);
    CHECK(Mixer::fractionName(m3.units[1].index) == "32"); run3(30);
    send3(0x95, 0x47, 127);
    m3.tapTempo(1000); m3.tapTempo(1500); CHECK(std::abs(m3.tapBpm - 120.0) < 0.1);
    m3.tapAuto(); CHECK(m3.tapBpm == 0.0);
    send3(0x94, 0x1C, 127); send3(0x94, 0x43, 127); CHECK(d0.braking);
    run3(150); const double stopped = d0.pos; run3(10); CHECK(std::abs(d0.pos - stopped) < 1);
    send3(0x94, 0x43, 0); CHECK(! d0.braking); run3(10); CHECK(d0.pos > stopped);

    std::cout << (failed == 0 ? "Alle Tests bestanden\n" : "Tests fehlgeschlagen\n");
    return failed == 0 ? 0 : 1;
}

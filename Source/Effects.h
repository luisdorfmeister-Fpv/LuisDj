#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

// Merge FX: 4 Varianten, Staerke ueber einen Regler.
struct MergeFx
{
    enum Type { Echo, Reverb, Roll, Noise, Trans, Flanger, Delay, PingPong, Phaser, Crush, numTypes };
    static constexpr int numMergeTypes = 4;   // Merge FX nutzt die ersten vier
    static const char* name(int t) { const char* n[] { "ECHO", "REVERB", "ROLL", "NOISE", "TRANS", "FLANGER", "DELAY", "PING PONG", "PHASER", "CRUSH" }; return n[t]; }
    float fraction = -1.0f;   // Beat FX: Laenge in Beats; -1 = Merge-FX-Verhalten

    int type = Echo;
    float amount = 0.0f;
    bool active = false;
    int tail = 0;          // Samples, die der Effekt nach "Ende" ausklingt

    bool hasTail() const { return type == Echo || type == Reverb || type == Delay || type == PingPong; }
    double getSampleRate() const { return delay.getNumSamples() > 0 ? rate : 0.0; }
    void prepare(double sr)
    {
        rate = sr;
        delay.setSize(2, (int) (sr * 16)); roll.setSize(2, (int) (sr * 16)); // 32 Beats bei 128 BPM
        delay.clear(); roll.clear(); for (auto& f : flange) f.fill(0.0f);
        reverb.setSampleRate(sr); reverb.reset();
        write = rollCount = tail = 0; active = false;
    }
    void start()
    {
        delay.clear(); reverb.reset();
        for (auto& f : hp) f.reset();
        for (auto& f : bp) f.reset();
        for (auto& f : flange) f.fill(0.0f);
        for (auto& p : phase) for (auto& z : p) z = 0.0f;
        held[0] = held[1] = 0.0f;
        rollCount = 0; tail = 0; active = true; amount = 0.3f;
    }
    // ringOut = true: Effekt klingt aus (Titel endet mit dem Effekt)
    void stop(bool ringOut, double beat) { active = false; tail = ringOut ? (int) (beat * 6) : 0; if (! ringOut) reverb.reset(); }

    void process(juce::AudioBuffer<float>& buf, int num, double beat)
    {
        if ((! active && tail <= 0) || delay.getNumSamples() == 0) return;
        const float a = amount;
        const int size = delay.getNumSamples();
        const int d = juce::jlimit(1, size - 1, (int) (beat * (fraction > 0 ? fraction : 0.75f)));
        float* ch[2] { buf.getWritePointer(0), buf.getWritePointer(1) };

        if (active && (type == Reverb || type == Noise) && fraction < 0)
        {
            auto c = juce::IIRCoefficients::makeHighPass(rate, 20.0 * std::pow(50.0, (double) (a * a)), 1.0);
            for (int i = 0; i < 2; ++i) { hp[i].setCoefficients(c); hp[i].processSamples(ch[i], num); }
        }
        if (type == Reverb)
        {
            juce::Reverb::Parameters p;
            p.roomSize = 0.88f; p.damping = 0.3f; p.width = 1.0f;
            p.wetLevel = active ? a * 0.8f : 0.5f; p.dryLevel = active ? 0.5f - a * 0.3f : 0.0f;
            reverb.setParameters(p);
            reverb.processStereo(ch[0], ch[1], num);
        }
        if (type == Noise && active)
        {
            auto c = juce::IIRCoefficients::makeBandPass(rate, 300.0 * std::pow(30.0, (double) a), 2.0);
            for (int i = 0; i < 2; ++i) bp[i].setCoefficients(c);
            for (int s = 0; s < num; ++s)
                for (int i = 0; i < 2; ++i)
                    ch[i][s] += bp[i].processSingleSampleRaw(random.nextFloat() * 2 - 1) * a * 0.35f;
        }
        if (type == Roll && active)
        {
            const int cap = juce::jlimit(1, roll.getNumSamples(), (int) (beat * (fraction > 0 ? fraction : 1.0f)));
            const int div = fraction > 0 ? 1 : a < 0.25f ? 1 : a < 0.5f ? 2 : a < 0.75f ? 4 : 8;
            const int slice = std::max(1, cap / div);
            for (int s = 0; s < num; ++s, ++rollCount)
                for (int i = 0; i < 2; ++i)
                {
                    if (rollCount < cap) roll.setSample(i, rollCount, ch[i][s]);
                    if (a > 0.05f && rollCount >= slice) ch[i][s] = roll.getSample(i, rollCount % slice);
                }
        }

        if (type == Trans && active) // Lautstaerke im Takt zerhacken
        {
            const int period = std::max(2, (int) (beat * (fraction > 0 ? fraction : 0.5f)));
            for (int s = 0; s < num; ++s, ++rollCount)
                if (rollCount % period >= period / 2)
                    for (int i = 0; i < 2; ++i) ch[i][s] *= 1.0f - a;
        }
        if (type == Flanger && active)
        {
            const double period = std::max(1.0, beat * (fraction > 0 ? fraction : 1.0f) * 8.0);
            for (int s = 0; s < num; ++s, ++rollCount)
            {
                const double lfo = 0.5 - 0.5 * std::cos(6.283185307 * rollCount / period);
                const int back = 20 + (int) (lfo * rate * 0.006);
                for (int i = 0; i < 2; ++i)
                {
                    const float old = flange[i][(size_t) ((flangeWrite + 2048 - back) % 2048)];
                    flange[i][(size_t) flangeWrite] = ch[i][s] + old * 0.5f * a;
                    ch[i][s] += old * a;
                }
                flangeWrite = (flangeWrite + 1) % 2048;
            }
        }

        if (type == Phaser && active)
        {
            const double period = std::max(1.0, beat * (fraction > 0 ? fraction : 1.0f) * 4.0);
            for (int s = 0; s < num; ++s, ++rollCount)
            {
                const double lfo = 0.5 - 0.5 * std::cos(6.283185307 * rollCount / period);
                const double t = std::tan(3.141592653589793 * 200.0 * std::pow(20.0, lfo) / rate);
                const float c = (float) ((t - 1.0) / (t + 1.0));
                for (int i = 0; i < 2; ++i)
                {
                    float x = ch[i][s];
                    for (auto& z : phase[i]) { const float y = c * x + z; z = x - c * y; x = y; }
                    ch[i][s] += x * a;
                    ch[i][s] *= 1.0f - 0.3f * a;
                }
            }
        }
        if (type == Crush && active) // weniger Aufloesung = Lo-Fi
        {
            const int holdFor = 1 + (int) (a * 24);
            const float steps = std::pow(2.0f, 12.0f - 8.0f * a);
            for (int s = 0; s < num; ++s, ++rollCount)
                for (int i = 0; i < 2; ++i)
                {
                    if (rollCount % holdFor == 0) held[i] = std::round(ch[i][s] * steps) / steps;
                    ch[i][s] = held[i];
                }
        }

        // Verzoegerungsleitung: Echo im Betrieb, Ausklang beim "Ende"
        const float feedback = active ? 0.35f + 0.45f * a : 0.6f;
        for (int s = 0; s < num; ++s)
        {
            const int read = (write - d + size) % size;
            for (int i = 0; i < 2; ++i)
            {
                const float in = ch[i][s], old = delay.getSample(i, read);
                if (active)
                {
                    if (type == PingPong) // Wiederholungen springen links/rechts
                    {
                        const float other = delay.getSample(1 - i, read);
                        delay.setSample(i, write, (i == 0 ? in : 0.0f) + other * feedback);
                    }
                    else delay.setSample(i, write, in + (type == Echo ? old * feedback : 0.0f));
                    if (type == Echo || type == PingPong) ch[i][s] = in * (1.0f - 0.4f * a) + old * a;
                    if (type == Delay) ch[i][s] = in + old * a;
                }
                else
                {
                    delay.setSample(i, write, old * feedback);
                    if (type != Reverb) ch[i][s] = in + old * std::max(0.5f, a);
                }
            }
            write = (write + 1) % size;
        }
        if (! active) tail -= num;
    }

private:
    double rate = 44100.0;
    juce::AudioBuffer<float> delay, roll;
    juce::Reverb reverb;
    juce::IIRFilter hp[2], bp[2];
    juce::Random random;
    int write = 0, rollCount = 0, flangeWrite = 0;
    std::array<float, 2048> flange[2] {};
    float phase[2][4] {}, held[2] {};
};

#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

// Ein geladener Titel: komplett im RAM, mit BPM, Tonart und Wellenform.
struct Track : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Track>;
    struct Peak { float low = 0, mid = 0, high = 0, all = 0; };
    static constexpr int hop = 512;

    juce::AudioBuffer<float> audio;
    double sampleRate = 44100.0, bpm = 0.0, firstBeat = 0.0; // firstBeat in Samples
    std::vector<Peak> peaks;
    juce::String name, key;

    void analyse() { analyseBeats(); analyseKey(); }

    void analyseBeats()
    {
        const int n = audio.getNumSamples() / hop;
        peaks.assign((size_t) n, {});
        std::vector<float> onset((size_t) n, 0.0f);
        float last = 0.0f, low = 0.0f, wide = 0.0f;
        const float lowK = (float) (1.0 - std::exp(-6.2832 * 200.0 / sampleRate));
        const float midK = (float) (1.0 - std::exp(-6.2832 * 2500.0 / sampleRate));
        for (int i = 0; i < n; ++i)
        {
            Peak p; float energy = 0.0f;
            for (int s = i * hop; s < (i + 1) * hop; ++s)
            {
                const float x = audio.getSample(0, s);
                low += lowK * (x - low);
                wide += midK * (x - wide);
                p.all  = std::max(p.all, std::abs(x));
                p.low  = std::max(p.low, std::abs(low));
                p.mid  = std::max(p.mid, std::abs(wide - low));
                p.high = std::max(p.high, std::abs(x - wide));
                energy += low * low;
            }
            energy = std::sqrt(energy / hop);
            peaks[(size_t) i] = p;
            onset[(size_t) i] = std::max(0.0f, energy - last);
            last = energy;
        }
        const double fps = sampleRate / hop;
        if (n < fps * 8) return;

        auto score = [&](double cand, int from, int to, int step)
        {
            const double lag = fps * 60.0 / cand;
            double s = 0.0;
            for (int mult = from; mult <= to; mult *= 2)
                for (int i = 0; i + (int) (lag * mult) + 1 < n; i += step)
                {
                    const double p = i + lag * mult;
                    const int a = (int) p;
                    const double f = p - a;
                    s += onset[(size_t) i] * (onset[(size_t) a] * (1 - f) + onset[(size_t) a + 1] * f) / mult;
                }
            return s;
        };
        double best = 0.0;
        for (double c = 90.0; c < 180.0; c += 0.05)
        {
            const double s = score(c, 1, 4, 2);
            if (s > best) { best = s; bpm = c; }
        }
        if (bpm <= 0.0) return;
        const double coarse = bpm;
        best = 0.0;
        for (double c = coarse - 0.3; c <= coarse + 0.3; c += 0.01)
        {
            const double s = score(c, 8, 32, 1); // lange Abstaende = genaueres Raster
            if (s > best) { best = s; bpm = c; }
        }
        if (std::abs(bpm - std::round(bpm)) < 0.12) bpm = std::round(bpm); // die meisten Produktionen: ganze BPM

        const double period = fps * 60.0 / bpm;
        double bestPhase = 0.0, bestScore = -1.0;
        for (int ph = 0; ph < (int) period; ++ph)
        {
            double s = 0.0;
            for (double p = ph; p < n; p += period) s += onset[(size_t) p];
            if (s > bestScore) { bestScore = s; bestPhase = ph; }
        }
        firstBeat = bestPhase * hop;
    }

    // Chroma-Analyse + Krumhansl-Profile, Ausgabe z.B. "Am  8A"
    void analyseKey()
    {
        constexpr int order = 13, size = 1 << order;
        juce::dsp::FFT fft(order);
        std::vector<float> data((size_t) size * 2);
        double chroma[12] {};
        for (int start = 0; start + size <= audio.getNumSamples(); start += size / 2)
        {
            std::fill(data.begin(), data.end(), 0.0f);
            for (int i = 0; i < size; ++i)
                data[(size_t) i] = audio.getSample(0, start + i) * (0.5f - 0.5f * std::cos(6.2831853f * i / size));
            fft.performFrequencyOnlyForwardTransform(data.data());
            double frame[12] {}, sum = 0.0;
            for (int bin = 1; bin < size / 2; ++bin)
            {
                const double f = bin * sampleRate / size;
                if (f < 55.0 || f > 2000.0) continue;
                const float m = data[(size_t) bin];
                if (m < data[(size_t) bin - 1] || m < data[(size_t) bin + 1]) continue; // nur Spitzen
                const int note = juce::roundToInt(69.0 + 12.0 * std::log2(f / 440.0));
                frame[note % 12] += std::sqrt(m); sum += std::sqrt(m);
            }
            if (sum > 0) for (int c = 0; c < 12; ++c) chroma[c] += frame[c] / sum;
        }
        const double major[12] { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        const double minor[12] { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        double mean = 0; for (double c : chroma) mean += c / 12.0;
        if (mean <= 0) return;
        double best = -1e9; int root = 0; bool isMinor = false;
        for (int m = 0; m < 2; ++m)
        {
            const double* prof = m ? minor : major;
            double pm = 0; for (int i = 0; i < 12; ++i) pm += prof[i] / 12.0;
            for (int r = 0; r < 12; ++r)
            {
                double xy = 0, yy = 0;
                for (int i = 0; i < 12; ++i)
                {
                    const double y = prof[i] - pm;
                    xy += (chroma[(r + i) % 12] - mean) * y; yy += y * y;
                }
                const double s = xy / std::sqrt(yy);
                if (s > best) { best = s; root = r; isMinor = m == 1; }
            }
        }
        const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        const int camelot = ((root + (isMinor ? 3 : 0)) * 7 + 7) % 12 + 1;
        key = juce::String(names[root]) + (isMinor ? "m  " : "  ") + juce::String(camelot) + (isMinor ? "A" : "B");
    }
};

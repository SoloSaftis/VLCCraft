// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "addons/addon_native_player_analysis.hpp"
#include <QElapsedTimer>
#include <QVector4D>
#include <QVector3D>
#include <algorithm>
#include <cmath>

// Runs on the GUI thread. Only the existing native sample tap touches audio,
// and its worker computes the FFT. Never queue a render for every PCM block.
class MusicAnalysis
{
    using Analysis = vlc::addons::AddonAudioAnalysis;
    Analysis fft;
    vlc::addons::AddonVisualizers::Backend backend;
    QElapsedTimer retry;
    uint64_t epoch = 0, sequence = 0;
    int64_t last = -1, lastBeat = -1;
    QVector4D levels;
    std::array<float, 16> bins{};
    float averageFlux = 0, previousBass = 0;
    // Online k-means in bass / mid / treble space. Warm-start the three
    // clusters and learn the individual track's timbres as it plays.
    std::array<QVector3D, 3> centers{{{.6f,.2f,.1f},{.2f,.6f,.2f},{.1f,.2f,.6f}}};
    float tint = .5f;
    QVariantList uniforms;
    QVariantList trace;

    void analyze(const Analysis::Frame& frame)
    {
        const auto dt = last < 0 ? .016f : std::clamp((frame.timeUs - last) * .000001f, .001f, .2f);
        last = frame.timeUs;
        float low = 0, mid = 0, high = 0;
        for (size_t i = 0; i < bins.size(); ++i)
        {
            float magnitude = 0;
            for (size_t j = 0; j < 4; ++j)
                magnitude = std::max(magnitude, frame.bands[4*i+j]);
            const float hz = frame.sampleRate / 1024.f * std::exp2((4*i+2)*9.f/64);
            auto& band = hz < 220 ? low : hz < 2400 ? mid : high;
            band = std::max(band, magnitude);
            const float target = std::min(1.f, std::sqrt(magnitude) * (1.35f + .07f*i));
            bins[i] = std::max(target, bins[i] * std::exp(-dt*6.f));
        }
        const float flux = std::max(0.f, low - previousBass);
        previousBass = low;
        const bool beat = flux > std::max(.022f, averageFlux*2.2f)
            && (lastBeat < 0 || last - lastBeat > 145000);
        if (beat) lastBeat = last;
        averageFlux += (flux - averageFlux) * (1.f - std::exp(-dt*3.f));
        QVector3D feature(std::sqrt(low), std::sqrt(mid)*1.35f, std::sqrt(high)*2.f);
        if (feature.lengthSquared() > .004f)
        {
            const auto sample = feature.normalized();
            auto best = std::min_element(centers.begin(), centers.end(), [&](auto a, auto b) {
                return (a-sample).lengthSquared() < (b-sample).lengthSquared();
            });
            *best += (sample - *best) * (1.f - std::exp(-dt*.6f));
            tint += ((best - centers.begin())*.5f - tint) * (1.f - std::exp(-dt*2.f));
        }
        for (int i = 0; i < 3; ++i)
            levels[i] = std::max(std::min(feature[i]*1.45f, 1.f), levels[i]*std::exp(-dt*7.f));
        levels[3] = beat ? 1.f : levels[3]*std::exp(-dt*8.f);
        uniforms.clear();
        uniforms << QVariant::fromValue(levels) << tint;
        for (size_t i = 0; i < bins.size(); i += 4)
            uniforms << QVariant::fromValue(QVector4D(bins[i], bins[i+1], bins[i+2], bins[i+3]));
        uniforms << QVariant::fromValue(QVector4D(frame.channelRms[0], frame.channelRms[1],
                                                    frame.channelPeak[0], frame.channelPeak[1]));
        // Align a short oscilloscope trace on a rising zero crossing.
        trace.clear();
        size_t begin = 0;
        for (size_t j = 1; j < 64; ++j)
            if (frame.waveform[j-1] <= 0 && frame.waveform[j] > 0) { begin = j; break; }
        for (size_t j = 0; j < 32; j += 4) {
            QVector4D v;
            for (size_t k = 0; k < 4; ++k) {
                const auto i = begin + (j+k)*4;
                v[int(k)] = (frame.waveform[i]+frame.waveform[i+1]+frame.waveform[i+2]+frame.waveform[i+3])*.25f;
            }
            trace << QVariant::fromValue(v);
        }
    }
public:
    explicit MusicAnalysis(vlc_player_t* player)
        : backend(vlc::addons::AddonNativePlayerAnalysis::create(player)->backend())
    {
        backend.setActivity(true);
    }
    ~MusicAnalysis() { backend.setActivity(false); }

    QVariantList sample(bool scope)
    {
        const auto point = backend.snapshot();
        if (!point.epoch || point.timeUs < 0) return {};
        if (epoch != point.epoch)
        {
            if (retry.isValid() && retry.elapsed() < 500) return {};
            backend.stopAnalysis();
            fft.reset(point.epoch);
            fft.setActive(true);
            if (!backend.startAnalysis(&fft, point.epoch)) { retry.start(); return {}; }
            retry.invalidate();
            epoch = point.epoch;
            last = lastBeat = -1;
            averageFlux = previousBass = 0;
            levels = {};
            bins.fill(0);
            uniforms.clear();
        }
        Analysis::Frame frame;
        if (!fft.frameAt(epoch, point.timeUs, &frame)) return {};
        if (sequence != frame.sequence)
        {
            sequence = frame.sequence;
            analyze(frame);
        }
        return scope ? uniforms + trace : uniforms;
    }
};

/*
 * es_audio_wav_test - headless engine-sim audio spike (M0/M1).
 *
 * Renders a few seconds of engine audio at a fixed RPM/throttle through the
 * es_audio C API and writes a mono 16-bit 44.1 kHz WAV. Used to verify that
 * the dyno RPM lock drives the synthesizer and that timbre/level respond to
 * throttle, without starting TORCS.
 *
 * Usage:
 *   es-audio-wav-test <main.mr> <out.wav> [rpm=3500] [throttle=0.6] [seconds=4]
 *
 * Run from the build/ directory so the compiler's "../es" search path resolves
 * to the repository script library, e.g.:
 *   ./es-audio-wav-test ../assets/main.mr /tmp/out.wav 3000 0.6 4
 */

#include "../include/es_audio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

namespace {

constexpr int kSampleRate = 44100;
constexpr int kChunkFrames = 2048;

void drain(es_audio_engine *engine, std::vector<int16_t> *out) {
    int16_t chunk[kChunkFrames];
    for (;;) {
        const int n = es_audio_read_s16(engine, chunk, kChunkFrames);
        if (n <= 0) break;
        out->insert(out->end(), chunk, chunk + n);
        if (n < kChunkFrames) break;  // drained everything currently available
    }
}

void discard(es_audio_engine *engine) {
    int16_t chunk[kChunkFrames];
    for (;;) {
        const int n = es_audio_read_s16(engine, chunk, kChunkFrames);
        if (n <= 0) break;
    }
}

void writeWav(const char *path, const std::vector<int16_t> &samples) {
    FILE *f = std::fopen(path, "wb");
    if (!f) {
        std::perror("fopen wav");
        std::exit(1);
    }

    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    const uint32_t riffSize = 36 + dataBytes;

    auto writeU32 = [&](uint32_t v) { std::fwrite(&v, sizeof(v), 1, f); };
    auto writeU16 = [&](uint16_t v) { std::fwrite(&v, sizeof(v), 1, f); };

    std::fwrite("RIFF", 1, 4, f);
    writeU32(riffSize);
    std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f);
    writeU32(16);                 // PCM chunk size
    writeU16(1);                  // PCM format
    writeU16(1);                  // mono
    writeU32(kSampleRate);
    writeU32(kSampleRate * 2);    // byte rate
    writeU16(2);                  // block align
    writeU16(16);                 // bits per sample
    std::fwrite("data", 1, 4, f);
    writeU32(dataBytes);
    std::fwrite(samples.data(), sizeof(int16_t), samples.size(), f);
    std::fclose(f);
}

}  // namespace

int main(int argc, char **argv) {
    const char *scriptPath = (argc > 1) ? argv[1] : "../assets/main.mr";
    const char *outPath = (argc > 2) ? argv[2] : "es_audio_test.wav";
    const double targetRpm = (argc > 3) ? std::atof(argv[3]) : 3500.0;
    const double throttle = (argc > 4) ? std::atof(argv[4]) : 0.6;
    const double seconds = (argc > 5) ? std::atof(argv[5]) : 4.0;

    es_audio_config config{};
    config.sample_rate = kSampleRate;
    config.channels = 1;
    config.data_dir = nullptr;       // rely on CWD-relative ../es search path
    config.main_script = scriptPath;

    es_audio_engine *engine = es_audio_create(&config);
    if (!engine) {
        std::fprintf(stderr, "es_audio_create failed for %s\n", scriptPath);
        return 2;
    }

    constexpr double dt = 0.01;  // 100 Hz updates, like the TORCS bridge

    // Warm up: let the dyno lock RPM and the synthesizer fill its ring.
    for (int i = 0; i < 120; ++i) {
        es_audio_update(engine, dt, targetRpm, throttle, 0, 1.0, 0.0, 1);
        discard(engine);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    const double measuredRpm = es_audio_get_simulated_rpm(engine);

    std::vector<int16_t> samples;
    samples.reserve(static_cast<size_t>(seconds * kSampleRate));

    const int ticks = static_cast<int>(seconds / dt);
    for (int i = 0; i < ticks; ++i) {
        const auto next =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(10);

        es_audio_update(engine, dt, targetRpm, throttle, 0, 1.0, 0.0, 1);
        drain(engine, &samples);

        std::this_thread::sleep_until(next);
    }

    // Final drain.
    drain(engine, &samples);

    writeWav(outPath, samples);

    double peak = 0.0;
    double sumSq = 0.0;
    for (int16_t s : samples) {
        const double v = s / 32768.0;
        peak = std::max(peak, std::abs(v));
        sumSq += v * v;
    }
    const double rms = std::sqrt(sumSq / std::max<size_t>(1, samples.size()));
    const double duration = static_cast<double>(samples.size()) / kSampleRate;

    std::printf("script=%s\n", scriptPath);
    std::printf("target_rpm=%.0f measured_rpm=%.1f\n", targetRpm, measuredRpm);
    std::printf("throttle=%.2f duration=%.2fs samples=%zu\n",
                throttle, duration, samples.size());
    std::printf("peak=%.4f rms=%.4f\n", peak, rms);
    std::printf("wrote %s\n", outPath);

    es_audio_destroy(engine);
    return 0;
}

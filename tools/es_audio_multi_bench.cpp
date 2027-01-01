/*
 * es_audio_multi_bench - multi-instance CPU/LOD benchmark (M4).
 *
 * Creates N independent headless engine-sim engines in one process and
 * steps them at a 100 Hz real-time cadence, draining PCM like the TORCS
 * bridge does. Reports total process CPU (all synthesizer threads included),
 * average cores per engine and whether every instance keeps the target RPM.
 *
 * Run from the build/ directory so the default ../assets and ../es paths
 * resolve:
 *   ./es-audio-multi-bench [N=1] [seconds=8] [rpm=3500] [script=../assets/main.mr]
 *
 * Example:
 *   for n in 1 2 4 8; do ./es-audio-multi-bench $n 8 3500; done
 */

#include "../include/es_audio.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <sys/resource.h>

namespace {

double processCpuSeconds() {
    struct rusage ru {};
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6
         + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
}

}  // namespace

int main(int argc, char **argv) {
    const int nEngines = (argc > 1) ? std::atoi(argv[1]) : 1;
    const double seconds = (argc > 2) ? std::atof(argv[2]) : 8.0;
    const double targetRpm = (argc > 3) ? std::atof(argv[3]) : 3500.0;
    const char *script = (argc > 4) ? argv[4] : "../assets/main.mr";

    if (nEngines <= 0 || seconds <= 0.0) {
        std::fprintf(stderr, "usage: %s [N>=1] [seconds>0] [rpm] [script]\n",
                     argv[0]);
        return 2;
    }

    es_audio_config cfg{};
    cfg.sample_rate = 44100;
    cfg.channels = 1;
    cfg.data_dir = nullptr;  // rely on CWD-relative ../assets and ../es
    cfg.main_script = script;

    std::vector<es_audio_engine *> engines;
    engines.reserve(nEngines);
    for (int i = 0; i < nEngines; ++i) {
        es_audio_engine *e = es_audio_create(&cfg);
        if (e == nullptr) {
            std::fprintf(stderr, "es_audio_create failed for instance %d\n", i);
            for (es_audio_engine *x : engines) es_audio_destroy(x);
            return 3;
        }
        engines.push_back(e);
    }

    constexpr double dt = 0.01;
    int16_t pcm[1024];

    auto stepAll = [&]() {
        for (es_audio_engine *e : engines) {
            es_audio_update(e, dt, targetRpm, 0.8 /*throttle*/,
                            0 /*gear*/, 1.0 /*clutch*/, 0.0 /*speed*/, 1);
            es_audio_read_s16(e, pcm, 1024);  // drain like the OpenAL refill
        }
    };

    // ~1 s warm-up: dyno lock + synthesizer ring fill, outside measurement.
    for (int i = 0; i < 100; ++i) {
        stepAll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    const double cpuStart = processCpuSeconds();
    const auto wallStart = std::chrono::steady_clock::now();

    const int ticks = static_cast<int>(seconds / dt);
    for (int i = 0; i < ticks; ++i) {
        const auto next =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(10);
        stepAll();
        std::this_thread::sleep_until(next);
    }

    const auto wallEnd = std::chrono::steady_clock::now();
    const double cpuEnd = processCpuSeconds();
    const double wall =
        std::chrono::duration<double>(wallEnd - wallStart).count();
    const double cpu = cpuEnd - cpuStart;

    double rpmMin = 1e9, rpmMax = -1e9;
    bool allLocked = true;
    for (es_audio_engine *e : engines) {
        const double r = es_audio_get_simulated_rpm(e);
        rpmMin = std::min(rpmMin, r);
        rpmMax = std::max(rpmMax, r);
        if (r < targetRpm * 0.97 || r > targetRpm * 1.03) allLocked = false;
    }

    // cpu/(simulated seconds * engines) is the real cost per engine-second,
    // independent of the loop falling behind real-time. wall/seconds > 1
    // means the sequential step loop could not hold the 100 Hz cadence.
    const double cpuPerEngineSimSecond = cpu / (seconds * nEngines);
    const double realtimeFactor = wall / seconds;
    std::printf(
        "N=%d sim=%.1fs rpm=%.0f | wall=%.2fs (x%.2f realtime) cpu=%.2fs "
        "| %.3f cpu-s per engine-sim-s | rpm_min=%.0f rpm_max=%.0f locked=%s\n",
        nEngines, seconds, targetRpm, wall, realtimeFactor, cpu,
        cpuPerEngineSimSecond, rpmMin, rpmMax, allLocked ? "yes" : "NO");

    for (es_audio_engine *e : engines) es_audio_destroy(e);
    return allLocked ? 0 : 1;
}

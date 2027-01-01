/*
 * es_audio_dyno_map - offline dynamometer torque curve extraction (route A).
 *
 * Runs an engine-sim script at a grid of locked RPM values (the headless dyno
 * hold already used by the audio bridge), settles each cell, then averages the
 * Dynamometer reaction torque over a measurement window. Writes a CSV:
 *
 *   rpm,torque_raw_Nm,power_kW
 *
 * The torque is the RAW Dynamometer::getTorque() value (see es_audio.h): its
 * sign/scale are checked against a known engine and normalised by the curve
 * conversion script (tools/torcs_apply_torque_curve.py).
 *
 * Usage (run from the build/ directory so ../assets and ../es resolve):
 *   es-audio-dyno-map <main.mr> <out.csv> \
 *       [rpm_min=1000] [rpm_max=10000] [rpm_step=250] [throttle=1.0]
 *
 * The tool steps the simulation as fast as the audio ring allows; it does not
 * sleep. Each RPM cell gets SETTLE_TICKS + AVG_TICKS of dt=0.01 updates.
 */

#include "../include/es_audio.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
constexpr double DT = 0.01;
constexpr int SETTLE_TICKS = 200;  // 2.0 s simulated: throttle/rpm transients
constexpr int AVG_TICKS = 100;     // 1.0 s simulated averaging window
constexpr int DRAIN_FRAMES = 2048;
}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr,
                     "usage: %s <main.mr> <out.csv> "
                     "[rpm_min=1000] [rpm_max=10000] [rpm_step=250] "
                     "[throttle=1.0]\n",
                     argv[0]);
        return 2;
    }

    const char *scriptPath = argv[1];
    const char *outPath = argv[2];
    const double rpmMin = (argc > 3) ? std::atof(argv[3]) : 1000.0;
    const double rpmMax = (argc > 4) ? std::atof(argv[4]) : 10000.0;
    const double rpmStep = (argc > 5) ? std::atof(argv[5]) : 250.0;
    const double throttle = (argc > 6) ? std::atof(argv[6]) : 1.0;

    if (!(rpmStep > 0.0) || rpmMax < rpmMin) {
        std::fprintf(stderr, "invalid RPM range/step\n");
        return 2;
    }

    es_audio_config config{};
    config.sample_rate = ES_AUDIO_DEFAULT_SAMPLE_RATE;
    config.channels = 1;
    config.data_dir = nullptr;  // rely on build/ CWD-relative ../assets, ../es
    config.main_script = scriptPath;

    es_audio_engine *engine = es_audio_create(&config);
    if (engine == nullptr) {
        std::fprintf(stderr, "es_audio_create failed for %s\n", scriptPath);
        return 3;
    }

    // Crank + light the engine and let it free-run once: forcing dyno hold
    // from a cold, un-started state measures motoring losses instead of
    // fired-engine torque.
    std::fprintf(stderr, "starting engine (starter + free-run)...\n");
    es_audio_startup(engine);

    std::FILE *csv = std::fopen(outPath, "w");
    if (csv == nullptr) {
        std::perror("fopen out.csv");
        es_audio_destroy(engine);
        return 4;
    }
    std::fprintf(csv, "rpm,torque_filtered_Nm,torque_raw_Nm,power_kW\n");

    int16_t drain[DRAIN_FRAMES];
    const int cellCount = static_cast<int>((rpmMax - rpmMin) / rpmStep + 0.5) + 1;

    std::printf("mapping %s -> %s (%d cells, %.0f..%.0f step %.0f, thr %.2f)\n",
                scriptPath, outPath, cellCount, rpmMin, rpmMax, rpmStep, throttle);

    for (int cell = 0; cell < cellCount; ++cell) {
        const double rpm = rpmMin + cell * rpmStep;

        auto stepOnce = [&]() {
            es_audio_update(engine, DT, rpm, throttle, 0 /*gear*/,
                            1.0 /*clutch*/, 0.0 /*speed*/, 1 /*ignition*/);
            // Keep the synth output ring drained so fast offline stepping does
            // not stall on a full audio buffer.
            es_audio_read_s16(engine, drain, DRAIN_FRAMES);
        };

        for (int i = 0; i < SETTLE_TICKS; ++i) stepOnce();

        double filteredSum = 0.0;
        double rawSum = 0.0;
        for (int i = 0; i < AVG_TICKS; ++i) {
            stepOnce();
            filteredSum += es_audio_get_filtered_dyno_torque(engine);
            rawSum += es_audio_get_dyno_torque(engine);
        }
        const double torque = filteredSum / AVG_TICKS;
        const double rawTorque = rawSum / AVG_TICKS;
        const double powerKw = torque * rpm * (2.0 * 3.14159265358979323846 / 60.0) / 1000.0;

        std::fprintf(csv, "%.1f,%.3f,%.3f,%.3f\n", rpm, torque, rawTorque, powerKw);
        std::printf("  %6.0f rpm  filt=%9.2f  raw=%9.2f   power=%7.1f kW\n",
                    rpm, torque, rawTorque, powerKw);
        std::fflush(csv);
    }

    std::fclose(csv);
    es_audio_destroy(engine);
    std::printf("wrote %s\n", outPath);
    return 0;
}

/*
 * es_audio - headless engine-sim audio core, C ABI implementation.
 *
 * Mirrors the bootstrap/frame sequence of EngineSimApplication without the
 * delta-studio window/GL/audio-device layer: script compile -> simulator ->
 * dyno RPM lock -> per-frame physics + synthesizer -> PCM ring.
 */

#include "../include/es_audio.h"

#include "../scripting/include/compiler.h"

#include "../include/dynamometer.h"
#include "../include/engine.h"
#include "../include/exhaust_system.h"
#include "../include/impulse_response.h"
#include "../include/simulator.h"
#include "../include/transmission.h"
#include "../include/units.h"
#include "../include/vehicle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kMinFrameDt = 1.0 / 200.0;
constexpr double kMaxFrameDt = 1.0 / 30.0;

double clampDt(double dt) {
    if (dt < kMinFrameDt) return kMinFrameDt;
    if (dt > kMaxFrameDt) return kMaxFrameDt;
    return dt;
}

// Minimal PCM16 WAV reader for the impulse-response files shipped with the
// engine scripts (mono 44.1 kHz). Supports mono/stereo 16-bit PCM; stereo is
// down-mixed to mono. Returns an empty vector on any unsupported format.
std::vector<int16_t> readWavPcm16Mono(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};

    char riff[4], wave[4];
    uint32_t riffSize = 0;
    file.read(riff, 4);
    file.read(reinterpret_cast<char *>(&riffSize), 4);
    file.read(wave, 4);
    if (std::string(riff, 4) != "RIFF" || std::string(wave, 4) != "WAVE") {
        return {};
    }

    uint16_t channels = 1;
    uint16_t bitsPerSample = 16;
    uint16_t audioFormat = 1;
    std::vector<int16_t> mono;

    while (file) {
        char chunkId[4];
        uint32_t chunkSize = 0;
        file.read(chunkId, 4);
        file.read(reinterpret_cast<char *>(&chunkSize), 4);
        if (!file) break;

        const std::string id(chunkId, 4);
        if (id == "fmt ") {
            file.read(reinterpret_cast<char *>(&audioFormat), 2);
            file.read(reinterpret_cast<char *>(&channels), 2);
            uint32_t sampleRate = 0, byteRate = 0;
            uint16_t blockAlign = 0;
            file.read(reinterpret_cast<char *>(&sampleRate), 4);
            file.read(reinterpret_cast<char *>(&byteRate), 4);
            file.read(reinterpret_cast<char *>(&blockAlign), 2);
            file.read(reinterpret_cast<char *>(&bitsPerSample), 2);
            // Skip any fmt extension bytes.
            const std::streamoff remaining =
                static_cast<std::streamoff>(chunkSize) - 16;
            if (remaining > 0) file.seekg(remaining, std::ios::cur);
        } else if (id == "data") {
            if (audioFormat != 1 || bitsPerSample != 16) return {};
            const size_t frameBytes = static_cast<size_t>(channels) * 2;
            const size_t frameCount = chunkSize / frameBytes;
            mono.resize(frameCount);
            for (size_t i = 0; i < frameCount; ++i) {
                int32_t sum = 0;
                for (uint16_t c = 0; c < channels; ++c) {
                    int16_t sample = 0;
                    file.read(reinterpret_cast<char *>(&sample), 2);
                    sum += sample;
                }
                mono[i] = static_cast<int16_t>(sum / channels);
            }
            break;
        } else {
            file.seekg(chunkSize + (chunkSize & 1), std::ios::cur);
        }
    }

    return mono;
}
}  // namespace

struct es_audio_engine {
    Simulator *sim = nullptr;
    Engine *engine = nullptr;
    Vehicle *vehicle = nullptr;
    Transmission *transmission = nullptr;
    int sampleRate = ES_AUDIO_DEFAULT_SAMPLE_RATE;
    double smoothedThrottle = 0.0;
};

extern "C" {

es_audio_engine *es_audio_create(const es_audio_config *config) {
    int sampleRate = ES_AUDIO_DEFAULT_SAMPLE_RATE;
    const char *dataDir = nullptr;
    const char *mainScript = nullptr;

    if (config != nullptr) {
        if (config->sample_rate > 0) sampleRate = config->sample_rate;
        dataDir = config->data_dir;
        mainScript = config->main_script;
    }

    // Let the piranha compiler resolve "engine_sim.mr" from an absolute data
    // directory even when the host working directory is unrelated.
    if (dataDir != nullptr && dataDir[0] != '\0') {
        const std::string scriptPath = std::string(dataDir) + "/es";
        setenv("ES_SCRIPT_PATH", scriptPath.c_str(), 1);
    }

    std::string scriptPath;
    if (mainScript != nullptr && mainScript[0] != '\0') {
        scriptPath = mainScript;
    } else if (dataDir != nullptr && dataDir[0] != '\0') {
        scriptPath = std::string(dataDir) + "/assets/main.mr";
    } else {
        // Development default: callers run from the build/ directory, where
        // the hard-coded "../es" search path and "../assets" both resolve.
        scriptPath = "../assets/main.mr";
    }

    auto *handle = new es_audio_engine();
    handle->sampleRate = sampleRate;

    es_script::Compiler compiler;
    compiler.initialize();

    const bool compiled = compiler.compile(scriptPath.c_str());
    if (!compiled) {
        compiler.destroy();
        delete handle;
        return nullptr;
    }

    const es_script::Compiler::Output output = compiler.execute();
    handle->engine = output.engine;
    handle->vehicle = output.vehicle;
    handle->transmission = output.transmission;
    compiler.destroy();

    if (handle->engine == nullptr || handle->vehicle == nullptr ||
        handle->transmission == nullptr) {
        delete handle;
        return nullptr;
    }

    handle->sim = handle->engine->createSimulator(
        handle->vehicle, handle->transmission);
    if (handle->sim == nullptr) {
        delete handle;
        return nullptr;
    }

    handle->sim->setSimulationFrequency(
        handle->engine->getSimulationFrequency());

    // The dynamometer acts as a crank-speed servo: lock it to the externally
    // supplied RPM. The interactive app uses the same m_dyno hold path.
    handle->sim->m_dyno.m_enabled = true;
    handle->sim->m_dyno.m_hold = true;

    // Load the exhaust impulse responses into the synthesizer's convolution
    // filters. Without these the convolution filters have no kernel and the
    // audio thread crashes in ConvolutionFilter::f. Mirrors the app's loop.
    const int exhaustCount = handle->engine->getExhaustSystemCount();
    for (int i = 0; i < exhaustCount; ++i) {
        ExhaustSystem *exhaust = handle->engine->getExhaustSystem(i);
        ImpulseResponse *ir = exhaust != nullptr ? exhaust->getImpulseResponse()
                                                 : nullptr;

        std::vector<int16_t> irSamples;
        float irVolume = 1.0f;

        if (ir != nullptr) {
            irVolume = static_cast<float>(ir->getVolume());
            const std::string filename = ir->getFilename();

            // The script node normally yields a path relative to the .mr unit
            // (absolute when the search path is absolute). Try it as-is, then
            // a few data-dir-relative fallbacks for hosts whose CWD differs.
            std::vector<std::string> candidates;
            candidates.push_back(filename);
            if (dataDir != nullptr && dataDir[0] != '\0') {
                candidates.push_back(std::string(dataDir) + "/" + filename);
                const std::string base =
                    filename.substr(filename.find_last_of("/\\") + 1);
                candidates.push_back(std::string(dataDir) + "/es/sound-library/" + base);
            }

            for (const std::string &candidate : candidates) {
                irSamples = readWavPcm16Mono(candidate);
                if (!irSamples.empty()) break;
            }
        }

        // Always initialise the convolution filter with a valid kernel: an
        // empty IR would leave null shift/impulse buffers and crash the
        // synthesizer thread in ConvolutionFilter::f. A single full-scale
        // impulse is a neutral passthrough-ish fallback.
        static const int16_t kDefaultIr[1] = {32767};
        if (irSamples.empty()) {
            handle->sim->synthesizer().initializeImpulseResponse(
                kDefaultIr, 1, 1.0f, i);
        } else {
            handle->sim->synthesizer().initializeImpulseResponse(
                irSamples.data(),
                static_cast<unsigned int>(irSamples.size()),
                irVolume,
                i);
        }
    }

    // Start the synthesizer's own rendering thread (same as the app).
    handle->sim->startAudioRenderingThread();

    return handle;
}

void es_audio_destroy(es_audio_engine *engine) {
    if (engine == nullptr) return;

    if (engine->sim != nullptr) {
        // Stops the audio thread, resets the physics system and destroys the
        // synthesizer (mirrors EngineSimApplication::loadEngine replacement).
        engine->sim->releaseSimulation();
        delete engine->sim;
    }

    delete engine->vehicle;
    delete engine->transmission;

    if (engine->engine != nullptr) {
        engine->engine->destroy();
        delete engine->engine;
    }

    delete engine;
}

void es_audio_startup(es_audio_engine *engine) {
    if (engine == nullptr || engine->sim == nullptr || engine->engine == nullptr) {
        return;
    }

    engine->engine->getIgnitionModule()->m_enabled = true;
    engine->engine->setSpeedControl(1.0);

    // Free the dyno and use the separate starter motor, mirroring the S-key
    // sequence in engine_sim_application.cpp.
    engine->sim->m_dyno.m_enabled = false;
    engine->sim->m_dyno.m_hold = false;
    engine->sim->m_starterMotor.m_enabled = true;

    auto run = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            engine->sim->startFrame(0.01);
            while (engine->sim->simulateStep()) {}
            engine->sim->endFrame();
        }
    };

    run(100);  // ~1.0 s cranking
    engine->sim->m_starterMotor.m_enabled = false;
    run(250);  // ~2.5 s WOT free-run: engine lights and climbs to its range
}

void es_audio_update(es_audio_engine *engine,
                     double dt,
                     double rpm,
                     double throttle01,
                     int gear,
                     double clutch01,
                     double speedMs,
                     int ignition) {
    (void)gear;       // v2: transmission coupling
    (void)clutch01;   // v2
    (void)speedMs;    // v2

    if (engine == nullptr || engine->sim == nullptr || engine->engine == nullptr) {
        return;
    }

    dt = clampDt(dt);

    if (ignition >= 0) {
        engine->engine->getIgnitionModule()->m_enabled = (ignition != 0);
    }

    // RPM (rev/min) -> crank angular velocity (rad/s).
    const double targetAngularVelocity = rpm * (2.0 * kPi / 60.0);
    engine->sim->m_dyno.m_enabled = true;
    engine->sim->m_dyno.m_hold = true;
    engine->sim->m_dyno.m_rotationSpeed = targetAngularVelocity;

    // Throttle with the same 0.5 exponential smoothing used by the app.
    const double targetThrottle = std::clamp(throttle01, 0.0, 1.0);
    engine->smoothedThrottle =
        targetThrottle * 0.5 + engine->smoothedThrottle * 0.5;
    engine->engine->setSpeedControl(engine->smoothedThrottle);

    // Advance the physical simulation by dt (startFrame computes the number
    // of fixed substeps; simulateStep runs them; endFrame closes the audio
    // input block for the synthesizer thread).
    engine->sim->startFrame(dt);
    while (engine->sim->simulateStep()) {
        // step performed inside simulateStep()
    }
    engine->sim->endFrame();
}

int es_audio_read_s16(es_audio_engine *engine, int16_t *out, int maxFrames) {
    if (engine == nullptr || engine->sim == nullptr || out == nullptr ||
        maxFrames <= 0) {
        return 0;
    }
    return engine->sim->readAudioOutput(maxFrames, out);
}

double es_audio_get_simulated_rpm(es_audio_engine *engine) {
    if (engine == nullptr || engine->sim == nullptr) return 0.0;
    // Simulator::filteredEngineSpeed() is already in RPM (it is filtered from
    // Engine::getRpm(), which converts crank angular velocity internally).
    return engine->sim->filteredEngineSpeed();
}

double es_audio_get_dyno_torque(es_audio_engine *engine) {
    if (engine == nullptr || engine->sim == nullptr) return 0.0;
    // Raw Dynamometer constraint force; sign depends on crank rotation and is
    // normalised by the offline mapping tool after a calibration check.
    return engine->sim->m_dyno.getTorque();
}

double es_audio_get_filtered_dyno_torque(es_audio_engine *engine) {
    if (engine == nullptr || engine->sim == nullptr) return 0.0;
    return engine->sim->getFilteredDynoTorque();
}

}  // extern "C"

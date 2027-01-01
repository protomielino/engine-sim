#ifndef ES_AUDIO_H
#define ES_AUDIO_H

/*
 * es_audio - headless engine-sim synthesizer for external simulators.
 *
 * This is a stable C ABI around the engine-sim physics + synthesizer core.
 * It intentionally has no dependency on delta-studio / SDL / OpenGL / OpenAL:
 * the host (e.g. the TORCS sound module) only feeds vehicle state and reads
 * mono 16-bit PCM at a fixed sample rate.
 *
 * Typical host loop (called ~100 Hz, or once per rendered frame):
 *   es_audio_update(engine, dt, rpm, throttle, gear, clutch, speed, ignition);
 *   n = es_audio_read_s16(engine, buffer, frames);   // drain produced audio
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ES_AUDIO_DEFAULT_SAMPLE_RATE 44100

typedef struct es_audio_engine es_audio_engine;

typedef struct {
    /* Output sample rate. The engine-sim synthesizer currently renders at
     * 44100 Hz; other values are reserved (resampling may be added later).
     * 0 selects the default. */
    int sample_rate;

    /* Output channel count. The current synthesizer output is mono; 0/1
     * select mono. Values >1 are reserved. */
    int channels;

    /* Root directory containing the script library in <data_dir>/es and the
     * engine scripts in <data_dir>/assets. When set, <data_dir>/es is added
     * to the script search path via ES_SCRIPT_PATH. May be NULL if the host
     * runs with a working directory where the relative "es/" path resolves. */
    const char *data_dir;

    /* Explicit entry script (e.g. ".../assets/main.mr" or a generated engine
     * wrapper). If NULL, <data_dir>/assets/main.mr is used; if data_dir is
     * also NULL, "assets/main.mr" relative to the current working directory. */
    const char *main_script;
} es_audio_config;

/* Create and start the headless engine. Returns NULL on failure (details are
 * written to stderr / error_log.log in the working directory). */
es_audio_engine *es_audio_create(const es_audio_config *config);

/* Stop the audio thread and release all engine/script objects. */
void es_audio_destroy(es_audio_engine *engine);

/*
 * Start the modelled engine like the interactive app: enable ignition, run the
 * starter motor for ~1 s with the dyno free, then let it free-run at WOT for
 * ~2.5 s. Required before dyno torque mapping: forcing the dyno hold from the
 * first frame leaves the crank dragged but the combustion state unsettled,
 * which makes dyno reaction torque read like motoring/friction. After this
 * call the normal es_audio_update() dyno-hold path gives fired-engine torque.
 * Safe to call once after es_audio_create().
 */
void es_audio_startup(es_audio_engine *engine);

/*
 * Advance the simulation by dt seconds and apply the current vehicle state.
 *
 *   rpm         engine speed in revolutions/minute (drives the dyno RPM lock)
 *   throttle01  accelerator position 0..1 (maps to the speed control)
 *   gear        current gear (reserved for v2; currently unused)
 *   clutch01    clutch position 0..1 (reserved for v2; currently unused)
 *   speed_ms    vehicle speed in m/s (reserved for v2; currently unused)
 *   ignition    0 = ignition off, non-zero = on; pass -1 to leave unchanged
 *
 * dt is clamped to [1/200, 1/30] like the interactive application.
 */
void es_audio_update(es_audio_engine *engine,
                     double dt,
                     double rpm,
                     double throttle01,
                     int gear,
                     double clutch01,
                     double speed_ms,
                     int ignition);

/*
 * Read up to max_frames mono signed-16-bit samples. Returns the number of
 * REAL samples written. Samples beyond the returned count are not valid (the
 * internal buffer is zero-padded, but the return value tells the caller how
 * much was actually produced). Never blocks: if the synth buffer is empty it
 * returns 0.
 */
int es_audio_read_s16(es_audio_engine *engine, int16_t *out, int max_frames);

/* Current engine RPM as simulated by engine-sim (for diagnostics). */
double es_audio_get_simulated_rpm(es_audio_engine *engine);

/*
 * Dynamometer reaction torque at the crankshaft, in the engine-sim internal
 * torque unit (expected N.m after the units:: conversion), with the raw sign
 * of Dynamometer::getTorque(). In a dyno-hold steady state this is the engine
 * output torque available at the locked RPM. Intended for offline curve
 * mapping (tools/es_audio_dyno_map); call after several settled updates.
 */
double es_audio_get_dyno_torque(es_audio_engine *engine);

/* Cycle-averaged dyno torque (Simulator 512-sample angular buffer). This is
 * the same filtered value the interactive app uses for power/clutch logic and
 * is steadier than the raw instantaneous get_dyno_torque(). Same raw sign
 * convention; normalise sign/scale in the mapping tool if needed. */
double es_audio_get_filtered_dyno_torque(es_audio_engine *engine);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* ES_AUDIO_H */

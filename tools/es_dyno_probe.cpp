/*
 * es_dyno_probe - diagnostica della coppia dyno e dell'avviamento motore.
 *
 * Usa direttamente le classi core (stessa sequenza di es_audio_c.cpp) ma
 * controlla starter e dyno come fa l'app interattiva, per capire perche' la
 * coppia letta in hold dal tool dyno-map appare come una reazione di
 * trascinamento. Non avvia il thread audio ne' carica le IR: qui interessa
 * solo la fisica/albero.
 *
 * Uso (dalla build/):
 *   ./es-dyno-probe ../assets/.torcs_bridge_main.mr [hold_rpm=5000]
 */

#include "../scripting/include/compiler.h"

#include "engine.h"
#include "simulator.h"
#include "transmission.h"
#include "vehicle.h"
#include "units.h"

#include <cmath>
#include <cstdio>

int main(int argc, char **argv) {
    const char *script = (argc > 1) ? argv[1] : "../assets/main.mr";
    const double holdRpm = (argc > 2) ? std::atof(argv[2]) : 5000.0;
    constexpr double DT = 0.01;

    es_script::Compiler compiler;
    compiler.initialize();
    if (!compiler.compile(script)) {
        std::fprintf(stderr, "compile failed: %s\n", script);
        return 2;
    }
    es_script::Compiler::Output out = compiler.execute();
    Engine *engine = out.engine;
    Vehicle *vehicle = out.vehicle;
    Transmission *transmission = out.transmission;
    if (!engine || !vehicle || !transmission) {
        std::fprintf(stderr, "script output incomplete\n");
        return 2;
    }

    Simulator *sim = engine->createSimulator(vehicle, transmission);
    sim->setSimulationFrequency(engine->getSimulationFrequency());

    // Same ignition enable that es_audio_update() applies in the bridge.
    engine->getIgnitionModule()->m_enabled = true;

    auto step = [&](int n) {
        for (int i = 0; i < n; ++i) {
            sim->startFrame(DT);
            while (sim->simulateStep()) {}
            sim->endFrame();
        }
    };

    std::printf("== FASE 1: avviamento con starter per 1.0 s, dyno libero ==\n");
    sim->m_dyno.m_enabled = false;
    sim->m_dyno.m_hold = false;
    sim->m_starterMotor.m_enabled = true;
    engine->setSpeedControl(1.0);
    for (int i = 0; i < 100; ++i) {
        step(1);
        if (i % 20 == 19)
            std::printf("  t=%.2f rpm=%7.0f starter=on\n",
                        (i + 1) * DT, sim->filteredEngineSpeed());
    }
    sim->m_starterMotor.m_enabled = false;

    std::printf("== FASE 2: free-run WOT 3.0 s (nessun dyno) ==\n");
    for (int i = 0; i < 300; ++i) {
        engine->setSpeedControl(1.0);
        step(1);
        if (i % 30 == 29)
            std::printf("  t=%.2f rpm=%7.0f\n",
                        1.0 + (i + 1) * DT, sim->filteredEngineSpeed());
    }

    std::printf("== FASE 3: dyno HOLD a %.0f rpm, WOT, 3.0 s ==\n", holdRpm);
    sim->m_dyno.m_enabled = true;
    sim->m_dyno.m_hold = true;
    sim->m_dyno.m_rotationSpeed = units::rpm(holdRpm);
    for (int i = 0; i < 300; ++i) {
        engine->setSpeedControl(1.0);
        step(1);
        if (i % 50 == 49)
            std::printf("  t=%.2f rpm=%7.0f dynoRaw=%9.2f dynoFilt=%9.2f\n",
                        (i + 1) * DT, sim->filteredEngineSpeed(),
                        sim->m_dyno.getTorque(), sim->getFilteredDynoTorque());
    }

    std::printf("== FASE 4: dyno HOLD %.0f rpm, throttle 0, 1.5 s ==\n", holdRpm);
    engine->setSpeedControl(0.0);
    for (int i = 0; i < 150; ++i) {
        step(1);
        if (i % 50 == 49)
            std::printf("  t=%.2f rpm=%7.0f dynoRaw=%9.2f dynoFilt=%9.2f\n",
                        (i + 1) * DT, sim->filteredEngineSpeed(),
                        sim->m_dyno.getTorque(), sim->getFilteredDynoTorque());
    }

    std::printf("probe done\n");
    return 0;
}

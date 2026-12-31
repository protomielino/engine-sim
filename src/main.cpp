#include "../include/engine_sim_application.h"

static void RunEngineSim(void *instance, ysContextObject::DeviceAPI api) {
    EngineSimApplication application;
    application.initialize(instance, api);
    application.run();
    application.destroy();
}

#if defined(_WIN32)
int WINAPI WinMain(
    _In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPSTR lpCmdLine,
    _In_ int nCmdShow)
{
    (void)nCmdShow;
    (void)lpCmdLine;
    (void)hPrevInstance;

    RunEngineSim(static_cast<void *>(&hInstance),
                 ysContextObject::DeviceAPI::DirectX11);

    return 0;
}
#else
int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    // The Linux build uses the SDL window/input/audio backends and the
    // OpenGL 4.x device (GLSL shaders are #version 420).
    RunEngineSim(nullptr, ysContextObject::DeviceAPI::OpenGL4_0);

    return 0;
}
#endif

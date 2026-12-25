#include "../include/engine_sim_application.h"

#include <SDL_main.h>  // WinMain on Windows

#include <cstdio>
#include <cstdlib>
#include <cstring>

static const char *Usage =
    "usage: engine-sim-app [engine.mr] [options]\n"
    "  engine.mr           a script with a main node (default: assets/main.mr)\n"
    "  --frames N          draw N frames, then exit\n"
    "  --start             ignition on and the starter held until the engine runs\n"
    "  --gas-steps N       steps of the gas flow in each simulation step (default: 8; fewer cost less)\n"
    "  --screenshot FILE   write the last frame to FILE (a BMP) on exit; with --frames\n"
    "  --hidden            do not show the window (for tests)\n";

int main(int argc, char *argv[]) {
    EngineSimApplication::Options options;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0) {
            std::fputs(Usage, stdout);
            return 0;
        }
        else if (std::strcmp(arg, "--frames") == 0 && i + 1 < argc) options.frames = std::atoi(argv[++i]);
        else if (std::strcmp(arg, "--gas-steps") == 0 && i + 1 < argc) options.gasSteps = std::atoi(argv[++i]);
        else if (std::strcmp(arg, "--screenshot") == 0 && i + 1 < argc) options.screenshot = argv[++i];
        else if (std::strcmp(arg, "--start") == 0) options.start = true;
        else if (std::strcmp(arg, "--hidden") == 0) options.hidden = true;
        else if (arg[0] != '-') options.script = arg;
        else {
            std::fprintf(stderr, "engine-sim-app: unknown option %s\n%s", arg, Usage);
            return 2;
        }
    }

    EngineSimApplication application;
    if (!application.initialize(options)) {
        std::fprintf(stderr, "engine-sim-app: %s\n", application.getStartupError().c_str());
        return 1;
    }

    application.run();
    application.destroy();

    return 0;
}

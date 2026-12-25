// The torque of an engine script at full throttle, for a host whose cars have a torque curve of their own:
//
//   engine_torque <engine.mr> [--stock <engine.mr>] [--from RPM] [--to RPM] [--step RPM] [--tuning script|on|off]
//
// Prints `torque_curve = [[rpm, Nm], ...]`, and with --stock also `torque_ratio = [[rpm, x], ...]`: this engine's torque
// over the other's. A car keeps its published curve and takes only the ratio, for a part that was changed (an
// exhaust). --tuning: whether the waves in the exhaust pipes act on the cylinders (pipe_tuning of exhaust_system);
// on by default, for that is what a changed pipe does. Speeds past the script's redline are left out; it fails
// when that leaves none.
#include "headless_run.h"

#include "piston_engine_simulator.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Options {
    double from = 1000, to = 8000, step = 500;
    std::string tuning = "on";
};

// The whole of `text` as a number; NaN if it is not one.
double number(const std::string &text) {
    char *end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    return (end != text.c_str() && *end == '\0') ? value : std::nan("");
}

bool measure(const std::string &script, const Options &options, std::vector<double> *rpm, std::vector<double> *torque) {
    for (double speed = options.from; speed <= options.to + 0.5; speed += options.step) {
        // Each speed from a fresh engine: the points don't depend on each other.
        headless::Run run;
        std::string error;
        if (!run.load(script, ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error)) {
            std::fprintf(stderr, "%s: %s\n", script.c_str(), error.c_str());
            return false;
        }
        if (units::rpm(speed) > run.engine()->getRedline()) break;
        if (options.tuning != "script") {
            static_cast<PistonEngineSimulator *>(run.simulator())->setPipeTuning(options.tuning == "on");
        }
        rpm->push_back(speed);
        torque->push_back(run.fullLoadTorque(speed));
    }
    if (torque->empty()) {
        std::fprintf(stderr, "%s: its redline is below %.0f rpm\n", script.c_str(), options.from);
        return false;
    }
    return true;
}

void print(const char *name, const std::vector<double> &rpm, const std::vector<double> &values, const char *format) {
    std::printf("%s = [", name);
    for (size_t i = 0; i < values.size(); ++i) {
        std::printf("%s[%.0f, ", (i > 0) ? ", " : "", rpm[i]);
        std::printf(format, values[i]);
        std::printf("]");
    }
    std::printf("]\n");
}

}  // namespace

int main(int argc, char **argv) {
    std::string script, stock;
    Options options;
    bool valid = argc >= 2 && argc % 2 == 0;
    if (valid) script = argv[1];
    for (int i = 2; valid && i + 1 < argc; i += 2) {
        const std::string option = argv[i], value = argv[i + 1];
        if (option == "--stock") stock = value;
        else if (option == "--from") options.from = number(value);
        else if (option == "--to") options.to = number(value);
        else if (option == "--step") options.step = number(value);
        else if (option == "--tuning") options.tuning = value;
        else valid = false;
    }
    valid = valid && options.from > 0 && options.step > 0 && options.to >= options.from && std::isfinite(options.to)
        && (options.tuning == "on" || options.tuning == "off" || options.tuning == "script");
    if (!valid) {
        std::fprintf(stderr, "usage: %s <engine.mr> [--stock <engine.mr>] [--from RPM] [--to RPM] [--step RPM]\n"
            "    [--tuning script|on|off]\n", argv[0]);
        return 2;
    }

    std::vector<double> rpm, torque;
    if (!measure(script, options, &rpm, &torque)) return 1;
    print("torque_curve", rpm, torque, "%.0f");

    if (!stock.empty()) {
        std::vector<double> stockRpm, stockTorque;
        if (!measure(stock, options, &stockRpm, &stockTorque)) return 1;
        const size_t count = std::min(torque.size(), stockTorque.size());
        std::vector<double> ratio;
        for (size_t i = 0; i < count; ++i) ratio.push_back(stockTorque[i] > 1 ? std::max(torque[i], 0.0) / stockTorque[i] : 1.0);
        print("torque_ratio", rpm, ratio, "%.3f");
    }
    return 0;
}

#include "../include/exhaust_pipes.h"

#include "../include/constants.h"

#include <algorithm>
#include <cmath>

namespace {
    constexpr double kAtmosphere = 101325.0;  // Pa
    constexpr double kGamma = 1.4;
    constexpr double kAirGasConstant = 287.0; // J/(kg K)

    // The sound speed is taken between these temperatures of the gas (K), the tailpipe's being cooler, and follows it
    // slowly (s): over cycles, not pulses.
    constexpr double kColdest = 300.0, kHottest = 1200.0;
    constexpr double kTailpipeCooling = 0.75;
    constexpr double kTemperatureTime = 0.1;

    // A wave's reflections: at a port (its valve mostly shut), and at the open end, where the highest frequencies
    // leave without turning back. Each passage of a pipe costs a little.
    constexpr double kPortReflection = 0.85;
    constexpr double kOpenEndReflection = 0.85;
    constexpr double kOpenEndCutoff = 1500.0;
    constexpr double kPassage = 0.96;

    // A wave moves at the speed of sound plus its gas's own, and faster where it is hotter: by this much per unit of
    // its pressure over the atmosphere's. Within limits.
    constexpr double kSteepening = (kGamma + 1) / (2 * kGamma);
    constexpr double kMostSteepening = 0.4;

    // The strongest wave out of a port, as a Mach number.
    constexpr double kStrongestPort = 0.5;

    // An open end is heard by the volume of gas it moves: the same wave is louder from a wider pipe. The units of step()
    // are those of a wave of this frequency (Hz) from a pipe of this area (m^2).
    constexpr double kReferenceFrequency = 200.0;
    constexpr double kReferenceArea = 81.0E-4;

    // A front can not overtake itself: it becomes a shock, and loses its energy. So a wave's delay changes by no more
    // than this per sample. The highest frequencies die on the way (Hz).
    constexpr double kFastestDelay = 0.3;
    constexpr double kWallCutoff = 1700.0;

    // The hiss of the gas rushing out: the noise of a jet, whose power is (Lighthill)
    //     K x density of the air x U^8 x area / c^5.
    // Its spectrum is broad, about a frequency of `kStrouhal` x U / diameter.
    constexpr double kLighthill = 1.0E-4;
    constexpr double kStrouhal = 0.2;
    constexpr double kAirDensity = 1.2, kAirSoundSpeed = 343.0;

    // The time the mean outflow is averaged over (s).
    constexpr double kMeanFlowTime = 0.02;
}

void ExhaustPipes::Line::initialize(double longestDelay, double sampleRate) {
    m_smoothing = 1 - std::exp(-2 * constants::pi * kWallCutoff / sampleRate);
    m_history.assign(static_cast<size_t>(longestDelay) + 4, 0.0);
    m_write = 0;
    m_last = 0;
    m_delay = -1;
}

double ExhaustPipes::Line::step(double in, double delay, double steepening) {
    m_history[m_write] = in;

    const double sooner = std::clamp(steepening * m_last, -kMostSteepening, kMostSteepening);
    const double wanted = std::clamp(delay / (1.0 + sooner), 0.0, static_cast<double>(m_history.size() - 2));
    m_delay = (m_delay < 0) ? wanted : m_delay + std::clamp(wanted - m_delay, -kFastestDelay, kFastestDelay);
    const double d = m_delay;
    const size_t whole = static_cast<size_t>(d);
    const double part = d - static_cast<double>(whole);

    const size_t size = m_history.size();
    const size_t i0 = (m_write + size - whole) % size;
    const size_t i1 = (i0 + size - 1) % size;
    m_last += m_smoothing * ((1 - part) * m_history[i0] + part * m_history[i1] - m_last);

    m_write = (m_write + 1) % size;
    return m_last;
}

void ExhaustPipes::initialize(const Parameters &params, double sampleRate, uint32_t seed) {
    m_params = params;
    m_sampleRate = sampleRate;
    m_noise.setSeed(seed);

    const size_t n = params.headerLengths.size();
    const double slowest =
        std::sqrt(kGamma * kAirGasConstant * kColdest * kTailpipeCooling) * (1 - kMostSteepening);
    m_down.assign(n, Line());
    m_up.assign(n, Line());
    for (size_t i = 0; i < n; ++i) {
        m_down[i].initialize(params.headerLengths[i] / slowest * sampleRate, sampleRate);
        m_up[i].initialize(params.headerLengths[i] / slowest * sampleRate, sampleRate);
    }
    m_tailDown.initialize(params.tailpipeLength / slowest * sampleRate, sampleRate);
    m_tailUp.initialize(params.tailpipeLength / slowest * sampleRate, sampleRate);

    m_atPort.assign(n, 0.0);
    m_fromCollector.assign(n, 0.0);
    m_arriving.assign(n, 0.0);
    m_atCollector = 0;
    m_reflected = 0;
    m_lastOutflow = 0;
    m_meanFlow = 0;
    m_hiss = 0;
    m_soundSpeed = std::sqrt(kGamma * kAirGasConstant * kColdest);
}

double ExhaustPipes::step(const double *portFlow, double temperature) {
    const size_t n = m_down.size();
    if (n == 0) return 0;

    const double dt = 1.0 / m_sampleRate;
    const double soundSpeed =
        std::sqrt(kGamma * kAirGasConstant * std::clamp(temperature, kColdest, kHottest));
    m_soundSpeed += dt / (kTemperatureTime + dt) * (soundSpeed - m_soundSpeed);
    const double tailSoundSpeed = m_soundSpeed * std::sqrt(kTailpipeCooling);

    // Down the headers to the collector ...
    const double steepening = kSteepening / kAtmosphere;
    double meeting = 0, totalFlow = 0;
    for (size_t i = 0; i < n; ++i) {
        // A flow into a pipe makes a wave of density x sound speed x velocity: gamma x P x Mach number.
        const double mach = portFlow[i] / (m_params.headerArea * m_soundSpeed);
        const double port = kGamma * kAtmosphere * kStrongestPort * std::tanh(mach / kStrongestPort);
        const double delay = m_params.headerLengths[i] / m_soundSpeed * m_sampleRate;
        m_arriving[i] = kPassage * m_down[i].step(port + kPortReflection * m_atPort[i], delay, steepening);
        meeting += m_params.headerArea * m_arriving[i];
        totalFlow += portFlow[i];
    }

    // ... where one pressure holds in all the pipes, and the flows balance ...
    const double tailDelay = m_params.tailpipeLength / tailSoundSpeed * m_sampleRate;
    meeting += m_params.tailpipeArea * m_atCollector;
    const double pressure =
        2 * meeting / (static_cast<double>(n) * m_params.headerArea + m_params.tailpipeArea);
    for (size_t i = 0; i < n; ++i) {
        const double delay = m_params.headerLengths[i] / m_soundSpeed * m_sampleRate;
        m_atPort[i] = kPassage * m_up[i].step(pressure - m_arriving[i], delay, 0);
    }

    // ... and down the tailpipe to its open end.
    const double atEnd = kPassage * m_tailDown.step(pressure - m_atCollector, tailDelay, steepening);
    const double cutoff = 2 * constants::pi * kOpenEndCutoff * dt;
    m_reflected += cutoff / (1 + cutoff) * (-kOpenEndReflection * atEnd - m_reflected);
    m_atCollector = kPassage * m_tailUp.step(m_reflected, tailDelay, 0);

    // The open end sounds by the change of its outflow.
    const double outflow = atEnd - m_reflected;
    const double radiated = (outflow - m_lastOutflow) / (2 * constants::pi * kReferenceFrequency * dt);
    m_lastOutflow = outflow;

    m_meanFlow += dt / (kMeanFlowTime + dt) * (totalFlow - m_meanFlow);
    const double mach = std::clamp(
        m_meanFlow / (m_params.tailpipeArea * tailSoundSpeed) + outflow / (kGamma * kAtmosphere), 0.0, 1.0);
    return m_params.tailpipeArea / kReferenceArea * (radiated + hiss(mach * tailSoundSpeed, tailSoundSpeed));
}

double ExhaustPipes::hiss(double speed, double soundSpeed) {
    const double area = m_params.tailpipeArea;
    const double diameter = std::sqrt(4 * area / constants::pi);
    const double power =
        kLighthill * kAirDensity * std::pow(speed, 8) * area / std::pow(kAirSoundSpeed, 5);

    // Both sounds at one metre: of the jet's power over a sphere; and of a wave of 1 Pa at the reference frequency,
    // which moves the air at the open end by its pressure over the gas's impedance.
    const double jet = std::sqrt(power * kAirDensity * kAirSoundSpeed / (4 * constants::pi));
    const double impedance = kGamma * kAtmosphere / soundSpeed;
    const double wave = kAirDensity * area / impedance * 2 * constants::pi * kReferenceFrequency / (4 * constants::pi);

    // Noise of an rms of 1, before and after its low pass.
    const double cutoff = 2 * constants::pi * 2 * kStrouhal * speed / diameter / m_sampleRate;
    const double a = cutoff / (1 + cutoff);
    m_hiss += a * (std::sqrt(3.0) * m_noise.bipolar() - m_hiss);
    return (a > 0) ? jet / wave * std::sqrt((2 - a) / a) * m_hiss : 0.0;
}

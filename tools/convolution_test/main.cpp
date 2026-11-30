// ConvolutionFilter: the FFT path against the direct form, on the same impulse response.
//   correctness: after kBlock samples of latency the two must match within kMaxRelRms (exit 1 otherwise)
//   speed: samples per second of each path with a 10 000-tap impulse response (the synthesizer's cap)

#include "../../include/convolution_filter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <random>
#include <string>
#include <vector>

// Counts heap allocations, to check that f() allocates nothing once the FFT path is set up.
static size_t g_allocations = 0;
void *operator new(size_t size) {
    ++g_allocations;
    if (void *p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void *operator new[](size_t size) { return operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, size_t) noexcept { std::free(p); }
void operator delete[](void *p, size_t) noexcept { std::free(p); }

namespace {

constexpr double kMaxRelRms = 1e-4;

// Reaches the protected state: forceDirect() keeps the class's own direct form for any impulse response length.
class TestFilter : public ConvolutionFilter {
public:
    static constexpr int block = kBlock;
    void forceDirect() { m_fftTried = true; m_fftReady = false; }
    bool usesFft() const { return m_fftReady; }
};

struct Ir {
    std::string name;
    std::vector<float> taps;
};

std::vector<float> decayingNoise(int taps, uint32_t seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> n(0.0f, 1.0f);
    std::vector<float> h(static_cast<size_t>(taps));
    for (int i = 0; i < taps; ++i) h[size_t(i)] = 0.05f * n(rng) * std::exp(-4.0f * float(i) / float(taps));
    return h;
}

// PCM16 .wav, first channel, cut and scaled the way Synthesizer::initializeImpulseResponse does (volume 1).
bool loadWavIr(const std::string &path, std::vector<float> *out) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    std::vector<unsigned char> d;
    unsigned char buf[65536];
    size_t r;
    while ((r = std::fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + r);
    std::fclose(f);
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) {
        return false;
    }
    auto u16 = [&](size_t o) { return unsigned(d[o]) | unsigned(d[o + 1]) << 8; };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    unsigned channels = 0, bits = 0;
    for (size_t o = 12; o + 8 <= d.size();) {
        const unsigned size = u32(o + 4);
        if (std::memcmp(&d[o], "fmt ", 4) == 0 && o + 24 <= d.size()) {
            if (u16(o + 8) != 1) return false;  // PCM
            channels = u16(o + 10);
            bits = u16(o + 22);
        } else if (std::memcmp(&d[o], "data", 4) == 0) {
            if (channels == 0 || bits != 16) return false;
            const size_t frames = std::min<size_t>(size, d.size() - o - 8) / (2 * channels);
            std::vector<int16_t> s(frames);
            for (size_t i = 0; i < frames; ++i) s[i] = int16_t(u16(o + 8 + i * 2 * channels));
            size_t clipped = 0;
            for (size_t i = 0; i < frames; ++i) {
                if (std::abs(int(s[i])) > 100) clipped = i + 1;
            }
            const size_t count = std::min<size_t>(10000, clipped);
            out->resize(count);
            for (size_t i = 0; i < count; ++i) (*out)[i] = float(s[i]) / INT16_MAX;
            return true;
        }
        o += 8 + size + (size & 1);
    }
    return false;
}

void setIr(ConvolutionFilter &f, const std::vector<float> &h) {
    f.initialize(int(h.size()));
    std::memcpy(f.getImpulseResponse(), h.data(), sizeof(float) * h.size());
}

bool checkIr(const Ir &ir, const std::vector<float> &input) {
    const int taps = int(ir.taps.size());
    const bool shortIr = taps < 2 * TestFilter::block;
    TestFilter fft, direct;
    setIr(fft, ir.taps);
    setIr(direct, ir.taps);
    direct.forceDirect();

    const size_t n = input.size();
    std::vector<float> yf(n), yd(n), af(n), ad(n);
    yf[0] = fft.f(input[0]);  // the first sample sets up the FFT path
    yd[0] = direct.f(input[0]);
    af[0] = fft.getAlignedInput();
    ad[0] = direct.getAlignedInput();
    const size_t allocationsBefore = g_allocations;
    for (size_t i = 1; i < n; ++i) {
        yf[i] = fft.f(input[i]);
        yd[i] = direct.f(input[i]);
        af[i] = fft.getAlignedInput();
        ad[i] = direct.getAlignedInput();
    }
    const size_t allocations = g_allocations - allocationsBefore;
    const bool usedFft = fft.usesFft();
    fft.destroy();
    direct.destroy();

    bool ok = true;
    const int latency = usedFft ? TestFilter::block : 0;
    if (allocations != 0) {
        std::printf("  FAIL %s: f() allocated %zu times\n", ir.name.c_str(), allocations);
        ok = false;
    }
    for (size_t i = 0; i < n; ++i) {  // the dry signal, delayed by the latency, as the synthesizer mixes it
        const float expected = i < size_t(latency) ? 0.0f : input[i - size_t(latency)];
        if (af[i] != expected || ad[i] != input[i]) {
            std::printf("  FAIL %s: aligned input %zu is %g / %g, not %g / %g\n",
                ir.name.c_str(), i, double(af[i]), double(ad[i]), double(expected), double(input[i]));
            ok = false;
            break;
        }
    }
    if (usedFft == shortIr) {
        std::printf("  FAIL %s: FFT path %s for %d taps\n", ir.name.c_str(), usedFft ? "taken" : "not taken", taps);
        ok = false;
    }
    for (int i = 0; i < latency; ++i) {
        if (yf[size_t(i)] != 0.0f) {
            std::printf("  FAIL %s: output %d before the latency is %g, not 0\n", ir.name.c_str(), i, double(yf[size_t(i)]));
            ok = false;
            break;
        }
    }
    double err2 = 0, ref2 = 0, maxErr = 0, peak = 0;
    for (size_t i = 0; i + size_t(latency) < n; ++i) {
        const double e = double(yf[i + size_t(latency)]) - double(yd[i]);
        err2 += e * e;
        ref2 += double(yd[i]) * double(yd[i]);
        maxErr = std::max(maxErr, std::fabs(e));
        peak = std::max(peak, std::fabs(double(yd[i])));
    }
    const double relRms = ref2 > 0 ? std::sqrt(err2 / ref2) : std::sqrt(err2);
    if (!(relRms < kMaxRelRms)) ok = false;
    std::printf("  %-4s %-34s taps %5d  %-6s latency %3d  rel RMS %.2e  max err %.2e (peak %.3g)\n",
        ok ? "ok" : "FAIL", ir.name.c_str(), taps, usedFft ? "fft" : "direct", latency, relRms, maxErr, peak);
    return ok;
}

double samplesPerSecond(const std::vector<float> &h, bool direct, const std::vector<float> &input) {
    TestFilter f;
    setIr(f, h);
    if (direct) f.forceDirect();
    volatile float sink = 0;
    float acc = 0;
    for (size_t i = 0; i < 4096; ++i) acc += f.f(input[i % input.size()]);  // warm-up (and FFT setup)
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    size_t samples = 0;
    double elapsed = 0;
    do {
        for (size_t i = 0; i < input.size(); ++i) acc += f.f(input[i]);
        samples += input.size();
        elapsed = std::chrono::duration<double>(clock::now() - start).count();
    } while (elapsed < 1.5);
    sink = acc;
    (void)sink;
    f.destroy();
    return double(samples) / elapsed;
}

}  // namespace

int main(int argc, char **argv) {
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    std::vector<float> input(50000);
    for (float &x : input) x = u(rng);

    std::vector<Ir> irs;
    uint32_t seed = 1;
    for (int taps : {1, 100, 255, 256, 257, 3001, 4973, 10000}) {
        irs.push_back({"decaying noise", decayingNoise(taps, seed++)});
    }
    const std::string wav = argc > 1 ? argv[1] : std::string(ENGINE_SIM_ASSETS_DIR) + "/sound-library/smooth/smooth_13.wav";
    std::vector<float> wavIr;
    if (loadWavIr(wav, &wavIr)) {
        irs.push_back({wav.substr(wav.find_last_of('/') + 1), wavIr});
    } else {
        std::printf("note: could not read %s, skipping the asset impulse response\n", wav.c_str());
    }
    std::vector<float> wav10k;
    const std::string wav10kPath = std::string(ENGINE_SIM_ASSETS_DIR) + "/sound-library/smooth/smooth_01.wav";
    if (argc <= 1 && loadWavIr(wav10kPath, &wav10k)) irs.push_back({"smooth_01.wav", wav10k});

#if defined(__APPLE__)
    const char *backend = "Accelerate vDSP";
#else
    const char *backend = "pocketfft";
#endif
    std::printf("ConvolutionFilter FFT path (%s, kBlock %d) vs direct form, %zu random samples, max rel RMS %.0e\n",
        backend, TestFilter::block, input.size(), kMaxRelRms);
    bool ok = true;
    for (const Ir &ir : irs) ok = checkIr(ir, input) && ok;
    {  // an empty impulse response (a near-silent .wav): silence, no division by zero
        TestFilter empty;
        empty.initialize(0);
        float sum = 0;
        for (int i = 0; i < 1000; ++i) sum += std::fabs(empty.f(input[size_t(i)]));
        const bool emptyOk = sum == 0.0f && empty.getAlignedInput() == input[999];
        empty.destroy();
        std::printf("  %-4s %-34s taps %5d\n", emptyOk ? "ok" : "FAIL", "empty impulse response", 0);
        ok = emptyOk && ok;
    }

    const std::vector<float> h = decayingNoise(10000, 99);
    const double direct = samplesPerSecond(h, true, input);
    const double fft = samplesPerSecond(h, false, input);
    std::printf("\nspeed, 10000-tap impulse response:\n");
    std::printf("  direct form  %12.0f samples/s  (%7.1f x realtime at 44.1 kHz)\n", direct, direct / 44100.0);
    std::printf("  FFT path     %12.0f samples/s  (%7.1f x realtime at 44.1 kHz)\n", fft, fft / 44100.0);
    std::printf("  ratio        %.1f x\n", fft / direct);

    std::printf("\n%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

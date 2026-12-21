#include "../include/convolution_filter.h"

#include <assert.h>
#include <string.h>

// ENGINE_SIM_POCKETFFT selects pocketfft on Apple platforms too (to test that backend there).
#if defined(__APPLE__) && !defined(ENGINE_SIM_POCKETFFT)
#define ENGINE_SIM_FFT_VDSP
#include <Accelerate/Accelerate.h>
#else
#define POCKETFFT_NO_MULTITHREADING
#define POCKETFFT_CACHE_SIZE 0
// Vendored code: its warnings are upstream's, not ours (cmake/Warnings.cmake applies the strict set to this file).
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wnull-dereference"
#endif
#include "../dependencies/pocketfft/pocketfft_hdronly.h"
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#endif

// The FFT the partitioned convolution needs, of 2 x kBlock real samples, with the spectrum split as the header
// describes. forward() may scale the spectrum by any constant; inverseOfProduct() takes the product of two forward()
// spectra back to samples and undoes that scaling, so backends need not agree on normalization. Neither allocates.
#if defined(ENGINE_SIM_FFT_VDSP)
struct ConvolutionFilter::Fft {
    static constexpr int kLog2n = 8;  // 2 x kBlock = 256
    FFTSetup setup = nullptr;

    bool create() {
        static_assert((1 << kLog2n) == 2 * kBlock, "FFT size");
        setup = vDSP_create_fftsetup(kLog2n, FFT_RADIX2);
        return setup != nullptr;
    }

    ~Fft() {
        if (setup != nullptr) vDSP_destroy_fftsetup(setup);
    }

    void forward(const float *in, float *re, float *im) {
        DSPSplitComplex split = {re, im};
        vDSP_ctoz(reinterpret_cast<const DSPComplex *>(in), 2, &split, 1, kBlock);
        vDSP_fft_zrip(setup, &split, 1, kLog2n, FFT_FORWARD);
    }

    // In place on re / im.
    void inverseOfProduct(float *re, float *im, float *out) {
        DSPSplitComplex split = {re, im};
        vDSP_fft_zrip(setup, &split, 1, kLog2n, FFT_INVERSE);
        vDSP_ztoc(&split, 1, reinterpret_cast<DSPComplex *>(out), 2, kBlock);
        // vDSP's forward real FFT is 2x the DFT (two spectra: 4x) and its inverse N x: 1 / (4 N), N = 2 kBlock.
        const float scale = 1.0f / (8.0f * kBlock);
        vDSP_vsmul(out, 1, &scale, out, 1, 2 * kBlock);
    }
};
#else
// pocketfft works in place in FFTPACK's half-complex order [r0, r1, i1, ..., r(N/2-1), i(N/2-1), r(N/2)] and is
// unnormalized (forward 1, inverse N). exec() gets a scratch buffer (a small patch to the vendored header), so
// nothing is allocated after create().
struct ConvolutionFilter::Fft {
    using Plan = pocketfft::detail::rfftp<float>;
    Plan *plan = nullptr;
    float work[2 * kBlock], scratch[2 * kBlock];

    bool create() {
        try {
            plan = new Plan(2 * kBlock);
        } catch (...) {
            plan = nullptr;
        }
        return plan != nullptr;
    }

    ~Fft() {
        delete plan;
    }

    void forward(const float *in, float *re, float *im) {
        memcpy(work, in, sizeof work);
        plan->exec(work, 1.0f, true, scratch);
        re[0] = work[0];
        im[0] = work[2 * kBlock - 1];
        for (int k = 1; k < kBlock; ++k) {
            re[k] = work[2 * k - 1];
            im[k] = work[2 * k];
        }
    }

    void inverseOfProduct(float *re, float *im, float *out) {
        out[0] = re[0];
        out[2 * kBlock - 1] = im[0];
        for (int k = 1; k < kBlock; ++k) {
            out[2 * k - 1] = re[k];
            out[2 * k] = im[k];
        }
        plan->exec(out, 1.0f / (2 * kBlock), false, scratch);
    }
};
#endif

ConvolutionFilter::ConvolutionFilter() {
    m_shiftRegister = nullptr;
    m_impulseResponse = nullptr;

    m_shiftOffset = 0;
    m_sampleCount = 0;
}

ConvolutionFilter::~ConvolutionFilter() {
    assert(m_shiftRegister == nullptr);
    assert(m_impulseResponse == nullptr);
}

void ConvolutionFilter::initialize(int samples) {
    m_sampleCount = samples;
    m_shiftOffset = 0;
    m_shiftRegister = new float[samples];
    m_impulseResponse = new float[samples];

    memset(m_shiftRegister, 0, sizeof(float) * samples);
    memset(m_impulseResponse, 0, sizeof(float) * samples);
}

void ConvolutionFilter::destroy() {
    delete[] m_shiftRegister;
    delete[] m_impulseResponse;
    m_shiftRegister = nullptr;
    m_impulseResponse = nullptr;

    releaseFft();
    m_fftTried = m_fftReady = false;
}

void ConvolutionFilter::prepare() {
    if (!m_fftTried) m_fftReady = prepareFft();
}

// The impulse response cut into partitions of kBlock taps, each one's spectrum. On any failure what was made is
// freed and the direct form stays.
bool ConvolutionFilter::prepareFft() {
    m_fftTried = true;
    if (m_sampleCount < 2 * kBlock) return false;

    try {
        m_fft = new Fft;
        if (!m_fft->create()) {
            releaseFft();
            return false;
        }

        m_partitions = (m_sampleCount + kBlock - 1) / kBlock;
        const size_t n = size_t(m_partitions) * kBlock;
        m_hRe = new float[n];
        m_hIm = new float[n];
        m_xRe = new float[n]();
        m_xIm = new float[n]();
    } catch (...) {
        releaseFft();
        return false;
    }

    for (int p = 0; p < m_partitions; ++p) {
        memset(m_tmp, 0, sizeof m_tmp);
        const int left = m_sampleCount - p * kBlock;
        const int count = left < kBlock ? left : kBlock;
        memcpy(m_tmp, m_impulseResponse + p * kBlock, sizeof(float) * size_t(count));
        m_fft->forward(m_tmp, m_hRe + p * kBlock, m_hIm + p * kBlock);
    }

    memset(m_in, 0, sizeof m_in);
    memset(m_out, 0, sizeof m_out);
    m_fdlPos = 0;
    m_pos = 0;
    return true;
}

// One block through every partition (overlap-save: the last kBlock samples of the inverse are valid).
void ConvolutionFilter::processBlock() {
    m_fft->forward(m_in, m_xRe + m_fdlPos * kBlock, m_xIm + m_fdlPos * kBlock);

    memset(m_accRe, 0, sizeof m_accRe);
    memset(m_accIm, 0, sizeof m_accIm);
    float dc = 0, nyquist = 0;  // element 0 holds DC (re) and Nyquist (im), both real: multiplied separately
    for (int p = 0; p < m_partitions; ++p) {
        const int q = (m_fdlPos - p + m_partitions) % m_partitions;  // the input block p blocks ago
        const float *xr = m_xRe + q * kBlock, *xi = m_xIm + q * kBlock;
        const float *hr = m_hRe + p * kBlock, *hi = m_hIm + p * kBlock;
        dc += xr[0] * hr[0];
        nyquist += xi[0] * hi[0];
        for (int k = 1; k < kBlock; ++k) {  // a plain loop: the compiler vectorizes it
            const float ar = xr[k], ai = xi[k], br = hr[k], bi = hi[k];
            m_accRe[k] += ar * br - ai * bi;
            m_accIm[k] += ar * bi + ai * br;
        }
    }
    m_accRe[0] = dc;
    m_accIm[0] = nyquist;

    m_fft->inverseOfProduct(m_accRe, m_accIm, m_tmp);
    memcpy(m_out, m_tmp + kBlock, sizeof(float) * kBlock);

    m_fdlPos = (m_fdlPos + 1) % m_partitions;
    memcpy(m_in, m_in + kBlock, sizeof(float) * kBlock);
}

void ConvolutionFilter::releaseFft() {
    delete m_fft;
    m_fft = nullptr;
    delete[] m_hRe;
    delete[] m_hIm;
    delete[] m_xRe;
    delete[] m_xIm;
    m_hRe = m_hIm = m_xRe = m_xIm = nullptr;
    m_partitions = 0;
}

float ConvolutionFilter::f(float sample) {
    if (!m_fftTried) prepare();
    if (m_fftReady) {  // the FFT form (kBlock samples of latency)
        m_in[kBlock + m_pos] = sample;
        m_alignedInput = m_in[m_pos];  // the input kBlock samples ago
        const float result = m_out[m_pos];
        if (++m_pos == kBlock) {
            processBlock();
            m_pos = 0;
        }
        return result;
    }
    m_alignedInput = sample;
    if (m_sampleCount <= 0) return 0;  // an empty impulse response (the % below would divide by zero)

    m_shiftRegister[m_shiftOffset] = sample;

    float result = 0;
    for (int i = 0; i < m_sampleCount - m_shiftOffset; ++i) {
        result += m_impulseResponse[i] * m_shiftRegister[i + m_shiftOffset];
    }

    for (int i = m_sampleCount - m_shiftOffset; i < m_sampleCount; ++i) {
        result += m_impulseResponse[i] * m_shiftRegister[i - (m_sampleCount - m_shiftOffset)];
    }

    m_shiftOffset = (m_shiftOffset - 1 + m_sampleCount) % m_sampleCount;

    return result;
}

const char *ConvolutionFilter::fftBackend() {
#if defined(ENGINE_SIM_FFT_VDSP)
    return "Accelerate vDSP";
#else
    return "pocketfft";
#endif
}

#ifndef ATG_ENGINE_SIM_CONVOLUTION_FILTER_H
#define ATG_ENGINE_SIM_CONVOLUTION_FILTER_H

#include "filter.h"

// Convolves its input with an impulse response.
//
// Impulse responses of at least 2 x kBlock taps use a uniformly partitioned FFT convolution (overlap-save, blocks
// of kBlock samples): the direct form costs one multiply-add per tap per sample (~29 % of a Viper V10's CPU), this
// about 50x less. Its output is kBlock samples (2.9 ms at 44.1 kHz) later. Shorter ones keep the direct form. The
// FFT is Accelerate's (vDSP) on Apple platforms and the vendored pocketfft (dependencies/pocketfft, BSD-3-Clause)
// elsewhere, behind one small interface in the .cpp.
class ConvolutionFilter : public Filter {
    public:
        static constexpr int kBlock = 128;

        ConvolutionFilter();
        virtual ~ConvolutionFilter();

        void initialize(int samples);
        virtual float f(float sample) override;
        virtual void destroy() override;

        int getSampleCount() const { return m_sampleCount; }
        float *getImpulseResponse() { return m_impulseResponse; }

        // Call once the impulse response is filled in: sets up the FFT form (if it is long enough), so the first
        // f() does not allocate. Without it the first f() does this.
        void prepare();

        // The last input to f(), delayed by the filter's latency (0 for the direct form, kBlock for the FFT
        // form), so a dry signal mixed with f()'s output stays aligned with it.
        float getAlignedInput() const { return m_alignedInput; }

        static const char *fftBackend();  // "Accelerate vDSP" or "pocketfft"

    protected:
        struct Fft;  // a real FFT of 2 x kBlock samples (convolution_filter.cpp)

        bool prepareFft();
        void processBlock();
        void releaseFft();

        float *m_shiftRegister;
        int m_shiftOffset;

        float *m_impulseResponse;
        int m_sampleCount;

        float m_alignedInput = 0;

        bool m_fftTried = false;
        bool m_fftReady = false;
        Fft *m_fft = nullptr;
        int m_partitions = 0;
        // Spectra are kept split: re[0] is DC and im[0] the Nyquist bin (both real), re[k] + i im[k] bin k.
        float *m_hRe = nullptr, *m_hIm = nullptr;  // the IR's partitions' spectra, m_partitions x kBlock
        float *m_xRe = nullptr, *m_xIm = nullptr;  // the input blocks' spectra (frequency-domain delay line)
        int m_fdlPos = 0;
        int m_pos = 0;
        float m_in[2 * kBlock];  // the previous block, then the block being filled
        float m_out[kBlock];     // the last processed block's output, read out while the next block fills
        float m_accRe[kBlock], m_accIm[kBlock], m_tmp[2 * kBlock];
};

#endif /* ATG_ENGINE_SIM_CONVOLUTION_FILTER_H */

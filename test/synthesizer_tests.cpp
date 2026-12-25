#include <gtest/gtest.h>

#include "../include/exhaust_pipes.h"
#include "../include/synthesizer.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace {

constexpr int kChannels = 2;
constexpr float kInputRate = 10000.0f;
constexpr float kAudioRate = 44100.0f;

// The parts of the chain that add randomness are off unless a test turns them on, and the leveler's gain is fixed.
Synthesizer::Parameters standardParameters(int channels = kChannels) {
    Synthesizer::Parameters params;
    params.audioBufferSize = 44100;
    params.audioSampleRate = kAudioRate;
    params.inputBufferSize = 44100;
    params.inputChannelCount = channels;
    params.inputSampleRate = kInputRate;

    Synthesizer::AudioParameters audioParams;
    audioParams.airNoise = 0.0f;
    audioParams.inputSampleNoise = 0.0f;
    audioParams.levelerMaxGain = 1.0f;
    audioParams.levelerMinGain = 1.0f;
    audioParams.dF_F_mix = 0.0f;
    params.initialAudioParameters = audioParams;
    return params;
}

// An impulse response that passes its input through.
void setIdentityImpulseResponses(Synthesizer &synth, int channels = kChannels) {
    const int16_t impulse[] = { INT16_MAX };
    for (int i = 0; i < channels; ++i) {
        synth.initializeImpulseResponse(impulse, 1, 1.0f, i);
    }
}

// `samples` input samples of a 100 Hz tone on every channel.
void writeTone(Synthesizer &synth, int samples, double amplitude, int channels = kChannels) {
    std::vector<double> data(static_cast<size_t>(channels));
    for (int i = 0; i < samples; ++i) {
        const double v = amplitude * std::sin(2 * 3.14159265358979 * 100.0 * i / kInputRate);
        for (double &d : data) d = v;
        synth.writeInput(data.data());
    }
}

// What the audio thread does, on this thread: render while there is input, collecting the output.
std::vector<int16_t> renderAll(Synthesizer &synth) {
    std::vector<int16_t> output, block(4096);
    synth.endInputBlock();
    while (synth.pendingInputSamples() > 0) {
        synth.renderAudio();
        synth.endInputBlock();

        int n;
        while ((n = synth.readAudioOutput(static_cast<int>(block.size()), block.data())) > 0) {
            output.insert(output.end(), block.begin(), block.begin() + n);
        }
    }

    return output;
}

double rms(const std::vector<int16_t> &samples) {
    double sum = 0;
    for (int16_t s : samples) sum += double(s) * s;
    return samples.empty() ? 0.0 : std::sqrt(sum / double(samples.size()));
}

}  // namespace

TEST(SynthesizerTests, SynthesizerSanityCheck) {
    Synthesizer synth;
    synth.initialize(standardParameters());
    synth.destroy();
}

TEST(SynthesizerTests, NothingToReadBeforeAnyInput) {
    Synthesizer synth;
    synth.initialize(standardParameters());

    // An underrun is padded with silence, and reported as nothing read.
    int16_t output[64];
    for (int16_t &s : output) s = 123;
    EXPECT_EQ(synth.readAudioOutput(64, output), 0);
    for (int16_t s : output) EXPECT_EQ(s, 0);
    EXPECT_EQ(synth.pendingInputSamples(), 0);

    synth.destroy();
}

TEST(SynthesizerTests, ResamplesInputToTheAudioRate) {
    Synthesizer synth;
    synth.initialize(standardParameters());
    setIdentityImpulseResponses(synth);

    constexpr int inputSamples = 5000;  // half a second
    writeTone(synth, inputSamples, 1000.0);
    const std::vector<int16_t> output = renderAll(synth);

    const double expected = inputSamples * double(kAudioRate) / kInputRate;
    EXPECT_NEAR(double(output.size()), expected, 2.0);
    EXPECT_GT(rms(output), 100.0);

    synth.destroy();
}

TEST(SynthesizerTests, SilenceInSilenceOut) {
    Synthesizer synth;
    synth.initialize(standardParameters());
    setIdentityImpulseResponses(synth);

    writeTone(synth, 2000, 0.0);
    const std::vector<int16_t> output = renderAll(synth);

    ASSERT_FALSE(output.empty());
    for (int16_t s : output) ASSERT_EQ(s, 0);

    synth.destroy();
}

TEST(SynthesizerTests, OutputIsClampedNotWrapped) {
    Synthesizer synth;
    synth.initialize(standardParameters());
    setIdentityImpulseResponses(synth);

    // Far beyond full scale: the output saturates, on both sides, instead of wrapping around.
    writeTone(synth, 5000, 1.0E6);
    const std::vector<int16_t> output = renderAll(synth);

    int high = 0, low = 0;
    for (int16_t s : output) {
        if (s == INT16_MAX) ++high;
        if (s == INT16_MIN) ++low;
    }
    EXPECT_GT(high, 100);
    EXPECT_GT(low, 100);

    synth.destroy();
}

TEST(SynthesizerTests, RepeatsForASeedAndFollowsIt) {
    std::vector<int16_t> outputs[3];
    const uint32_t seeds[] = { 1, 1, 2 };
    for (int run = 0; run < 3; ++run) {
        Synthesizer::Parameters params = standardParameters();
        params.initialAudioParameters.airNoise = 1.0f;

        Synthesizer synth;
        synth.initialize(params);
        synth.setNoiseSeed(seeds[run]);
        setIdentityImpulseResponses(synth);
        writeTone(synth, 3000, 1000.0);
        outputs[run] = renderAll(synth);
        synth.destroy();
    }

    ASSERT_FALSE(outputs[0].empty());
    EXPECT_EQ(outputs[0], outputs[1]);
    EXPECT_NE(outputs[0], outputs[2]);
}

TEST(SynthesizerTests, AudioThreadRendersWhatIsWritten) {
    Synthesizer synth;
    synth.initialize(standardParameters());
    setIdentityImpulseResponses(synth);
    synth.startAudioRenderingThread();

    // The thread renders at most 2000 samples ahead of the reader, so read as it goes; it hands a block over some
    // time after it has taken the input, so wait for the audio itself (with a deadline rather than forever).
    constexpr int inputSamples = 5000, blockSamples = 250;
    const size_t expectedSamples = static_cast<size_t>(inputSamples * double(kAudioRate) / kInputRate) - 2;
    std::vector<int16_t> output, block(4096);
    auto drain = [&] {
        int n;
        while ((n = synth.readAudioOutput(static_cast<int>(block.size()), block.data())) > 0) {
            output.insert(output.end(), block.begin(), block.begin() + n);
        }
    };
    for (int i = 0; i < inputSamples; i += blockSamples) {
        writeTone(synth, blockSamples, 1000.0);
        synth.endInputBlock();
        drain();
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (output.size() < expectedSamples && std::chrono::steady_clock::now() < deadline) {
        synth.endInputBlock();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        drain();
    }

    synth.endAudioRenderingThread();
    drain();

    const double expected = inputSamples * double(kAudioRate) / kInputRate;
    EXPECT_NEAR(double(output.size()), expected, 2.0);
    EXPECT_GT(rms(output), 100.0);

    synth.destroy();
}

TEST(SynthesizerTests, NoInputChannels) {
    // An engine without an exhaust system: nothing to render, and the audio thread starts and stops.
    Synthesizer synth;
    synth.initialize(standardParameters(0));
    synth.startAudioRenderingThread();

    synth.endInputBlock();
    int16_t output[16];
    EXPECT_EQ(synth.readAudioOutput(16, output), 0);
    EXPECT_EQ(synth.pendingInputSamples(), 0);

    synth.endAudioRenderingThread();
    synth.destroy();
}

namespace {

// The settled level of a tone at `amplitude`, for an exhaust whose full load is a peak of 10000.
double levelOf(double amplitude, float leveling, int turbo = -1, float bypass = 0.0f, float muffling = 1.0f) {
    Synthesizer::Parameters params = standardParameters(1);
    params.turboCount = 1;
    params.initialAudioParameters.levelerMaxGain = 1000.0f;
    params.initialAudioParameters.levelerMinGain = 1.0E-5f;
    params.initialAudioParameters.levelerTarget = 10000.0f;
    params.initialAudioParameters.leveling = leveling;
    params.initialAudioParameters.turboMuffling = muffling;

    Synthesizer synth;
    synth.initialize(params);
    setIdentityImpulseResponses(synth, 1);
    synth.setExhaust(0, 10000.0, turbo, 1.0);

    TurboControls controls;
    controls.bypass = bypass;
    for (int i = 0; i < 20000; ++i) {
        const double v = amplitude * std::sin(2 * 3.14159265358979 * 100.0 * i / kInputRate);
        synth.writeInput(&v, &controls);
        if (i % 1000 == 999) synth.endInputBlock();
        if (i % 1000 == 999) while (synth.pendingInputSamples() > 0) {
            synth.renderAudio();
            synth.endInputBlock();
            int16_t block[4096];
            while (synth.readAudioOutput(4096, block) > 0) { /* kept short: only the end is measured */ }
        }
    }
    // The last stretch, on its own.
    std::vector<int16_t> output;
    for (int i = 0; i < 2000; ++i) {
        const double v = amplitude * std::sin(2 * 3.14159265358979 * 100.0 * i / kInputRate);
        synth.writeInput(&v, &controls);
    }
    output = renderAll(synth);
    synth.destroy();
    return rms(output);
}

// EngineNoise's level for a pulse train of `knock` or `induction` at 50 Hz.
EngineNoise::Output noiseLevel(float knock, float induction, float airFlow) {
    EngineNoise noise;
    double block = 0, intake = 0;
    for (int i = 0; i < 44100; ++i) {
        EngineNoiseInput input;
        const bool pulse = i % 882 < 20;
        input.knock[0] = pulse ? knock : 0.0f;
        input.induction = pulse ? induction : 0.0f;
        input.airFlow = airFlow;
        const EngineNoise::Output o = noise.render(input);
        block += double(o.block) * o.block;
        intake += double(o.intake) * o.intake;
    }
    EngineNoise::Output level;
    level.block = static_cast<float>(std::sqrt(block / 44100));
    level.intake = static_cast<float>(std::sqrt(intake / 44100));
    return level;
}

}  // namespace

TEST(SynthesizerTests, LevelingKeepsAsMuchDynamicsAsItIsToldTo) {
    // A hundredth of full load: as loud when fully leveled, a hundredth when not, and a tenth halfway.
    EXPECT_NEAR(levelOf(100.0, 1.0f) / levelOf(10000.0, 1.0f), 1.0, 0.05);
    EXPECT_NEAR(levelOf(100.0, 0.5f) / levelOf(10000.0, 0.5f), 0.1, 0.01);
    EXPECT_NEAR(levelOf(100.0, 0.0f) / levelOf(10000.0, 0.0f), 0.01, 0.002);
}

TEST(SynthesizerTests, TurbineMufflesTheExhaustAndTheWastegateLetsItPast) {
    const double open = levelOf(5000.0, 0.0f);
    const double turbine = levelOf(5000.0, 0.0f, 0);
    const double wastegate = levelOf(5000.0, 0.0f, 0, 1.0f);
    EXPECT_LT(turbine, 0.8 * open);
    EXPECT_GT(wastegate, 1.1 * turbine);
    EXPECT_LT(wastegate, open);
    EXPECT_NEAR(levelOf(5000.0, 0.0f, 0, 0.0f, 0.0f), open, 0.01 * open);
}

// The sound of ExhaustPipes for one pulse out of the first port, then silence; or a steady flow out of all of them.
std::vector<double> pipeSound(ExhaustPipes &pipes, size_t ports, double pulse, double steady, int samples) {
    std::vector<double> sound, flow(ports, steady);
    for (int i = 0; i < samples; ++i) {
        flow[0] = steady + ((i < 20) ? pulse * std::sin(3.14159265 * i / 20) : 0.0);
        sound.push_back(pipes.step(flow.data(), 800.0));
    }
    return sound;
}

double pipeRms(const std::vector<double> &x, size_t from, size_t to) {
    double sum = 0;
    for (size_t i = from; i < to; ++i) sum += x[i] * x[i];
    return std::sqrt(sum / static_cast<double>(to - from));
}

TEST(SynthesizerTests, ExhaustPipesCarryAndReflectAPulse) {
    constexpr double Rate = 10000;
    ExhaustPipes::Parameters params;
    params.headerLengths = { 0.6, 0.6 };
    params.tailpipeLength = 2.0;
    ExhaustPipes pipes;
    pipes.initialize(params, Rate, 1);

    // Silent at rest; then nothing before the wave has come 2.6 m at some 500 m/s, then an echo that dies away.
    EXPECT_EQ(pipeRms(pipeSound(pipes, 2, 0, 0, 1000), 0, 1000), 0.0);
    const std::vector<double> x = pipeSound(pipes, 2, 0.05, 0, 10000);
    EXPECT_LT(pipeRms(x, 0, 30), 1E-3 * pipeRms(x, 45, 100));
    EXPECT_GT(pipeRms(x, 100, 400), 0.02 * pipeRms(x, 45, 100));
    EXPECT_LT(pipeRms(x, 8000, 10000), 0.01 * pipeRms(x, 45, 100));
}

TEST(SynthesizerTests, ALongerHeaderReturnsItsWaveLater) {
    // A pulse down a header comes back from the collector as a suction, after twice the header's length.
    const auto suctionAt = [](double length) {
        constexpr double Rate = 20000;
        ExhaustPipes::Parameters params;
        params.headerLengths = { length, length, length, length };
        params.headerArea = 1.0E-3;
        params.tailpipeArea = 2.0E-3;
        params.tailpipeLength = 5.0;
        params.portReflection = 1.0;
        ExhaustPipes pipes;
        pipes.initialize(params, Rate, 1);
        double lowest = 0;
        int at = 0;
        for (int i = 0; i < 300; ++i) {
            const double flow[4] = { (i < 10) ? 0.05 : 0.0, 0, 0, 0 };
            pipes.step(flow, 800);
            if (pipes.returning(0) < lowest) {
                lowest = pipes.returning(0);
                at = i;
            }
        }
        EXPECT_LT(lowest, -1000.0);
        return at / Rate;
    };
    const double near = suctionAt(0.4), far = suctionAt(1.0);
    EXPECT_NEAR((far - near) * 0.5 * std::sqrt(1.4 * 287 * 300), 0.6, 0.25);  // the gas is still cold
}

TEST(SynthesizerTests, ExhaustPipesHissWithTheFlowAndStayBounded) {
    ExhaustPipes::Parameters params;
    params.headerLengths = { 0.6, 0.9, 1.2 };
    double hiss[2];
    for (int i = 0; i < 2; ++i) {
        ExhaustPipes pipes;
        pipes.initialize(params, 10000, 1);
        hiss[i] = pipeRms(pipeSound(pipes, 3, 0, (i + 1) * 0.02, 20000), 10000, 20000);
    }
    EXPECT_GT(hiss[0], 0.0);
    EXPECT_GT(hiss[1], 3.0 * hiss[0]);  // much more than in proportion

    // An impossible flow, and pipes shorter than a sample's travel.
    params.headerLengths = { 0.0, 0.01 };
    params.tailpipeLength = 0.0;
    ExhaustPipes pipes;
    pipes.initialize(params, 10000, 1);
    for (const double x : pipeSound(pipes, 2, 1E6, 1E3, 20000)) {
        ASSERT_TRUE(std::isfinite(x));
        ASSERT_LT(std::fabs(x), 1E7);
    }
}

TEST(SynthesizerTests, EngineNoiseFollowsItsInputs) {
    EXPECT_EQ(noiseLevel(0, 0, 0).block, 0.0f);
    EXPECT_EQ(noiseLevel(0, 0, 0).intake, 0.0f);

    // Louder with a harder knock, but compressed; each input only in its own output.
    const float soft = noiseLevel(10, 0, 0).block, hard = noiseLevel(100, 0, 0).block;
    EXPECT_GT(hard, 2 * soft);
    EXPECT_LT(hard, 10 * soft);
    EXPECT_EQ(noiseLevel(100, 0, 0).intake, 0.0f);
    EXPECT_EQ(noiseLevel(0, 1, 1).block, 0.0f);
    EXPECT_GT(noiseLevel(0, 1, 0).intake, noiseLevel(0, 0.1f, 0).intake);
    EXPECT_GT(noiseLevel(0, 0, 5).intake, noiseLevel(0, 0, 1).intake);
}

TEST(SynthesizerTests, KnocksSoundUnlikeEachOther) {
    // The clatter of a diesel was one sound, repeated: two equal knocks were alike to the last bit, whichever cylinder's.
    const auto likeness = [](int firstPlace, int secondPlace, float knock) {
        EngineNoise noise;
        constexpr int Length = 8820;
        std::vector<double> x;
        for (int i = 0; i < 2 * Length; ++i) {
            EngineNoiseInput input;
            if (i % Length < 40) input.knock[(i < Length) ? firstPlace : secondPlace] = knock;
            x.push_back(noise.render(input).block);
        }
        double ab = 0, aa = 0, bb = 0;
        for (int i = 0; i < 1500; ++i) {
            ab += x[i] * x[i + Length];
            aa += x[i] * x[i];
            bb += x[i + Length] * x[i + Length];
        }
        return std::fabs(ab) / std::sqrt(aa * bb);
    };
    EXPECT_LT(likeness(0, 0, 40.0f), 0.98);  // the same cylinder: its turbulence differs
    EXPECT_GT(likeness(0, 0, 40.0f), 0.3);   // but it is the same cylinder
    EXPECT_LT(likeness(0, 1, 40.0f), likeness(0, 0, 40.0f));
    EXPECT_GT(likeness(0, 0, 1.0f), 0.98);   // a petrol engine's burn is smooth
}

TEST(SynthesizerTests, MechanicalNoiseFollowsItsImpacts) {
    // The rms of one second of it, with impacts at the rate of an engine at `speed` revolutions per second.
    const auto level = [](float valve, float piston, float speed, bool *other = nullptr) {
        EngineNoise noise;
        double sum = 0;
        for (int i = 0; i < 44100; ++i) {
            EngineNoiseInput input;
            if (i % 2205 < 4) {
                input.valves[(i / 2205) % EngineNoiseInput::Places] = valve;
                input.pistons[(i / 2205) % EngineNoiseInput::Places] = piston;
            }
            input.speed = speed;
            const EngineNoise::Output o = noise.render(input);
            if (other != nullptr) *other = *other || o.block != 0 || o.intake != 0;
            sum += double(o.mechanical) * o.mechanical;
        }
        return std::sqrt(sum / 44100);
    };
    EXPECT_EQ(level(0, 0, 0), 0.0);
    bool other = false;
    EXPECT_GT(level(1, 0, 0, &other), 0.0);
    EXPECT_FALSE(other);  // it leaves the other two sounds alone
    EXPECT_NEAR(level(2, 0, 0) / level(1, 0, 0), 2.0, 0.01);
    EXPECT_GT(level(0, 1, 0), 0.0);
    EXPECT_GT(level(0, 0, 100), 2 * level(0, 0, 50));
    EXPECT_EQ(level(0, 0, -50), level(0, 0, 50));  // whichever way the crank turns
}

namespace {

// One second of an engine's mechanical noise at 100 revolutions per second, with or without impacts.
std::vector<double> mechanicalNoise(int timingTeeth, float timingVolume, bool impacts, float speed = 100.0f) {
    EngineNoise::Parameters params;
    params.timingTeeth = timingTeeth;
    EngineNoise noise;
    noise.initialize(params, 44100.0, 1);
    std::vector<double> x;
    for (int i = 0; i < 44100; ++i) {
        EngineNoiseInput input;
        if (impacts && i % 2205 < 4) {
            input.valves[(i / 2205) % EngineNoiseInput::Places] = 1.0f;
            input.pistons[(i / 2205) % EngineNoiseInput::Places] = 1.0f;
        }
        input.speed = speed;
        x.push_back(noise.render(input, timingVolume).mechanical);
    }
    return x;
}

// The amplitude of x at `frequency` (Hz).
double toneAt(const std::vector<double> &x, double frequency) {
    double re = 0, im = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double phase = 2 * 3.14159265358979 * frequency * static_cast<double>(i) / 44100.0;
        re += x[i] * std::cos(phase);
        im += x[i] * std::sin(phase);
    }
    return 2 * std::hypot(re, im) / static_cast<double>(x.size());
}

}  // namespace

TEST(SynthesizerTests, TimingVolumeScalesTheTimingDriveAlone) {
    // Without it: the valves and pistons to the last bit, as in an engine whose crankshaft doesn't turn the drive.
    const std::vector<double> without = mechanicalNoise(21, 0.0f, true);
    EXPECT_EQ(without, mechanicalNoise(21, 1.0f, true, 0.0f));
    EXPECT_GT(pipeRms(without, 0, without.size()), 0.0);

    const std::vector<double> silent = mechanicalNoise(21, 0.0f, false);
    EXPECT_EQ(pipeRms(silent, 0, silent.size()), 0.0);
    const double one = toneAt(mechanicalNoise(21, 1.0f, false), 2100.0);
    EXPECT_GT(one, 0.0);
    EXPECT_NEAR(toneAt(mechanicalNoise(21, 10.0f, false), 2100.0) / one, 10.0, 0.01);
}

TEST(SynthesizerTests, TimingTeethMoveItsToneAndNothingElse) {
    const std::vector<double> sprocket = mechanicalNoise(21, 1.0f, false), gear = mechanicalNoise(34, 1.0f, false);
    EXPECT_GT(toneAt(sprocket, 2100.0), 10 * toneAt(sprocket, 3400.0));
    EXPECT_GT(toneAt(gear, 3400.0), 10 * toneAt(gear, 2100.0));

    EXPECT_EQ(mechanicalNoise(21, 0.0f, true), mechanicalNoise(34, 0.0f, true));  // the valves and pistons
    EXPECT_EQ(gear, mechanicalNoise(34, 1.0f, false));                            // the same seed, the same sound
}

TEST(SynthesizerTests, ImpossibleTimingTeethAreClamped) {
    EXPECT_EQ(mechanicalNoise(0, 1.0f, false), mechanicalNoise(1, 1.0f, false));
    EXPECT_EQ(mechanicalNoise(-7, 1.0f, false), mechanicalNoise(1, 1.0f, false));
    EXPECT_EQ(mechanicalNoise(1000000, 1.0f, false), mechanicalNoise(EngineNoise::MostTimingTeeth, 1.0f, false));
}

TEST(SynthesizerTests, EngineNoiseHasItsOwnVolumes) {
    // With a silent exhaust, the engine is heard by its noise, and not at all with its volumes at zero.
    for (const float volume : { 0.0f, 1.0f }) {
        Synthesizer::Parameters params = standardParameters(1);
        params.initialAudioParameters.blockVolume = volume;
        params.initialAudioParameters.intakeVolume = volume;
        params.initialAudioParameters.mechanicalVolume = volume;
        Synthesizer synth;
        synth.initialize(params);
        setIdentityImpulseResponses(synth, 1);
        for (int i = 0; i < 3000; ++i) {
            const double exhaust = 0;
            EngineNoiseInput noise;
            noise.knock[0] = (i % 200 < 5) ? 50.0f : 0.0f;
            noise.valves[0] = (i % 200 == 9) ? 1.0f : 0.0f;
            noise.airFlow = 5.0f;
            synth.writeInput(&exhaust, nullptr, &noise);
        }
        const double level = rms(renderAll(synth));
        if (volume == 0) EXPECT_EQ(level, 0.0);
        else EXPECT_GT(level, 50.0);
        synth.destroy();
    }
}

TEST(SynthesizerTests, SourcesAddUpToTheMix) {
    Synthesizer::Parameters params = standardParameters(1);
    params.turboCount = 1;
    Synthesizer synth;
    synth.initialize(params);
    setIdentityImpulseResponses(synth, 1);
    for (int i = 0; i < 3000; ++i) {
        const double exhaust = 2000.0 * std::sin(0.06 * i);
        TurboControls turbo;
        turbo.shaftSpeed = 0.8f;
        turbo.whine = turbo.whoosh = turbo.wastegate = 0.5f;
        EngineNoiseInput noise;
        noise.knock[1] = (i % 200 < 5) ? 50.0f : 0.0f;
        noise.airFlow = 5.0f;
        synth.writeInput(&exhaust, &turbo, &noise);
    }
    synth.endInputBlock();
    synth.renderAudio();

    constexpr int Count = 1500;
    std::vector<int16_t> mix(Count), exhaust(Count), intake(Count), engine(Count);
    Synthesizer::AudioSources sources;
    sources.mix = mix.data();
    sources.exhaust = exhaust.data();
    sources.intake = intake.data();
    sources.engine = engine.data();
    ASSERT_EQ(synth.readAudioOutput(Count, sources), Count);
    for (int i = 0; i < Count; ++i) ASSERT_NEAR(mix[i], exhaust[i] + intake[i] + engine[i], 2);
    for (const std::vector<int16_t> &source : { exhaust, intake, engine }) EXPECT_GT(rms(source), 10.0);

    // What is left out is still taken from the stream, and past its end there is silence.
    sources = Synthesizer::AudioSources();
    std::fill(engine.begin(), engine.end(), int16_t(123));
    sources.engine = engine.data();
    const int left = synth.readAudioOutput(Count, sources);
    ASSERT_LT(left, Count);
    EXPECT_EQ(engine[Count - 1], 0);
    EXPECT_EQ(synth.readAudioOutput(Count, mix.data()), 0);

    synth.destroy();
}

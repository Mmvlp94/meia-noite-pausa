#pragma once
#include <JuceHeader.h>
#include "PausaDsp.h"
#include "PausaShared.h"

class MeiaNoitePausaProcessor : public juce::AudioProcessor
{
public:
    MeiaNoitePausaProcessor();
    ~MeiaNoitePausaProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    // a configuracao e global (fica no PC, nao no projeto)
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    // ---- calibracao ----
    void startCalibration();
    void stopCalibration();
    bool isCalibrating() const noexcept { return calibrating.load(); }
    float calibrationSecondsLeft() const noexcept { return calibSecondsLeft.load(); }

    bool isMeasuring() const noexcept { return shared->isLeader (this); }

    juce::SharedResourcePointer<pausa::Shared> shared;

private:
    template <typename T> void process (juce::AudioBuffer<T>&);
    void endOfWindow();

    double sr = 48000.0;
    std::vector<pausa::AWeighting> weighting;
    pausa::CalibrationReference calRef;
    pausa::PinkNoise noise;

    int windowLen = 4800, windowPos = 0;
    double windowSum = 0.0;
    double msSlow = 0.0, ms1Min = 0.0;
    double aSlow = 0.0, a1Min = 0.0;
    bool levelsPrimed = false;

    std::atomic<bool> calibrating { false };
    std::atomic<float> calibSecondsLeft { 0.0f };
    int64_t calibSamples = 0, calibTotal = 0;
    double calibFade = 0.0;
    std::atomic<bool> calibStopping { false };

    static constexpr double kWindowSecs = 0.1;
    static constexpr double kCalibSecs  = 60.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeiaNoitePausaProcessor)
};

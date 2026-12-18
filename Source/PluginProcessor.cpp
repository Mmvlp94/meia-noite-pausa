#include "PluginProcessor.h"
#include "PluginEditor.h"

MeiaNoitePausaProcessor::MeiaNoitePausaProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

MeiaNoitePausaProcessor::~MeiaNoitePausaProcessor()
{
    shared->release (this);
}

bool MeiaNoitePausaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void MeiaNoitePausaProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    weighting.assign ((size_t) juce::jmax (1, getTotalNumInputChannels()), {});
    for (auto& w : weighting) w.prepare (sr);

    calRef.compute (sr);
    noise.seed (0x5EED1234u);

    windowLen = juce::jmax (1, (int) std::round (sr * kWindowSecs));
    windowPos = 0;
    windowSum = 0.0;
    aSlow = 1.0 - std::exp (-kWindowSecs / 1.0);   // constante "slow" (1 s)
    a1Min = 1.0 - std::exp (-kWindowSecs / 60.0);  // media de ~1 minuto
    levelsPrimed = false;
}

void MeiaNoitePausaProcessor::startCalibration()
{
    calibSamples = 0;
    calibTotal = (int64_t) (kCalibSecs * sr);
    calibFade = 0.0;
    calibStopping.store (false);
    calibSecondsLeft.store ((float) kCalibSecs);
    calibrating.store (true);
}

void MeiaNoitePausaProcessor::stopCalibration()
{
    calibStopping.store (true);
}

void MeiaNoitePausaProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { process (b); }
void MeiaNoitePausaProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { process (b); }

template <typename T>
void MeiaNoitePausaProcessor::process (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nch = juce::jmin (buffer.getNumChannels(), (int) weighting.size());
    if (n <= 0 || nch <= 0)
        return;

    // ---------------- calibracao: troca a saida por ruido rosa a -20 dBFS ----------------
    if (calibrating.load())
    {
        const double fadeStep = 1.0 / (2.0 * sr); // entra e sai em 2 s
        for (int i = 0; i < n; ++i)
        {
            const bool fadingOut = calibStopping.load (std::memory_order_relaxed) || calibSamples >= calibTotal;
            calibFade = juce::jlimit (0.0, 1.0, calibFade + (fadingOut ? -fadeStep : fadeStep));
            const double s = noise.next() * calRef.gain * calibFade;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.getWritePointer (ch)[i] = (T) s;
            ++calibSamples;
        }
        calibSecondsLeft.store ((float) juce::jmax (0.0, (double) (calibTotal - calibSamples) / sr));
        if ((calibStopping.load() || calibSamples >= calibTotal) && calibFade <= 0.0)
            calibrating.store (false);
        return; // nao mede o proprio ruido
    }

    // ---------------- medicao: o audio NAO e alterado ----------------
    const bool lead = shared->tryLead (this);
    if (! lead)
        return;

    int i = 0;
    while (i < n)
    {
        const int todo = juce::jmin (n - i, windowLen - windowPos);
        for (int ch = 0; ch < nch; ++ch)
        {
            const T* x = buffer.getReadPointer (ch, i);
            auto& w = weighting[(size_t) ch];
            double acc = 0.0;
            for (int k = 0; k < todo; ++k)
            {
                const double y = w.process ((double) x[k]);
                acc += y * y;
            }
            windowSum += acc / nch;
        }
        windowPos += todo;
        i += todo;
        if (windowPos >= windowLen)
            endOfWindow();
    }
}

void MeiaNoitePausaProcessor::endOfWindow()
{
    const double ms = windowSum / windowLen;
    windowSum = 0.0;
    windowPos = 0;

    if (! levelsPrimed) { msSlow = ms; ms1Min = ms; levelsPrimed = true; }
    msSlow += (ms - msSlow) * aSlow;
    ms1Min += (ms - ms1Min) * a1Min;

    auto& s = *shared;
    const double offset = (double) s.calibDbA.load() - calRef.refADbFs;
    const double level = pausa::msToDb (ms) + offset;

    s.levelNow.store ((float) (pausa::msToDb (msSlow) + offset));
    s.level1Min.store ((float) (pausa::msToDb (ms1Min) + offset));
    s.lastWindowTick.store (juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter()));

    pausa::atomicAdd (s.dose, pausa::doseIncrement (level, kWindowSecs));

    if (level > pausa::kListenThresholdDb)
    {
        pausa::atomicAdd (s.listenSecondsToday, kWindowSecs);
        s.lastLoudMs.store (pausa::Shared::nowMs());
        if (level > s.peakToday.load())
            s.peakToday.store ((float) level);
    }
}

juce::AudioProcessorEditor* MeiaNoitePausaProcessor::createEditor()
{
    return new MeiaNoitePausaEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MeiaNoitePausaProcessor();
}

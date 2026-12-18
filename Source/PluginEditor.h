#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "../MNKit/MNKit.h"

class MeiaNoitePausaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MeiaNoitePausaEditor (MeiaNoitePausaProcessor&);
    ~MeiaNoitePausaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    enum class Mood { ok, info, warn, danger };
    struct Status { juce::String text; Mood mood; };
    Status computeStatus() const;

    void drawDose (juce::Graphics&, juce::Rectangle<float>);
    void drawLevel (juce::Graphics&, juce::Rectangle<float>);
    void drawTile (juce::Graphics&, juce::Rectangle<float>, const juce::String& caption,
                   const juce::String& value, const juce::String& sub, float progress, bool alert);
    void drawStatus (juce::Graphics&, juce::Rectangle<float>);

    MeiaNoitePausaProcessor& proc;
    pausa::Shared& shared;
    mn::LookAndFeel lnf;

    juce::Slider calibKnob, reminderKnob;
    juce::TextButton calibButton { "CALIBRAR" }, breakButton { "FIZ UMA PAUSA" }, resetButton { "ZERAR DIA" };

    juce::Rectangle<int> doseArea, levelArea, tilesArea, controlsArea, statusArea;
    juce::Rectangle<int> calibCaption, reminderCaption, calibNote;

    double resetArmedUntil = 0.0;
    float pulse = 0.0f;
    int64_t frame = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeiaNoitePausaEditor)
};

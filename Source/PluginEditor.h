#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class SwellAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit SwellAudioProcessorEditor (SwellAudioProcessor&);
    ~SwellAudioProcessorEditor() override = default;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override { repaint(); }
    SwellAudioProcessor& processor;

    juce::Slider amountKnob, mixKnob, reverbKnob, toneKnob, bpmKnob;
    juce::TextButton captureBtn { "CAPTURE" }, loopBtn { "LOOP" }, triggerBtn { "PLAY RISER" },
                     randomBtn { "RANDOM" };
    juce::TextButton phoneBtn { "PHONE" }, chorusBtn { "CHORUS" },
                     driveBtn { "DRIVE" }, tremoloBtn { "TREMOLO" };
    juce::ComboBox lengthBox, modeBox;
    std::array<juce::TextButton, 6> presetBtns;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<SliderAtt> amountAtt, mixAtt, reverbAtt, toneAtt, bpmAtt;
    std::unique_ptr<ButtonAtt> captureAtt, loopAtt, phoneAtt, chorusAtt, driveAtt, tremoloAtt;
    std::unique_ptr<ComboAtt> lengthAtt, modeAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SwellAudioProcessorEditor)
};

#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <array>
#include <vector>

// SWELL — reverse reverb riser made from the audio coming into the mixer.
// It continuously captures the input loop; the riser voice plays the last
// 1/2/4/8 bars backwards through reverb with a swell envelope that rises
// to the end of the cycle, so the transition is built from your own loop.
class SwellAudioProcessor : public juce::AudioProcessor
{
public:
    SwellAudioProcessor();
    ~SwellAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SWELL"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 6; }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    void triggerRiser() { triggerFlag.store (true); }
    float getPhase() const { return phaseDisplay.load(); }
    float getHostBpm() const { return hostBpmDisplay.load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void applyPreset (int index);

    int currentProgram = 0;
    double sr = 44100.0;

    // Capture buffer: 20 s stereo, circular. Preallocated in prepareToPlay.
    static constexpr int maxCaptureSeconds = 20;
    std::vector<float> capL, capR;
    int capSize = 0;
    int writePos = 0;
    long long samplesCaptured = 0;

    // Riser voice state
    long long cyclePos = 0;      // position inside current riser cycle
    long long cycleLength = 1;   // samples
    int cycleEndPos = 0;         // capture index the reverse read starts from
    bool riserPlaying = true;
    std::atomic<bool> triggerFlag { false };
    std::atomic<float> phaseDisplay { 0.0f };
    std::atomic<float> hostBpmDisplay { 0.0f };

    // Simple Schroeder reverb (4 combs + 2 allpass per channel)
    struct Comb { std::vector<float> buf; int idx = 0; float fb = 0.84f; float damp = 0.2f; float lp = 0.0f;
        float process (float in) { float out = buf[(size_t) idx]; lp = out * (1.0f - damp) + lp * damp; buf[(size_t) idx] = in + lp * fb; idx = (idx + 1) % (int) buf.size(); return out; } };
    struct Allpass { std::vector<float> buf; int idx = 0; float g = 0.5f;
        float process (float in) { float b = buf[(size_t) idx]; float out = -in + b; buf[(size_t) idx] = in + b * g; idx = (idx + 1) % (int) buf.size(); return out; } };
    std::array<Comb, 4> combsL, combsR;
    std::array<Allpass, 2> apsL, apsR;

    // Chorus delay
    std::vector<float> chorusBufL, chorusBufR;
    int chorusIdx = 0;
    double chorusPhase = 0.0;
    double tremPhase = 0.0;

    // One-pole filters
    float hpStateL = 0, hpStateR = 0, lpStateL = 0, lpStateR = 0;
    float phoneHpL = 0, phoneHpR = 0, phoneLpL = 0, phoneLpR = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SwellAudioProcessor)
};

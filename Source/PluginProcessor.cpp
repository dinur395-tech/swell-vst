#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

static float onePoleCoeff (float freq, double sampleRate)
{
    return 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * freq / (float) sampleRate);
}

juce::AudioProcessorValueTreeState::ParameterLayout SwellAudioProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto pct = [] (const char* id, const char* name, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), def,
            juce::AudioParameterFloatAttributes().withLabel ("%"));
    };
    auto toggle = [] (const char* id, const char* name, bool def)
    {
        return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def);
    };

    p.push_back (pct ("amount", "Swell Amount", 70.0f));
    p.push_back (pct ("mix", "Mix", 50.0f));
    p.push_back (pct ("reverb", "Reverb", 65.0f));
    p.push_back (pct ("tone", "Tone", 60.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "length", 1 }, "Length",
        juce::StringArray { "1 Bar", "2 Bars", "4 Bars", "8 Bars" }, 2));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "mode", 1 }, "Mode",
        juce::StringArray { "VOX", "INST" }, 1));
    p.push_back (toggle ("capture", "Capture", true));
    p.push_back (toggle ("loop", "Loop Riser", true));
    p.push_back (toggle ("phone", "Phone", false));
    p.push_back (toggle ("chorus", "Chorus", false));
    p.push_back (toggle ("drive", "Drive", false));
    p.push_back (toggle ("tremolo", "Tremolo", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "bpm", 1 }, "Manual BPM",
        juce::NormalisableRange<float> (60.0f, 200.0f, 0.1f), 95.0f,
        juce::AudioParameterFloatAttributes().withLabel ("BPM")));
    return { p.begin(), p.end() };
}

SwellAudioProcessor::SwellAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SWELL", createLayout())
{
}

bool SwellAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void SwellAudioProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    capSize = (int) (sr * maxCaptureSeconds);
    capL.assign ((size_t) capSize, 0.0f);
    capR.assign ((size_t) capSize, 0.0f);
    writePos = 0;
    samplesCaptured = 0;
    cyclePos = 0;
    riserPlaying = true;

    const int combSizes[4] = { 1557, 1617, 1491, 1422 };
    const int apSizes[2] = { 556, 441 };
    double scale = sr / 44100.0;
    for (int i = 0; i < 4; ++i)
    {
        combsL[(size_t) i].buf.assign ((size_t) (combSizes[i] * scale), 0.0f);
        combsR[(size_t) i].buf.assign ((size_t) ((combSizes[i] + 23) * scale), 0.0f);
        combsL[(size_t) i].idx = combsR[(size_t) i].idx = 0;
        combsL[(size_t) i].lp = combsR[(size_t) i].lp = 0.0f;
    }
    for (int i = 0; i < 2; ++i)
    {
        apsL[(size_t) i].buf.assign ((size_t) (apSizes[i] * scale), 0.0f);
        apsR[(size_t) i].buf.assign ((size_t) ((apSizes[i] + 17) * scale), 0.0f);
        apsL[(size_t) i].idx = apsR[(size_t) i].idx = 0;
    }
    chorusBufL.assign ((size_t) (sr * 0.05), 0.0f);
    chorusBufR.assign ((size_t) (sr * 0.05), 0.0f);
    chorusIdx = 0;
    hpStateL = hpStateR = lpStateL = lpStateR = 0.0f;
    phoneHpL = phoneHpR = phoneLpL = phoneLpR = 0.0f;
}

void SwellAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    auto* inL = buffer.getReadPointer (0);
    auto* inR = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : inL;
    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : outL;

    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    const float amount = get ("amount") / 100.0f;
    const float mix = get ("mix") / 100.0f;
    const float reverbAmt = get ("reverb") / 100.0f;
    const float tone = get ("tone") / 100.0f;
    const int lengthIdx = (int) get ("length");
    const int mode = (int) get ("mode"); // 0 VOX, 1 INST
    const bool capture = get ("capture") > 0.5f;
    const bool loop = get ("loop") > 0.5f;
    const bool phone = get ("phone") > 0.5f;
    const bool chorus = get ("chorus") > 0.5f;
    const bool drive = get ("drive") > 0.5f;
    const bool tremolo = get ("tremolo") > 0.5f;

    double bpm = get ("bpm");
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto hostBpm = pos->getBpm())
                if (*hostBpm > 20.0) { bpm = *hostBpm; hostBpmDisplay.store ((float) bpm); }

    const double bars = (double) (1 << lengthIdx); // 1,2,4,8
    const long long newCycleLength = juce::jmax (1LL, (long long) (bars * 4.0 * 60.0 / bpm * sr));
    if (newCycleLength != cycleLength)
    {
        cycleLength = newCycleLength;
        if (cyclePos >= cycleLength) cyclePos = 0;
    }

    if (triggerFlag.exchange (false))
    {
        cyclePos = 0;
        cycleEndPos = writePos;
        riserPlaying = true;
    }

    // Filter coefficients: VOX focuses the voice band, INST keeps it wide.
    const float hpFreq = mode == 0 ? 300.0f : 70.0f;
    const float lpFreq = (mode == 0 ? 3500.0f : 9000.0f) * (0.3f + tone * 1.4f);
    const float hpC = onePoleCoeff (hpFreq, sr);
    const float lpC = onePoleCoeff (juce::jmin (lpFreq, 16000.0f), sr);
    const float phoneHpC = onePoleCoeff (450.0f, sr);
    const float phoneLpC = onePoleCoeff (2800.0f, sr);
    const float combFb = 0.72f + reverbAmt * 0.22f;
    for (auto& c : combsL) c.fb = combFb;
    for (auto& c : combsR) c.fb = combFb;

    const int chorusSize = (int) chorusBufL.size();
    const double tremRate = bpm / 60.0 * 2.0; // 8th notes

    for (int i = 0; i < numSamples; ++i)
    {
        const float dryL = inL[i];
        const float dryR = inR[i];

        if (capture)
        {
            capL[(size_t) writePos] = dryL;
            capR[(size_t) writePos] = dryR;
            writePos = (writePos + 1) % capSize;
            ++samplesCaptured;
        }

        float wetL = 0.0f, wetR = 0.0f;
        if (riserPlaying && samplesCaptured > 1024)
        {
            if (cyclePos == 0)
                cycleEndPos = writePos; // latch newest audio at cycle start

            const float phase = (float) cyclePos / (float) cycleLength;
            // Reverse read: walk backwards from the latched end point.
            long long back = cyclePos % capSize;
            int idx = (int) ((cycleEndPos - 1 - back) % capSize);
            if (idx < 0) idx += capSize;
            float revL = capL[(size_t) idx];
            float revR = capR[(size_t) idx];

            // Swell envelope: quiet start, rising hard into the end,
            // tiny fade at the very end to avoid a click on loop restart.
            float env = std::pow (phase, 1.6f);
            if (phase > 0.985f) env *= (1.0f - phase) / 0.015f;
            if (phase < 0.01f) env *= phase / 0.01f;

            revL *= env;
            revR *= env;

            // Mode / tone filters
            hpStateL += hpC * (revL - hpStateL);
            hpStateR += hpC * (revR - hpStateR);
            float fL = revL - hpStateL;
            float fR = revR - hpStateR;
            lpStateL += lpC * (fL - lpStateL);
            lpStateR += lpC * (fR - lpStateR);
            fL = lpStateL; fR = lpStateR;

            if (phone)
            {
                phoneHpL += phoneHpC * (fL - phoneHpL);
                phoneHpR += phoneHpC * (fR - phoneHpR);
                phoneLpL += phoneLpC * ((fL - phoneHpL) - phoneLpL);
                phoneLpR += phoneLpC * ((fR - phoneHpR) - phoneLpR);
                fL = phoneLpL * 1.4f;
                fR = phoneLpR * 1.4f;
            }
            if (drive)
            {
                fL = std::tanh (fL * 2.5f) * 0.8f;
                fR = std::tanh (fR * 2.5f) * 0.8f;
            }
            if (chorus && chorusSize > 0)
            {
                chorusBufL[(size_t) chorusIdx] = fL;
                chorusBufR[(size_t) chorusIdx] = fR;
                double mod = 0.012 + 0.006 * std::sin (chorusPhase);
                int d = juce::jlimit (1, chorusSize - 1, (int) (mod * sr));
                int rIdx = chorusIdx - d;
                if (rIdx < 0) rIdx += chorusSize;
                fL = 0.6f * fL + 0.4f * chorusBufL[(size_t) rIdx];
                fR = 0.6f * fR + 0.4f * chorusBufR[(size_t) rIdx];
                chorusIdx = (chorusIdx + 1) % chorusSize;
                chorusPhase += 2.0 * juce::MathConstants<double>::pi * 0.35 / sr;
            }

            // Reverb fed by the reversed signal — the classic reverse swell.
            float verbL = 0.0f, verbR = 0.0f;
            for (auto& c : combsL) verbL += c.process (fL);
            for (auto& c : combsR) verbR += c.process (fR);
            verbL *= 0.25f; verbR *= 0.25f;
            for (auto& a : apsL) verbL = a.process (verbL);
            for (auto& a : apsR) verbR = a.process (verbR);

            wetL = fL * (1.0f - reverbAmt * 0.7f) + verbL * reverbAmt * 1.6f;
            wetR = fR * (1.0f - reverbAmt * 0.7f) + verbR * reverbAmt * 1.6f;

            if (tremolo)
            {
                float trem = 0.55f + 0.45f * (float) std::sin (tremPhase);
                wetL *= trem; wetR *= trem;
                tremPhase += 2.0 * juce::MathConstants<double>::pi * tremRate / sr;
            }

            wetL *= amount * 1.4f;
            wetR *= amount * 1.4f;

            phaseDisplay.store (phase);
            ++cyclePos;
            if (cyclePos >= cycleLength)
            {
                cyclePos = 0;
                if (! loop) riserPlaying = false;
            }
        }

        float oL = dryL * (1.0f - mix * 0.85f) + wetL * mix;
        float oR = dryR * (1.0f - mix * 0.85f) + wetR * mix;
        outL[i] = std::tanh (oL);
        if (outR != outL) outR[i] = std::tanh (oR);
    }
}

const juce::String SwellAudioProcessor::getProgramName (int index)
{
    static const char* names[] = { "Dark Riser", "Vocal Swell", "Trap Transition",
                                   "Horror Rise", "Clean Rise", "Reverse Void" };
    return names[juce::jlimit (0, 5, index)];
}

void SwellAudioProcessor::setCurrentProgram (int index)
{
    currentProgram = juce::jlimit (0, 5, index);
    applyPreset (currentProgram);
}

void SwellAudioProcessor::applyPreset (int index)
{
    struct P { float amount, mix, reverb, tone; int length, mode; bool phone, chorus, drive, tremolo; };
    static const P presets[6] = {
        { 75, 55, 70, 45, 2, 1, false, false, true,  false }, // Dark Riser
        { 70, 50, 80, 65, 2, 0, false, true,  false, false }, // Vocal Swell
        { 85, 60, 55, 70, 1, 1, false, false, true,  true  }, // Trap Transition
        { 90, 65, 90, 30, 3, 1, false, false, true,  true  }, // Horror Rise
        { 60, 45, 50, 80, 2, 1, false, true,  false, false }, // Clean Rise
        { 95, 70, 95, 50, 3, 0, true,  false, false, false }, // Reverse Void
    };
    const auto& pr = presets[juce::jlimit (0, 5, index)];
    auto set = [this] (const char* id, float v)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    set ("amount", pr.amount); set ("mix", pr.mix); set ("reverb", pr.reverb);
    set ("tone", pr.tone); set ("length", (float) pr.length); set ("mode", (float) pr.mode);
    set ("phone", pr.phone ? 1.0f : 0.0f); set ("chorus", pr.chorus ? 1.0f : 0.0f);
    set ("drive", pr.drive ? 1.0f : 0.0f); set ("tremolo", pr.tremolo ? 1.0f : 0.0f);
    triggerRiser();
}

void SwellAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SwellAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* SwellAudioProcessor::createEditor()
{
    return new SwellAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SwellAudioProcessor();
}

#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>
#include <cmath>

// Circular delay line with linear interpolation
class DelayLine
{
public:
    void prepare (int minSize)
    {
        int n = 1;
        while (n < minSize) n <<= 1;
        buf.assign ((size_t) n, 0.0f);
        mask = n - 1;
        w = 0;
    }

    void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }

    // delay >= 1 sample
    float read (float delay) const
    {
        const float rp = (float) w - delay;
        const int i0 = (int) std::floor (rp);
        const float frac = rp - (float) i0;
        const float a = buf[(size_t) (i0 & mask)];
        const float b = buf[(size_t) ((i0 + 1) & mask)];
        return a + frac * (b - a);
    }

    // back = 0 -> newest sample
    float tap (int back) const { return buf[(size_t) ((w - 1 - back) & mask)]; }

private:
    std::vector<float> buf;
    int mask = 0, w = 0;
};

class VocalChoirProcessor : public juce::AudioProcessor
{
public:
    VocalChoirProcessor();
    ~VocalChoirProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Vocal Choir"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    static constexpr int kVoices = 4;
    static constexpr int kDouble = 4;

    bool detectPitch (float& freqHz);
    static int harmonySemis (float midiNote, int key, int scaleIdx, int degrees);

    juce::AudioProcessorValueTreeState apvts;

    DelayLine delay;
    double sr = 44100.0;

    // pitch detector (YIN)
    std::vector<float> xbuf, dbuf;
    int yinW = 0, yinTauMin = 0, yinTauMax = 0, hop = 0, hopCount = 0;
    int voicedHold = 0, holdSamples = 0;
    float voicedGain = 0.0f;

    float tgtSemis[kVoices] { 0, 0, 0, 0 };
    float curSemis[kVoices] { 0, 0, 0, 0 };
    float harmPhase[kVoices] { 0.0f, 0.27f, 0.55f, 0.81f };
    float vibPhase[kVoices] { 0.0f, 0.3f, 0.6f, 0.9f };
    float lfoPhase[kDouble] { 0.0f, 0.25f, 0.5f, 0.75f };

    float lpTone[2] { 0.0f, 0.0f };
    float lpLow[2] { 0.0f, 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChoirProcessor)
};

#pragma once
#include <JuceHeader.h>
#include "Dsp.h"

struct Slot
{
    juce::AudioBuffer<float> buf;
    double sr = 44100.0;
    juce::String name, path;
    float start = 0.f, end = 1.f, level = 1.f, speed = 1.f;
    bool loop = false, gate = false, reverse = false, lofi = false, stereo = true;
    int choke = 0;          // 0 = none, 1..4
    double bpm = 0.0;       // sample tempo (0 = unknown)
    bool loaded() const { return buf.getNumSamples() > 0; }
};

class DX404Processor : public juce::AudioProcessor
{
public:
    static constexpr int kPads = 12, kBanks = 10, kSlots = kPads * kBanks, kVoices = 24;

    DX404Processor();
    ~DX404Processor() override = default;

    // ---- juce::AudioProcessor ----
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "DX404 Clone"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- shared state (UI <-> audio) ----
    juce::AudioProcessorValueTreeState apvts;
    Slot slots[kSlots];
    juce::SpinLock lock;   // guards slots[] and the record buffer

    std::atomic<int> curBank { 0 }, curPad { 0 }, fxMode { 0 }, mfxIndex { 0 }, editMode { 0 }, baseNote { 36 };
    std::atomic<bool> chromatic { false }, vel12 { false }, fxLimit { false }, hostSync { false },
                      fullRange { false }, pitchTime { false }, hold { false }, extSource { false }, midiLearn { false }, subPad { false };
    std::atomic<uint32_t> litPads { 0 };
    std::atomic<float> playhead { -1.f };      // absolute 0..1 position inside the current pad's sample
    std::atomic<double> hostBpmShown { 120.0 };
    std::atomic<int> recState { 0 };           // 0 idle, 1 recording, 2 finished (waiting for UI to store)
    std::atomic<int> recSource { 0 };          // 0 = input bus (REC), 1 = own output (RESAMPLE)
    std::atomic<bool> looperActive { false };

    int curSlot() const { return curBank.load() * kPads + curPad.load(); }

    // ---- operations (message thread) ----
    void padEvent (int pad, bool down, float vel = 1.f);
    bool loadFile (int slotIndex, const juce::File& f);
    void clearSlot (int slotIndex);
    void copySlot (int from, int to);
    void swapSlots (int a, int b);
    void trimSilence (int slotIndex);
    void startRecording (int source);
    void stopRecording();
    void cancelRecording();
    void finishRecording();
    void stopAll (bool keepCurrent);
    void saveBank (const juce::File& f);
    bool loadBank (const juce::File& f);

private:
    struct Voice
    {
        bool active = false, releasing = false;
        int slot = 0, key = -1, pad = 0;
        double pos = 0.0, rate = 1.0;
        float gain = 1.f, rel = 1.f, holdL = 0.f, holdR = 0.f;
        int holdCnt = 0;
        uint32_t age = 0;
        bool gInit = false;
        double gStart[2] = { 0.0, 0.0 };
        float gPh[2] = { 0.f, 0.5f };
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static void slotToXml (const Slot&, juce::XmlElement&);
    static void slotFromXml (Slot&, const juce::XmlElement&);

    void noteOn (int note, float vel);
    void noteOff (int note);
    void renderVoices (float* L, float* R, int n);
    void startVoice (int slotIdx, int pad, int key, double ratio, float gain);

    Voice voices[kVoices];
    uint32_t voiceAge = 0;
    double sr = 44100.0, hostBpm = 120.0;
    juce::MidiMessageCollector uiMidi;
    juce::AudioFormatManager formats;
    dx::FxEngine fx;
    std::atomic<int> stopRequest { -1 };       // -1 none, 0 all, 1 all except current pad
    std::vector<float> recL, recR;
    double subCounter = 0.0;
    float lastVol = 0.8f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DX404Processor)
};

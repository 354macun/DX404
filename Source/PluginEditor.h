#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

//==============================================================================
class DX404Look : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
};

// one generic hardware-style button (used for pads, FX buttons, mode buttons ...)
class Btn : public juce::Component
{
public:
    juce::String text;
    float fontSize = 9.f;
    bool big = false;
    std::function<bool()> lit, mark;
    std::function<void()> onDown, onUp, onRight;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    bool pressed = false;
};

class DX404Processor;

class DisplayComp : public juce::Component
{
public:
    DisplayComp (DX404Processor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    juce::String message;
    double messageUntil = 0.0;
    float reelAngle = 0.f;
private:
    void updatePeaks();
    DX404Processor& proc;
    std::vector<float> peaks;
    int peakSlot = -1, peakLen = -1;
    const float* peakPtr = nullptr;
};

class FxList : public juce::Component
{
public:
    FxList (DX404Processor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    DX404Processor& proc;
};

class PanelContent : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 560, H = 940;
    PanelContent (DX404Processor&);
    ~PanelContent() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    int padAtPoint (juce::Point<int>) const;   // -1 if none
    void loadDropped (const juce::Array<juce::File>&, int pad);

private:
    void timerCallback() override;
    void knobChanged (int i);
    void syncKnobs();
    void handleFunc (int pad);
    void pickFile (bool save, const juce::String& title, const juce::String& wildcard,
                   std::function<void (juce::File)> cb);
    void flash (const juce::String&, int ms = 1200);
    void tap();
    void toggleSlotFlag (bool Slot::*flag);
    template <typename F> void withSlot (F f)
    {
        juce::SpinLock::ScopedLockType sl (proc.lock);
        f (proc.slots[proc.curSlot()]);
    }

    DX404Processor& proc;
    DX404Look look;
    juce::Slider knobs[4];
    DisplayComp display;
    FxList fxList;
    Btn fxBtn[6], sampleBtn[4], editBtn[2], tapBtn, delBtn, recBtn, resBtn, modeBtn[5],
        cancelBtn, remainBtn, markBtn, bankBtn[5], funcBtn, pads[12], holdBtn, extBtn, subBtn;
    bool funcMode = false;
    int pendingFn = 0;                     // 1 = copy, 2 = swap (waiting for destination pad)
    int pendingFrom = 0;
    bool padAsNote[12] = {};
    std::vector<double> taps;
    std::shared_ptr<juce::FileChooser> chooser;
    int tickCount = 0;
};

//==============================================================================
class DX404Editor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget
{
public:
    explicit DX404Editor (DX404Processor&);
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int x, int y) override;
private:
    PanelContent content;
};

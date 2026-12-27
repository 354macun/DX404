#include "PluginEditor.h"

namespace
{
juce::Font mkFont (float h, bool bold = true, bool mono = false)
{
    const juce::String face = mono ? juce::String ("Courier New") : juce::Font::getDefaultSansSerifFontName();
    return juce::Font (juce::FontOptions (face, h, bold ? juce::Font::bold : juce::Font::plain));
}
const juce::Colour kOrange (0xffff7a38), kDark (0xff25282d), kInk (0xff2a2d31);
}

//==============================================================================
void DX404Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                  float a0, float a1, juce::Slider&)
{
    auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.f);
    const auto c = b.getCentre();
    const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
    g.setColour (juce::Colour (0xff131518)); g.fillEllipse (b);
    g.setColour (juce::Colour (0xff3d4148)); g.drawEllipse (b, 2.f);
    auto k = b.reduced (r * 0.26f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff7f8f9), k.getX(), k.getY(),
                                             juce::Colour (0xffa9adb3), k.getRight(), k.getBottom(), false));
    g.fillEllipse (k);
    const float ang = a0 + pos * (a1 - a0);
    const juce::Point<float> p (c.x + r * 0.80f * std::sin (ang), c.y - r * 0.80f * std::cos (ang));
    g.setColour (juce::Colours::white);
    g.fillEllipse (juce::Rectangle<float> (5.f, 5.f).withCentre (p));
}

//==============================================================================
void Btn::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.5f);
    const bool on = lit && lit();
    g.setColour (juce::Colour (0xff2b2e33)); g.fillRoundedRectangle (b, 6.f);
    auto face = b.reduced (2.5f);
    if (pressed) face = face.translated (0.f, 1.f);
    g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xffffa26a) : juce::Colour (0xffe6e9ec), face.getX(), face.getY(),
                                             on ? juce::Colour (0xffe8651f) : juce::Colour (0xffbcc0c6), face.getX(), face.getBottom(), false));
    g.fillRoundedRectangle (face, 4.5f);
    g.setColour (kInk);
    if (big)
    {
        g.setFont (mkFont (30.f, true, true));
        g.drawText (text, face.toNearestInt(), juce::Justification::centred);
    }
    else
    {
        g.setFont (mkFont (fontSize));
        g.drawFittedText (text, face.toNearestInt().reduced (2, 1), juce::Justification::centred, 2, 0.75f);
    }
    if (mark && mark())
    {
        g.setColour (kOrange.darker (0.3f));
        g.fillEllipse (face.getRight() - 12.f, face.getBottom() - 12.f, 6.f, 6.f);
    }
}

void Btn::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onRight) onRight(); return; }
    pressed = true; repaint();
    if (onDown) onDown();
}

void Btn::mouseUp (const juce::MouseEvent&)
{
    if (! pressed) return;
    pressed = false; repaint();
    if (onUp) onUp();
}

//==============================================================================
void DisplayComp::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (2.f);
    g.setColour (juce::Colour (0xff101113)); g.fillEllipse (b);
    g.setColour (juce::Colour (0xff3a3d42)); g.drawEllipse (b, 3.f);
    const auto c = b.getCentre();
    const double now = juce::Time::getMillisecondCounterHiRes();

    const int bank = proc.curBank.load(), pad = proc.curPad.load();
    const int mode = proc.fxMode.load(), mfx = proc.mfxIndex.load();
    juce::String top;
    top << juce::String::charToString ((juce::juce_wchar) ('A' + bank)) << "-" << (pad + 1) << " "
        << dx::modeName (mode, mfx) << " BPM";

    auto band = juce::Rectangle<float> (c.x - 78.f, c.y - 52.f, 156.f, 17.f);
    g.setColour (juce::Colours::white); g.fillRect (band);
    g.setColour (juce::Colours::black); g.setFont (mkFont (11.f, true, true));
    g.drawFittedText (top, band.toNearestInt(), juce::Justification::centred, 1, 0.7f);

    if (proc.looperActive.load())
    {
        for (int k = 0; k < 2; ++k)
        {
            const juce::Point<float> rc (c.x + (k == 0 ? -36.f : 36.f), c.y + 8.f);
            g.setColour (juce::Colours::white);
            g.drawEllipse (juce::Rectangle<float> (46.f, 46.f).withCentre (rc), 2.5f);
            for (int s = 0; s < 3; ++s)
            {
                const float a = reelAngle + (float) s * 2.0944f;
                g.drawLine (rc.x, rc.y, rc.x + 21.f * std::sin (a), rc.y - 21.f * std::cos (a), 2.5f);
            }
        }
        return;
    }

    g.setColour (juce::Colours::white);
    if (now < messageUntil)
    {
        g.setFont (mkFont (message.length() > 4 ? 22.f : 48.f, true, true));
        g.drawFittedText (message, juce::Rectangle<int> ((int) c.x - 74, (int) c.y - 24, 148, 80),
                          juce::Justification::centred, 2, 0.6f);
        return;
    }
    const auto& s = proc.slots[proc.curSlot()];
    if (proc.editMode.load() != 0)
    {
        // sample editor: waveform with start / end markers and playhead
        updatePeaks();
        const auto area = juce::Rectangle<float> (c.x - 76.f, c.y - 26.f, 152.f, 70.f);
        const float mid = area.getCentreY();
        const int nb = (int) peaks.size();
        g.setColour (juce::Colour (0xff6d7178));
        for (int i = 0; i < nb; ++i)
        {
            const float x = area.getX() + area.getWidth() * (float) i / (float) juce::jmax (1, nb);
            const float h = juce::jmax (1.f, peaks[(size_t) i] * area.getHeight() * 0.5f);
            const bool inside = (float) i / (float) juce::jmax (1, nb) >= s.start && (float) i / (float) juce::jmax (1, nb) <= s.end;
            g.setColour (inside ? juce::Colours::white : juce::Colour (0xff4a4d53));
            g.drawLine (x, mid - h, x, mid + h, 1.f);
        }
        g.setColour (kOrange);
        g.drawLine (area.getX() + area.getWidth() * s.start, area.getY(), area.getX() + area.getWidth() * s.start, area.getBottom(), 2.f);
        g.drawLine (area.getX() + area.getWidth() * s.end, area.getY(), area.getX() + area.getWidth() * s.end, area.getBottom(), 2.f);
        const float ph = proc.playhead.load();
        if (ph >= 0.f)
        {
            g.setColour (juce::Colours::lightgreen);
            g.drawLine (area.getX() + area.getWidth() * ph, area.getY(), area.getX() + area.getWidth() * ph, area.getBottom(), 1.5f);
        }
        if (nb == 0)
        {
            g.setColour (juce::Colours::white); g.setFont (mkFont (14.f, true, true));
            g.drawText ("NO SAMPLE", area.toNearestInt(), juce::Justification::centred);
        }
        return;
    }
    const int bpm = (int) std::round (s.bpm > 1.0 ? s.bpm : proc.hostBpmShown.load());
    g.setFont (mkFont (66.f, true, true));
    g.drawText (juce::String (bpm), juce::Rectangle<int> ((int) c.x - 80, (int) c.y - 34, 160, 90), juce::Justification::centred);
}

void DisplayComp::updatePeaks()
{
    const int idx = proc.curSlot();
    juce::SpinLock::ScopedLockType sl (proc.lock);
    const auto& s = proc.slots[idx];
    const int N = s.buf.getNumSamples();
    const float* d = N > 0 ? s.buf.getReadPointer (0) : nullptr;
    if (idx == peakSlot && N == peakLen && d == peakPtr) return;
    peakSlot = idx; peakLen = N; peakPtr = d;
    peaks.clear();
    if (N <= 0) return;
    const int bins = 150;
    peaks.assign ((size_t) bins, 0.f);
    for (int b = 0; b < bins; ++b)
    {
        const int i0 = (int) ((juce::int64) N * b / bins), i1 = juce::jmax (i0 + 1, (int) ((juce::int64) N * (b + 1) / bins));
        const int stride = juce::jmax (1, (i1 - i0) / 64);
        float m = 0.f;
        for (int i = i0; i < i1 && i < N; i += stride) m = juce::jmax (m, std::fabs (d[i]));
        peaks[(size_t) b] = juce::jmin (1.f, m);
    }
}

//==============================================================================
void FxList::paint (juce::Graphics& g)
{
    const float lh = (float) getHeight() / 24.f;
    g.setFont (mkFont (7.4f, true, true));
    for (int i = 0; i < 24; ++i)
    {
        const bool sel = proc.fxMode.load() == 6 && proc.mfxIndex.load() == i;
        auto r = juce::Rectangle<float> (0.f, (float) i * lh, (float) getWidth(), lh);
        if (sel) { g.setColour (kOrange); g.fillRect (r); }
        g.setColour (sel ? juce::Colours::black : juce::Colour (0xff32363c));
        g.drawText (juce::String (i + 1) + " " + dx::kMfxNames[i], r.toNearestInt(), juce::Justification::centredLeft);
    }
}

void FxList::mouseDown (const juce::MouseEvent& e)
{
    const int i = juce::jlimit (0, 23, (int) (e.position.y / ((float) getHeight() / 24.f)));
    if (proc.fxMode.load() == 6 && proc.mfxIndex.load() == i) proc.fxMode = 0;
    else { proc.mfxIndex = i; proc.fxMode = 6; }
    repaint();
}

//==============================================================================
PanelContent::PanelContent (DX404Processor& p) : proc (p), display (p), fxList (p)
{
    auto place = [this] (juce::Component& c, int x, int y, int w, int h) { addAndMakeVisible (c); c.setBounds (x, y, w, h); };

    // knobs
    const int kx[4] = { 74, 190, 306, 422 };
    const char* params[4] = { "volume", "c1", "c2", "c3" };
    for (int i = 0; i < 4; ++i)
    {
        auto& k = knobs[i];
        k.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k.setRotaryParameters (1.25f * juce::MathConstants<float>::pi, 2.75f * juce::MathConstants<float>::pi, true);
        k.setRange (0.0, 1.0);
        k.setLookAndFeel (&look);
        k.setValue (*proc.apvts.getRawParameterValue (params[i]), juce::dontSendNotification);
        k.onValueChange = [this, i] { knobChanged (i); };
        k.onDragStart = [this, i, params] { if (proc.editMode.load() == 0 || i == 0) proc.apvts.getParameter (params[i])->beginChangeGesture(); };
        k.onDragEnd = [this, i, params] { if (proc.editMode.load() == 0 || i == 0) proc.apvts.getParameter (params[i])->endChangeGesture(); };
        place (k, kx[i], 108, 64, 64);
    }

    // FX buttons + display + list
    const char* fxn[6] = { "FILTER\n+ DRIVE", "VOICE\nTRANS", "DELAY", "ISOLATOR", "DJFX\nLOOPER", "MFX" };
    const int fy[6] = { 258, 322, 388, 258, 322, 388 };
    for (int i = 0; i < 6; ++i)
    {
        auto& b = fxBtn[i];
        b.text = fxn[i];
        b.lit = [this, i] { return proc.fxMode.load() == i + 1; };
        b.onDown = [this, i] { proc.fxMode = proc.fxMode.load() == i + 1 ? 0 : i + 1; };
        place (b, i < 3 ? 80 : 388, fy[i], 74, 46);
    }
    place (display, 175, 255, 190, 190);
    place (fxList, 480, 246, 76, 206);

    // sample / bank
    const char* sn[4] = { "LOAD\nSAMPLE", "IMPORT\nBANK", "SAVE\nBANK", "KEY\nBIND" };
    for (int i = 0; i < 4; ++i)
    {
        sampleBtn[i].text = sn[i];
        sampleBtn[i].fontSize = 8.f;
        place (sampleBtn[i], 48 + i * 61, 478, 58, 34);
    }
    sampleBtn[0].onDown = [this]
    {
        pickFile (false, "Load sample", "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg", [this] (juce::File f)
        {
            if (! proc.loadFile (proc.curSlot(), f)) flash ("ERR");
        });
    };
    sampleBtn[1].onDown = [this]
    {
        pickFile (false, "Import bank", "*.dx404bank", [this] (juce::File f)
        {
            flash (proc.loadBank (f) ? "OK" : "ERR");
        });
    };
    sampleBtn[2].onDown = [this]
    {
        pickFile (true, "Save bank", "*.dx404bank", [this] (juce::File f)
        {
            proc.saveBank (f.withFileExtension ("dx404bank")); flash ("SAVED");
        });
    };
    sampleBtn[3].onDown = [this] { proc.midiLearn = true; flash ("PLAY NOTE", 4000); };
    sampleBtn[3].lit = [this] { return proc.midiLearn.load(); };

    // sample edit
    const char* en[2] = { "START/END\nLEVEL", "TIME/\nBPM" };
    for (int i = 0; i < 2; ++i)
    {
        editBtn[i].text = en[i];
        editBtn[i].fontSize = 8.f;
        editBtn[i].lit = [this, i] { return proc.editMode.load() == i + 1; };
        editBtn[i].onDown = [this, i] { proc.editMode = proc.editMode.load() == i + 1 ? 0 : i + 1; syncKnobs(); };
        place (editBtn[i], 318 + i * 72, 478, 66, 34);
    }
    tapBtn.text = "TAP\nTEMPO"; tapBtn.fontSize = 8.f; tapBtn.onDown = [this] { tap(); };
    tapBtn.onRight = [this] { proc.stopAll (false); };
    place (tapBtn, 466, 474, 50, 44);

    // sampling row
    delBtn.text = "DEL"; delBtn.onDown = [this] { proc.clearSlot (proc.curSlot()); };
    place (delBtn, 44, 548, 40, 30);
    recBtn.text = "REC"; resBtn.text = "RESAMPLE"; resBtn.fontSize = 8.f;
    recBtn.lit = [this] { return proc.recState.load() == 1 && proc.recSource.load() == 0; };
    resBtn.lit = [this] { return proc.recState.load() == 1 && proc.recSource.load() == 1; };
    recBtn.onDown = [this] { if (proc.recState.load() == 1) proc.stopRecording(); else proc.startRecording (0); };
    resBtn.onDown = [this] { if (proc.recState.load() == 1) proc.stopRecording(); else proc.startRecording (1); };
    place (recBtn, 98, 548, 46, 30); place (resBtn, 148, 548, 62, 30);

    const char* mn[5] = { "LO-FI", "STEREO", "GATE", "LOOP", "REVERSE" };
    bool Slot::* const flags[5] = { &Slot::lofi, &Slot::stereo, &Slot::gate, &Slot::loop, &Slot::reverse };
    for (int i = 0; i < 5; ++i)
    {
        modeBtn[i].text = mn[i]; modeBtn[i].fontSize = 8.5f;
        auto f = flags[i];
        modeBtn[i].lit = [this, f] { return proc.slots[proc.curSlot()].*f; };
        modeBtn[i].onDown = [this, f] { toggleSlotFlag (f); };
        place (modeBtn[i], 232 + i * 57, 548, 53, 30);
    }

    // cancel / remain / mark / banks / func
    cancelBtn.text = "CANCEL"; cancelBtn.fontSize = 8.f;
    cancelBtn.onDown = [this] { proc.stopAll (false); proc.cancelRecording(); };
    remainBtn.text = "REMAIN"; remainBtn.fontSize = 8.f;
    remainBtn.onDown = [this] { proc.stopAll (true); };
    markBtn.text = "MARK"; markBtn.fontSize = 8.5f;
    markBtn.onDown = [this]
    {
        if (proc.recState.load() == 1) { proc.stopRecording(); return; }
        const float ph = proc.playhead.load();
        if (ph < 0.f) { flash ("PLAY 1ST"); return; }
        withSlot ([ph] (Slot& s) { s.start = juce::jmin (ph, s.end - 0.01f); });
    };
    markBtn.onRight = [this]
    {
        const float ph = proc.playhead.load();
        if (ph >= 0.f) withSlot ([ph] (Slot& s) { s.end = juce::jmax (ph, s.start + 0.01f); });
    };
    place (cancelBtn, 44, 598, 50, 28); place (remainBtn, 100, 598, 54, 28); place (markBtn, 160, 598, 50, 28);
    for (int i = 0; i < 5; ++i)
    {
        bankBtn[i].text = juce::String::charToString ((juce::juce_wchar) ('A' + i)) + "/" + juce::String::charToString ((juce::juce_wchar) ('F' + i));
        bankBtn[i].lit = [this, i] { return proc.curBank.load() % 5 == i; };
        bankBtn[i].onDown = [this, i]
        {
            const int cb = proc.curBank.load();
            proc.curBank = (cb % 5 == i) ? (cb < 5 ? i + 5 : i) : i;
            flash (juce::String::charToString ((juce::juce_wchar) ('A' + proc.curBank.load())), 700);
        };
        place (bankBtn[i], 232 + i * 51, 596, 46, 30);
    }
    funcBtn.text = "FUNC"; funcBtn.fontSize = 8.f;
    funcBtn.lit = [this] { return funcMode; };
    funcBtn.onDown = [this] { funcMode = ! funcMode; };
    place (funcBtn, 492, 596, 40, 30);

    // pads
    for (int i = 0; i < 12; ++i)
    {
        auto& pb = pads[i];
        pb.big = true; pb.text = juce::String (i + 1);
        pb.mark = [this, i] { return proc.slots[proc.curBank.load() * 12 + i].loaded(); };
        pb.lit = [this, i]
        {
            if (funcMode)
                switch (i)
                {
                    case 4: return proc.pitchTime.load();
                    case 5: return proc.chromatic.load();
                    case 6: return proc.vel12.load();
                    case 7: return proc.fxLimit.load();
                    case 8: return proc.midiLearn.load();
                    case 9: return proc.hostSync.load();
                    case 10: return proc.fullRange.load();
                    case 11: return proc.slots[proc.curSlot()].choke > 0;
                    default: return pendingFn != 0 && i == pendingFn - 1;
                }
            return (proc.litPads.load() >> i & 1u) != 0u;
        };
        pb.onDown = [this, i]
        {
            if (pendingFn != 0)
            {
                const int to = proc.curBank.load() * 12 + i;
                if (pendingFn == 1) proc.copySlot (pendingFrom, to); else proc.swapSlots (pendingFrom, to);
                pendingFn = 0; flash ("DONE");
                return;
            }
            if (funcMode) { handleFunc (i); return; }
            padAsNote[i] = true;
            proc.padEvent (i, true);
        };
        pb.onUp = [this, i]
        {
            if (padAsNote[i]) { padAsNote[i] = false; proc.padEvent (i, false); }
        };
        place (pb, 44 + (i % 4) * 90, 648 + (i / 4) * 88, 80, 62);
    }
    holdBtn.text = "HOLD"; holdBtn.lit = [this] { return proc.hold.load(); };
    holdBtn.onDown = [this] { proc.hold = ! proc.hold.load(); };
    extBtn.text = "EXT\nSOURCE"; extBtn.lit = [this] { return proc.extSource.load(); };
    extBtn.onDown = [this] { proc.extSource = ! proc.extSource.load(); };
    subBtn.text = "SUB\nPAD";
    subBtn.onDown = [this] { proc.subPad = true; };
    subBtn.onUp = [this] { proc.subPad = false; };
    for (auto* b : { &holdBtn, &extBtn, &subBtn }) b->fontSize = 13.f;
    place (holdBtn, 410, 648, 104, 62); place (extBtn, 410, 736, 104, 62); place (subBtn, 410, 824, 104, 62);

    startTimerHz (30);
}

void PanelContent::paint (juce::Graphics& g)
{
    const auto all = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd2d5d9), 0.f, 0.f, juce::Colour (0xff9a9ea4), 0.f, (float) H, false));
    g.fillRoundedRectangle (all, 14.f);
    g.setColour (juce::Colour (0x18000000));
    for (int y = 0; y < H; y += 3) g.drawHorizontalLine (y, 0.f, (float) W);
    g.setColour (juce::Colour (0xff2d3a56));                           // blue edge strip like the original
    for (int y = 10; y < H - 10; y += 12) g.fillRect (3.f, (float) y, 5.f, 6.f);

    // title
    g.setFont (mkFont (60.f, true, true));
    g.setColour (juce::Colour (0xff5b5f66)); g.drawText ("DX-404", juce::Rectangle<int> (2, 18, W, 64), juce::Justification::centred);
    g.setColour (juce::Colours::white);      g.drawText ("DX-404", juce::Rectangle<int> (0, 16, W, 64), juce::Justification::centred);
    g.setColour (kOrange); g.setFont (mkFont (14.f, true, true));
    g.drawText ("LINEAR WAVE SAMPLER", juce::Rectangle<int> (0, 80, W, 18), juce::Justification::centred);

    // knob tray + labels
    g.setColour (kDark); g.fillRoundedRectangle (48.f, 104.f, 464.f, 72.f, 34.f);
    g.setColour (kInk); g.setFont (mkFont (9.f));
    const char* top[4] = { "VOLUME", "CTRL 1", "CTRL 2", "CTRL 3/MFX" };
    const char* bot[4] = { "MIN        MAX", "CUTOFF\nSTART/TIME", "RESONANCE\nEND/BPM", "DRIVE\nLEVEL" };
    const int kx[4] = { 74, 190, 306, 422 };
    for (int i = 0; i < 4; ++i)
    {
        g.drawText (top[i], kx[i] - 30, 90, 124, 12, juce::Justification::centred);
        g.drawFittedText (bot[i], kx[i] - 30, 180, 124, 24, juce::Justification::centred, 2);
    }

    // FX panel
    g.setColour (kDark); g.fillRoundedRectangle (68.f, 246.f, 404.f, 208.f, 52.f);

    // groups
    g.setColour (kDark);
    g.fillRoundedRectangle (42.f, 472.f, 256.f, 46.f, 8.f);
    g.fillRoundedRectangle (92.f, 542.f, 122.f, 42.f, 8.f);
    g.fillRoundedRectangle (226.f, 542.f, 296.f, 42.f, 8.f);
    g.setColour (juce::Colour (0xffb7bbc1)); g.fillRoundedRectangle (226.f, 590.f, 262.f, 42.f, 8.f);
    g.setColour (kInk); g.setFont (mkFont (8.f));
    g.drawText ("SAMPLE EDIT", 318, 462, 138, 12, juce::Justification::centred);
    g.drawText ("SAMPLING", 92, 528, 122, 12, juce::Justification::centred);
    g.drawText ("SAMPLE MODE", 226, 528, 296, 12, juce::Justification::centred);
    g.drawText ("BANK", 226, 578, 262, 12, juce::Justification::centred);
    g.drawText ("START POINT", 150, 584, 70, 12, juce::Justification::centred);
    g.drawText ("STOP", 44, 628, 50, 12, juce::Justification::centred);
    g.drawText ("CURRENT PAD", 94, 628, 66, 12, juce::Justification::centred);
    g.drawText ("END POINT", 156, 628, 60, 12, juce::Justification::centred);
    g.setColour (juce::Colours::white); g.setFont (mkFont (8.f));
    g.drawText ("SAMPLE / BANK", 48, 460, 100, 12, juce::Justification::centredLeft);

    // pad labels
    const char* lab[12] = { "COPY", "SWAP PADS", "LOAD SAMPLE", "TRIM SILENCE", "PITCH / TIME", "CHROMATIC",
                            "12 VELOCITY", "FX LIMIT", "MIDI LEARN", "HOST BPM", "FULL RANGE", "CHOKE GROUP" };
    for (int i = 0; i < 12; ++i)
    {
        const int x = 44 + (i % 4) * 90, y = 648 + (i / 4) * 88 + 64;
        g.setColour (juce::Colours::black); g.fillRect (x + 2, y, 76, 12);
        g.setColour (funcMode ? kOrange : juce::Colours::white); g.setFont (mkFont (8.f, true, true));
        g.drawText (lab[i], x + 2, y, 76, 12, juce::Justification::centred);
        if (i == proc.curPad.load())
        {
            g.setColour (kOrange); g.drawRoundedRectangle ((float) x - 1.f, (float) y - 65.f, 82.f, 66.f, 6.f, 2.f);
        }
    }
    // screws
    g.setColour (juce::Colour (0xff3b3e44));
    for (auto p : { juce::Point<int> (22, 22), juce::Point<int> (W - 22, 22), juce::Point<int> (22, H - 22), juce::Point<int> (W - 22, H - 22) })
        g.fillEllipse ((float) p.x - 6.f, (float) p.y - 6.f, 12.f, 12.f);
}

//==============================================================================
int PanelContent::padAtPoint (juce::Point<int> p) const
{
    for (int i = 0; i < 12; ++i) if (pads[i].getBounds().contains (p)) return i;
    return -1;
}

void PanelContent::loadDropped (const juce::Array<juce::File>& files, int pad)
{
    int p = pad >= 0 ? pad : proc.curPad.load();
    for (auto& f : files)
    {
        if (! proc.loadFile (proc.curBank.load() * 12 + p, f)) { flash ("ERR"); continue; }
        proc.curPad = p;
        p = (p + 1) % 12;
    }
    repaint();
}

void PanelContent::flash (const juce::String& s, int ms)
{
    display.message = s;
    display.messageUntil = juce::Time::getMillisecondCounterHiRes() + ms;
}

void PanelContent::toggleSlotFlag (bool Slot::*flag)
{
    withSlot ([flag] (Slot& s) { s.*flag = ! (s.*flag); });
}

void PanelContent::pickFile (bool save, const juce::String& title, const juce::String& wildcard, std::function<void (juce::File)> cb)
{
    chooser = std::make_shared<juce::FileChooser> (title, juce::File(), wildcard);
    const int flags = save ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles)
                           : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
    chooser->launchAsync (flags, [cb] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f != juce::File()) cb (f);
    });
}

void PanelContent::tap()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (! taps.empty() && now - taps.back() > 2000.0) taps.clear();
    taps.push_back (now);
    if (taps.size() > 5) taps.erase (taps.begin());
    if (taps.size() >= 2)
    {
        const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
        const double bpm = juce::jlimit (30.0, 300.0, 60000.0 / avg);
        withSlot ([bpm] (Slot& s) { s.bpm = bpm; });
        flash (juce::String ((int) std::round (bpm)), 900);
    }
}

void PanelContent::handleFunc (int pad)
{
    auto toggle = [this] (std::atomic<bool>& a, const char* name)
    {
        a = ! a.load(); flash (juce::String (name) + (a.load() ? " ON" : " OFF"));
    };
    switch (pad)
    {
        case 0:  pendingFn = 1; pendingFrom = proc.curSlot(); flash ("COPY TO?"); break;
        case 1:  pendingFn = 2; pendingFrom = proc.curSlot(); flash ("SWAP WITH?"); break;
        case 2:  sampleBtn[0].onDown(); break;
        case 3:  proc.trimSilence (proc.curSlot()); flash ("TRIMMED"); break;
        case 4:  toggle (proc.pitchTime, "STRETCH"); break;  // with HOST BPM: keep pitch, change tempo
        case 5:  toggle (proc.chromatic, "CHROM"); break;
        case 6:  toggle (proc.vel12, "VEL12"); break;
        case 7:  toggle (proc.fxLimit, "LIMIT"); break;
        case 8:  proc.midiLearn = true; flash ("PLAY NOTE", 4000); break;
        case 9:  toggle (proc.hostSync, "SYNC"); break;
        case 10: toggle (proc.fullRange, "FULL"); break;
        case 11:
            withSlot ([] (Slot& s) { s.choke = (s.choke + 1) % 5; });
            flash ("CHOKE " + juce::String (proc.slots[proc.curSlot()].choke));
            break;
        default: break;
    }
}

//==============================================================================
void PanelContent::knobChanged (int i)
{
    const float v = (float) knobs[i].getValue();
    const char* ids[4] = { "volume", "c1", "c2", "c3" };
    const int em = proc.editMode.load();
    if (i == 0 || em == 0)
    {
        if (auto* p = proc.apvts.getParameter (ids[i])) p->setValueNotifyingHost (v);
    }
    else
    {
        withSlot ([&] (Slot& s)
        {
            if (em == 1)
            {
                if (i == 1) s.start = juce::jmin (v, s.end - 0.01f);
                if (i == 2) s.end = juce::jmax (v, s.start + 0.01f);
                if (i == 3) s.level = v;
            }
            else
            {
                if (i == 1) s.speed = std::pow (2.f, v * 2.f - 1.f);
                if (i == 2) s.bpm = v < 0.02f ? 0.0 : 40.0 + (double) v * 200.0;
            }
        });
    }
    flash (juce::String ((int) std::round (v * 100.f)), 700);
}

void PanelContent::syncKnobs()
{
    const char* ids[4] = { "volume", "c1", "c2", "c3" };
    const int em = proc.editMode.load();
    const Slot& s = proc.slots[proc.curSlot()];
    for (int i = 0; i < 4; ++i)
    {
        if (knobs[i].isMouseButtonDown()) continue;
        float v = *proc.apvts.getRawParameterValue (ids[i]);
        if (i > 0 && em == 1) v = i == 1 ? s.start : (i == 2 ? s.end : s.level);
        if (i > 0 && em == 2) v = i == 1 ? (std::log2 (s.speed) + 1.f) * 0.5f : (s.bpm > 1.0 ? (float) ((s.bpm - 40.0) / 200.0) : 0.f);
        knobs[i].setValue (juce::jlimit (0.f, 1.f, v), juce::dontSendNotification);
    }
}

void PanelContent::timerCallback()
{
    if (proc.recState.load() == 2) { proc.finishRecording(); flash ("REC OK"); }
    syncKnobs();
    ++tickCount;
    display.reelAngle += 0.18f;
    repaint();
    display.repaint();
    fxList.repaint();
}

//==============================================================================
DX404Editor::DX404Editor (DX404Processor& p) : AudioProcessorEditor (p), content (p)
{
    addAndMakeVisible (content);
    setResizable (true, true);
    setResizeLimits (280, 470, 1120, 1880);
    getConstrainer()->setFixedAspectRatio ((double) PanelContent::W / (double) PanelContent::H);
    setSize (PanelContent::W, PanelContent::H);
}

void DX404Editor::resized()
{
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) PanelContent::W));
    content.setBounds (0, 0, PanelContent::W, PanelContent::H);
}

void DX404Editor::filesDropped (const juce::StringArray& names, int x, int y)
{
    juce::Array<juce::File> files;
    for (auto& n : names) files.add (juce::File (n));
    const auto pt = content.getLocalPoint (this, juce::Point<int> (x, y));
    content.loadDropped (files, content.padAtPoint (pt));
}

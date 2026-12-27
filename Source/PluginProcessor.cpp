#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout DX404Processor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const char* id, const char* name, float def)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                                                            juce::NormalisableRange<float> (0.f, 1.f), def));
    };
    add ("volume", "Volume", 0.8f);
    add ("c1", "Ctrl 1", 0.5f);
    add ("c2", "Ctrl 2", 0.5f);
    add ("c3", "Ctrl 3", 0.5f);
    return l;
}

DX404Processor::DX404Processor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    formats.registerBasicFormats();
}

bool DX404Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    const auto in = l.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo();
}

void DX404Processor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    uiMidi.reset (sr);
    fx.prepare ((float) sr);
    {
        juce::SpinLock::ScopedLockType sl (lock);
        recL.clear(); recR.clear();
        recL.reserve ((size_t) (sr * 60.0)); recR.reserve ((size_t) (sr * 60.0));
    }
    for (auto& v : voices) v = Voice();
}

juce::AudioProcessorEditor* DX404Processor::createEditor() { return new DX404Editor (*this); }

//==============================================================================
// UI -> audio thread MIDI bridge
void DX404Processor::padEvent (int pad, bool down, float vel)
{
    const int note = chromatic.load() ? 60 + pad : baseNote.load() + pad;
    auto m = down ? juce::MidiMessage::noteOn (1, note, vel) : juce::MidiMessage::noteOff (1, note);
    m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
    uiMidi.addMessageToQueue (m);
}

void DX404Processor::stopAll (bool keepCurrent) { stopRequest = keepCurrent ? 1 : 0; }

//==============================================================================
void DX404Processor::startVoice (int slotIdx, int pad, int key, double ratio, float gain)
{
    Slot& s = slots[slotIdx];
    if (! s.loaded()) return;

    if (s.choke > 0)
        for (auto& o : voices)
            if (o.active && slots[o.slot].choke == s.choke && o.key != key) o.releasing = true;

    Voice* v = nullptr;
    for (auto& o : voices) if (o.active && o.key == key) { v = &o; break; }
    if (v == nullptr) for (auto& o : voices) if (! o.active) { v = &o; break; }
    if (v == nullptr)
    {
        v = &voices[0];
        for (auto& o : voices) if (o.age < v->age) v = &o;
    }
    v->active = true; v->releasing = false; v->slot = slotIdx; v->pad = pad; v->key = key;
    v->pos = 0.0; v->rate = ratio; v->gain = gain; v->rel = 1.f; v->holdCnt = 0; v->age = ++voiceAge; v->gInit = false;
}

void DX404Processor::noteOn (int note, float vel)
{
    if (midiLearn.load()) { baseNote = juce::jlimit (0, 115, note); midiLearn = false; return; }

    if (chromatic.load())
    {
        const bool full = fullRange.load();
        if (note < (full ? 0 : 48) || note > (full ? 127 : 72)) return;
        startVoice (curSlot(), curPad.load(), note, std::pow (2.0, (note - 60) / 12.0), vel);
        return;
    }
    const int rel = note - baseNote.load();
    if (rel < 0 || rel >= kPads) return;
    if (vel12.load())
        startVoice (curSlot(), curPad.load(), note, 1.0, (float) (rel + 1) / 12.f);
    else
    {
        curPad = rel;
        startVoice (curBank.load() * kPads + rel, rel, note, 1.0, vel);
    }
}

void DX404Processor::noteOff (int note)
{
    if (hold.load()) return;
    for (auto& v : voices)
        if (v.active && v.key == note && slots[v.slot].gate) v.releasing = true;
}

//==============================================================================
void DX404Processor::renderVoices (float* L, float* R, int n)
{
    const float relStep = 1.f / (0.005f * (float) sr);
    const int cur = curSlot();
    const int grain = juce::jmax (256, (int) (0.07 * sr));
    for (auto& v : voices)
    {
        if (! v.active) continue;
        Slot& s = slots[v.slot];
        const int N = s.buf.getNumSamples();
        if (N < 2) { v.active = false; continue; }
        const float* d0 = s.buf.getReadPointer (0);
        const float* d1 = s.buf.getNumChannels() > 1 ? s.buf.getReadPointer (1) : d0;
        const int s0 = juce::jlimit (0, N - 2, (int) (s.start * (float) N));
        const int s1 = juce::jlimit (s0 + 2, N, (int) (s.end * (float) N));
        const double len = (double) (s1 - s0);

        // readStep = pitch, timeStep = how fast we travel through the sample.
        // With PITCH/TIME + HOST BPM the two differ (granular time-stretch); otherwise they are equal.
        double readStep = (s.sr / sr) * v.rate * (double) s.speed;
        double timeStep = readStep;
        bool stretch = false;
        if (hostSync.load() && s.bpm > 1.0)
        {
            const double tr = hostBpm / s.bpm;
            if (pitchTime.load()) { timeStep = readStep * tr; stretch = true; }
            else { readStep *= tr; timeStep = readStep; }
        }

        auto fetch = [&] (double p, float& fl, float& fr2)
        {
            p = juce::jlimit (0.0, len - 1.0, p);
            const double idx = s.reverse ? (double) (s1 - 1) - p : (double) s0 + p;
            const int i0 = juce::jlimit (0, N - 1, (int) idx);
            const int i1 = juce::jmin (N - 1, i0 + 1);
            const float fr = (float) (idx - (double) i0);
            fl = d0[i0] + (d0[i1] - d0[i0]) * fr;
            fr2 = d1[i0] + (d1[i1] - d1[i0]) * fr;
            if (! s.stereo) fl = fr2 = 0.5f * (fl + fr2);
        };

        const float g = v.gain * s.level;
        const int lofiN = juce::jmax (1, (int) (sr / 12000.0));

        for (int i = 0; i < n; ++i)
        {
            float l = 0.f, r = 0.f;
            if (! stretch) fetch (v.pos, l, r);
            else
            {
                if (! v.gInit)
                {
                    v.gInit = true; v.gPh[0] = 0.f; v.gPh[1] = 0.5f;
                    v.gStart[0] = v.gStart[1] = v.pos;
                }
                for (int k = 0; k < 2; ++k)
                {
                    float gl = 0.f, gr = 0.f;
                    fetch (v.gStart[k] + (double) v.gPh[k] * (double) grain * readStep, gl, gr);
                    float w = std::sin (dx::kPi * v.gPh[k]); w *= w;       // Hann: two grains sum to 1
                    l += gl * w; r += gr * w;
                    v.gPh[k] += 1.f / (float) grain;
                    if (v.gPh[k] >= 1.f) { v.gPh[k] -= 1.f; v.gStart[k] = v.pos; }
                }
            }
            if (s.lofi)
            {
                if (v.holdCnt <= 0)
                {
                    v.holdL = std::round (l * 127.f) / 127.f;
                    v.holdR = std::round (r * 127.f) / 127.f;
                    v.holdCnt = lofiN;
                }
                --v.holdCnt; l = v.holdL; r = v.holdR;
            }
            float e = 1.f;
            if (v.releasing) { v.rel -= relStep; if (v.rel <= 0.f) { v.active = false; break; } e = v.rel; }
            L[i] += l * g * e; R[i] += r * g * e;

            v.pos += timeStep;
            if (v.pos >= len)
            {
                if (s.loop) v.pos = std::fmod (v.pos, len);
                else { v.active = false; break; }
            }
        }
        if (v.active && v.slot == cur)
        {
            const double abs = s.reverse ? (double) (s1 - 1) - v.pos : (double) s0 + v.pos;
            playhead = (float) (abs / (double) N);
        }
    }
}

//==============================================================================
void DX404Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int inCh = getTotalNumInputChannels();
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, n);
    if (buffer.getNumChannels() < 2) return;

    // transport
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm()) { hostBpm = juce::jmax (20.0, *b); hostBpmShown = hostBpm; }

    juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked()) { buffer.clear(); return; }

    const bool haveIn = inCh > 0;
    const bool recOn = recState.load() == 1;
    if (recOn && recSource.load() == 0 && haveIn)
    {
        if (recL.size() + (size_t) n <= recL.capacity())
            for (int i = 0; i < n; ++i)
            {
                recL.push_back (buffer.getSample (0, i));
                recR.push_back (buffer.getSample (juce::jmin (1, inCh - 1), i));
            }
        else recState = 2;
    }
    if (! (extSource.load() && haveIn)) buffer.clear();
    else if (inCh == 1) buffer.copyFrom (1, 0, buffer, 0, 0, n);

    // stop requests from UI
    const int sr_req = stopRequest.exchange (-1);
    if (sr_req >= 0)
        for (auto& v : voices)
            if (v.active && ! (sr_req == 1 && v.slot == curSlot())) v.releasing = true;

    uiMidi.removeNextBlockOfMessages (midi, n);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);

    // sub pad: rapid-repeat of the current pad on 1/16 notes
    if (subPad.load())
    {
        const double period = sr * 60.0 / hostBpm / 4.0;
        subCounter += n;
        if (subCounter >= period)
        {
            subCounter = std::fmod (subCounter, period);
            startVoice (curSlot(), curPad.load(), 1000, 1.0, 1.f);
        }
    }
    else subCounter = 1.0e9;

    // sample-accurate MIDI
    int pos = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, n, meta.samplePosition);
        if (at > pos) { renderVoices (L + pos, R + pos, at - pos); pos = at; }
        if (m.isNoteOn()) noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff()) noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& v : voices) v.releasing = true;
    }
    if (pos < n) renderVoices (L + pos, R + pos, n - pos);
    midi.clear();

    // master effects
    dx::Params p;
    p.mode = fxMode.load(); p.mfx = mfxIndex.load();
    p.c1 = *apvts.getRawParameterValue ("c1");
    p.c2 = *apvts.getRawParameterValue ("c2");
    p.c3 = *apvts.getRawParameterValue ("c3");
    p.bpm = hostBpm;
    fx.process (L, R, n, p);
    looperActive = fx.isLooping();

    // volume (ramped) + optional soft limiter
    const float vol = *apvts.getRawParameterValue ("volume");
    buffer.applyGainRamp (0, n, lastVol, vol);   // applies to every channel
    lastVol = vol;
    if (fxLimit.load())
        for (int c = 0; c < 2; ++c)
        {
            float* d = buffer.getWritePointer (c);
            for (int i = 0; i < n; ++i)
            {
                const float a = std::fabs (d[i]);
                if (a > 0.8f) d[i] = (d[i] < 0 ? -1.f : 1.f) * (0.8f + 0.2f * std::tanh ((a - 0.8f) / 0.2f));
            }
        }

    // resample recording (own output)
    if (recState.load() == 1 && recSource.load() == 1)
    {
        if (recL.size() + (size_t) n <= recL.capacity())
            for (int i = 0; i < n; ++i) { recL.push_back (L[i]); recR.push_back (R[i]); }
        else recState = 2;
    }

    uint32_t mask = 0;
    bool curPlaying = false;
    for (auto& v : voices)
        if (v.active && v.slot / kPads == curBank.load())
        {
            mask |= 1u << v.pad;
            if (v.slot == curSlot()) curPlaying = true;
        }
    litPads = mask;
    if (! curPlaying) playhead = -1.f;
}

//==============================================================================
bool DX404Processor::loadFile (int idx, const juce::File& f)
{
    if (idx < 0 || idx >= kSlots) return false;
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples <= 0 || r->lengthInSamples > (juce::int64) (r->sampleRate * 600.0)) return false;
    const int ch = r->numChannels >= 2 ? 2 : 1;
    juce::AudioBuffer<float> b (ch, (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, ch > 1);

    juce::SpinLock::ScopedLockType sl (lock);
    for (auto& v : voices) if (v.active && v.slot == idx) v.active = false;
    Slot& s = slots[idx];
    s.buf = std::move (b);
    s.sr = r->sampleRate;
    s.name = f.getFileNameWithoutExtension();
    s.path = f.getFullPathName();
    s.start = 0.f; s.end = 1.f;
    // sample packs often carry the tempo in the file name: "loop_120bpm.wav", "bpm 90 - drums.wav"
    static const std::regex bpmRe (R"((\d{2,3})\s*[_-]?\s*bpm|bpm\s*[_-]?\s*(\d{2,3}))", std::regex::icase);
    std::smatch m;
    const std::string nm = s.name.toStdString();
    s.bpm = 0.0;
    if (std::regex_search (nm, m, bpmRe))
    {
        const int b = std::stoi (m[1].matched ? m[1].str() : m[2].str());
        if (b >= 40 && b <= 240) s.bpm = (double) b;
    }
    return true;
}

void DX404Processor::clearSlot (int idx)
{
    juce::SpinLock::ScopedLockType sl (lock);
    for (auto& v : voices) if (v.active && v.slot == idx) v.active = false;
    slots[idx] = Slot();
}

void DX404Processor::copySlot (int from, int to)
{
    if (from == to) return;
    juce::SpinLock::ScopedLockType sl (lock);
    for (auto& v : voices) if (v.active && v.slot == to) v.active = false;
    slots[to].buf.makeCopyOf (slots[from].buf);
    slots[to].sr = slots[from].sr; slots[to].name = slots[from].name; slots[to].path = slots[from].path;
    slots[to].start = slots[from].start; slots[to].end = slots[from].end; slots[to].level = slots[from].level;
    slots[to].speed = slots[from].speed; slots[to].loop = slots[from].loop; slots[to].gate = slots[from].gate;
    slots[to].reverse = slots[from].reverse; slots[to].lofi = slots[from].lofi; slots[to].stereo = slots[from].stereo;
    slots[to].choke = slots[from].choke; slots[to].bpm = slots[from].bpm;
}

void DX404Processor::swapSlots (int a, int b)
{
    if (a == b) return;
    juce::SpinLock::ScopedLockType sl (lock);
    for (auto& v : voices) if (v.active && (v.slot == a || v.slot == b)) v.active = false;
    std::swap (slots[a], slots[b]);
}

void DX404Processor::trimSilence (int idx)
{
    juce::SpinLock::ScopedLockType sl (lock);
    Slot& s = slots[idx];
    const int N = s.buf.getNumSamples();
    if (N < 2) return;
    auto loud = [&] (int i)
    {
        float m = 0.f;
        for (int c = 0; c < s.buf.getNumChannels(); ++c) m = juce::jmax (m, std::fabs (s.buf.getSample (c, i)));
        return m > 0.003f;
    };
    int a = 0, b = N - 1;
    while (a < N - 1 && ! loud (a)) ++a;
    while (b > a && ! loud (b)) --b;
    s.start = (float) a / (float) N;
    s.end = (float) (b + 1) / (float) N;
}

//==============================================================================
void DX404Processor::startRecording (int source)
{
    {
        juce::SpinLock::ScopedLockType sl (lock);
        recL.clear(); recR.clear();
    }
    recSource = source;
    recState = 1;
}

void DX404Processor::stopRecording() { if (recState.load() == 1) recState = 2; }

void DX404Processor::cancelRecording()
{
    recState = 0;
    juce::SpinLock::ScopedLockType sl (lock);
    recL.clear(); recR.clear();
}

void DX404Processor::finishRecording()
{
    if (recState.load() != 2) return;
    juce::AudioBuffer<float> b;
    {
        juce::SpinLock::ScopedLockType sl (lock);
        const int n = (int) recL.size();
        if (n > 64)
        {
            b.setSize (2, n);
            b.copyFrom (0, 0, recL.data(), n);
            b.copyFrom (1, 0, recR.data(), n);
        }
        recL.clear(); recR.clear();
    }
    recState = 0;
    if (b.getNumSamples() == 0) return;

    // keep recordings on disk so that they survive project reload
    juce::String path;
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("DX404Clone");
    if (dir.createDirectory().wasOk())
    {
        auto wav = dir.getNonexistentChildFile ("rec", ".wav");
        if (auto os = wav.createOutputStream())
        {
            juce::WavAudioFormat fmt;
            if (auto w = std::unique_ptr<juce::AudioFormatWriter> (fmt.createWriterFor (os.get(), sr, 2, 24, {}, 0)))
            {
                os.release();
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                path = wav.getFullPathName();
            }
        }
    }
    const int idx = curSlot();
    juce::SpinLock::ScopedLockType sl (lock);
    Slot& s = slots[idx];
    for (auto& v : voices) if (v.active && v.slot == idx) v.active = false;
    s.buf = std::move (b);
    s.sr = sr; s.name = "REC"; s.path = path; s.start = 0.f; s.end = 1.f;
}

//==============================================================================
void DX404Processor::slotToXml (const Slot& s, juce::XmlElement& e)
{
    e.setAttribute ("path", s.path);
    e.setAttribute ("start", (double) s.start); e.setAttribute ("end", (double) s.end);
    e.setAttribute ("level", (double) s.level); e.setAttribute ("speed", (double) s.speed);
    e.setAttribute ("loop", s.loop); e.setAttribute ("gate", s.gate); e.setAttribute ("rev", s.reverse);
    e.setAttribute ("lofi", s.lofi); e.setAttribute ("stereo", s.stereo);
    e.setAttribute ("choke", s.choke); e.setAttribute ("bpm", s.bpm);
}

void DX404Processor::slotFromXml (Slot& s, const juce::XmlElement& e)
{
    s.start = (float) e.getDoubleAttribute ("start", 0.0); s.end = (float) e.getDoubleAttribute ("end", 1.0);
    s.level = (float) e.getDoubleAttribute ("level", 1.0); s.speed = (float) e.getDoubleAttribute ("speed", 1.0);
    s.loop = e.getBoolAttribute ("loop"); s.gate = e.getBoolAttribute ("gate"); s.reverse = e.getBoolAttribute ("rev");
    s.lofi = e.getBoolAttribute ("lofi"); s.stereo = e.getBoolAttribute ("stereo", true);
    s.choke = e.getIntAttribute ("choke"); s.bpm = e.getDoubleAttribute ("bpm");
}

void DX404Processor::saveBank (const juce::File& f)
{
    juce::XmlElement root ("DX404BANK");
    const int b = curBank.load();
    for (int p = 0; p < kPads; ++p)
    {
        const Slot& s = slots[b * kPads + p];
        if (s.path.isEmpty()) continue;
        auto* e = root.createNewChildElement ("PAD");
        e->setAttribute ("index", p);
        slotToXml (s, *e);
    }
    root.writeTo (f);
}

bool DX404Processor::loadBank (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || xml->getTagName() != "DX404BANK") return false;
    const int b = curBank.load();
    for (auto* e : xml->getChildIterator())
    {
        const int p = e->getIntAttribute ("index", -1);
        if (p < 0 || p >= kPads) continue;
        const int idx = b * kPads + p;
        if (loadFile (idx, juce::File (e->getStringAttribute ("path"))))
        {
            juce::SpinLock::ScopedLockType sl (lock);
            slotFromXml (slots[idx], *e);
        }
    }
    return true;
}

void DX404Processor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("DX404");
    if (auto x = apvts.copyState().createXml()) root.addChildElement (x.release());
    root.setAttribute ("bank", curBank.load()); root.setAttribute ("pad", curPad.load());
    root.setAttribute ("fx", fxMode.load()); root.setAttribute ("mfx", mfxIndex.load());
    root.setAttribute ("base", baseNote.load());
    root.setAttribute ("chrom", chromatic.load()); root.setAttribute ("v12", vel12.load());
    root.setAttribute ("lim", fxLimit.load()); root.setAttribute ("sync", hostSync.load());
    root.setAttribute ("full", fullRange.load()); root.setAttribute ("pt", pitchTime.load()); root.setAttribute ("hold", hold.load());
    root.setAttribute ("ext", extSource.load());
    auto* sl = root.createNewChildElement ("SLOTS");
    for (int i = 0; i < kSlots; ++i)
        if (slots[i].path.isNotEmpty())
        {
            auto* e = sl->createNewChildElement ("S");
            e->setAttribute ("i", i);
            slotToXml (slots[i], *e);
        }
    copyXmlToBinary (root, dest);
}

void DX404Processor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || xml->getTagName() != "DX404") return;
    if (auto* st = xml->getChildByName (apvts.state.getType().toString()))
        apvts.replaceState (juce::ValueTree::fromXml (*st));
    curBank = xml->getIntAttribute ("bank"); curPad = xml->getIntAttribute ("pad");
    fxMode = xml->getIntAttribute ("fx"); mfxIndex = xml->getIntAttribute ("mfx");
    baseNote = xml->getIntAttribute ("base", 36);
    chromatic = xml->getBoolAttribute ("chrom"); vel12 = xml->getBoolAttribute ("v12");
    fxLimit = xml->getBoolAttribute ("lim"); hostSync = xml->getBoolAttribute ("sync");
    fullRange = xml->getBoolAttribute ("full"); pitchTime = xml->getBoolAttribute ("pt"); hold = xml->getBoolAttribute ("hold");
    extSource = xml->getBoolAttribute ("ext");
    if (auto* sl = xml->getChildByName ("SLOTS"))
        for (auto* e : sl->getChildIterator())
        {
            const int i = e->getIntAttribute ("i", -1);
            if (i < 0 || i >= kSlots) continue;
            if (loadFile (i, juce::File (e->getStringAttribute ("path"))))
            {
                juce::SpinLock::ScopedLockType lk (lock);
                slotFromXml (slots[i], *e);
            }
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DX404Processor(); }

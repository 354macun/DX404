// Dsp.h - effects engine for the DX404 clone. Pure C++17, no JUCE dependency,
// so it can be unit-tested on its own.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dx
{
constexpr float kPi = 3.14159265358979f;
inline float clampf (float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

static const char* const kMfxNames[24] = {
    "REVERB", "TAPE ECHO", "CHORUS", "FLANGER", "PHASER", "TREMOLO/PAN", "DISTORTION", "OVERDRIVE",
    "FUZZ", "WAH", "OCTAVE", "COMP", "EQUALIZER", "BIT CRASH", "NOISE GEN", "VINYL SIM",
    "RADIO TUNING", "SLICER+FLG", "RING MOD", "CHROMATIC PS", "PITCH", "C. CANCELER", "SUBSONIC", "BPM LOOPER" };

// fx modes: 0 off, 1 filter+drive, 2 voice trans, 3 delay, 4 isolator, 5 djfx looper, 6 mfx
inline const char* modeName (int mode, int mfx)
{
    static const char* n[] = { "FX OFF", "FILTER+DRIVE", "VOICE TRANS", "DELAY", "ISOLATOR", "DJFX LOOPER" };
    if (mode >= 0 && mode <= 5) return n[mode];
    return kMfxNames[std::max (0, std::min (23, mfx))];
}

struct Biquad
{
    enum { LP, HP, BP, PEAK, LSHELF, HSHELF };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float process (float x)
    {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void set (int type, float sr, float f, float q, float gainDb = 0.f)
    {
        f = clampf (f, 10.f, sr * 0.45f);
        q = std::max (q, 0.1f);
        const float w = 2.f * kPi * f / sr, c = std::cos (w), s = std::sin (w), al = s / (2.f * q);
        const float A = std::pow (10.f, gainDb / 40.f);
        float B0 = 1, B1 = 0, B2 = 0, A0 = 1, A1 = 0, A2 = 0;
        switch (type)
        {
            case LP:   B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case HP:   B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case BP:   B0 = al; B1 = 0; B2 = -al; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case PEAK: B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; break;
            case LSHELF:
            {
                const float sa = 2 * std::sqrt (A) * al;
                B0 = A * ((A + 1) - (A - 1) * c + sa); B1 = 2 * A * ((A - 1) - (A + 1) * c);
                B2 = A * ((A + 1) - (A - 1) * c - sa); A0 = (A + 1) + (A - 1) * c + sa;
                A1 = -2 * ((A - 1) + (A + 1) * c);     A2 = (A + 1) + (A - 1) * c - sa;
                break;
            }
            case HSHELF:
            {
                const float sa = 2 * std::sqrt (A) * al;
                B0 = A * ((A + 1) + (A - 1) * c + sa); B1 = -2 * A * ((A - 1) + (A + 1) * c);
                B2 = A * ((A + 1) + (A - 1) * c - sa); A0 = (A + 1) - (A - 1) * c + sa;
                A1 = 2 * ((A - 1) - (A + 1) * c);      A2 = (A + 1) - (A - 1) * c - sa;
                break;
            }
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
};

struct DelayLine
{
    std::vector<float> buf;
    int w = 0;
    void init (int n) { buf.assign ((size_t) std::max (n, 8), 0.f); w = 0; }
    void push (float x) { buf[(size_t) w] = x; if (++w >= (int) buf.size()) w = 0; }
    float read (float d) const
    {
        const int n = (int) buf.size();
        d = clampf (d, 1.f, (float) (n - 2));
        float rp = (float) w - d;
        while (rp < 0.f) rp += (float) n;
        int i0 = (int) rp; if (i0 >= n) i0 -= n;
        const float fr = rp - (float) i0;
        const int i1 = (i0 + 1) % n;
        return buf[(size_t) i0] * (1.f - fr) + buf[(size_t) i1] * fr;
    }
};

// two-tap crossfading pitch shifter
struct Shifter
{
    DelayLine dl; float ph = 0.f; int win = 2048;
    void init (float sr) { win = std::max (256, (int) (0.05f * sr)); dl.init (win * 2 + 16); ph = 0.f; }
    float process (float x, float ratio)
    {
        dl.push (x);
        ph += (1.f - ratio) / (float) win;
        ph -= std::floor (ph);
        float p2 = ph + 0.5f; p2 -= std::floor (p2);
        return std::sin (kPi * ph) * dl.read (ph * (float) win + 1.f)
             + std::sin (kPi * p2) * dl.read (p2 * (float) win + 1.f);
    }
};

struct Reverb
{
    struct Comb
    {
        std::vector<float> b; int i = 0; float s = 0.f;
        void init (int n) { b.assign ((size_t) n, 0.f); i = 0; s = 0.f; }
        float process (float x, float fb, float damp)
        {
            const float o = b[(size_t) i];
            s = o * (1.f - damp) + s * damp;
            b[(size_t) i] = x + s * fb;
            if (++i >= (int) b.size()) i = 0;
            return o;
        }
    };
    struct AP
    {
        std::vector<float> b; int i = 0;
        void init (int n) { b.assign ((size_t) n, 0.f); i = 0; }
        float process (float x)
        {
            const float bo = b[(size_t) i];
            const float o = -x + bo;
            b[(size_t) i] = x + bo * 0.5f;
            if (++i >= (int) b.size()) i = 0;
            return o;
        }
    };
    Comb c[2][6]; AP a[2][2];
    void init (float sr)
    {
        static const int ct[6] = { 1116, 1188, 1277, 1356, 1422, 1491 };
        static const int at[2] = { 556, 441 };
        const float k = sr / 44100.f;
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 6; ++i) c[ch][i].init ((int) ((float) (ct[i] + ch * 23) * k));
            for (int i = 0; i < 2; ++i) a[ch][i].init ((int) ((float) (at[i] + ch * 11) * k));
        }
    }
    void process (float l, float r, float room, float damp, float& ol, float& orr)
    {
        const float fb = 0.7f + 0.28f * room, in = (l + r) * 0.5f * 0.15f;
        float o[2] = { 0.f, 0.f };
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 6; ++i) o[ch] += c[ch][i].process (in, fb, damp * 0.6f);
            for (int i = 0; i < 2; ++i) o[ch] = a[ch][i].process (o[ch]);
        }
        ol = o[0]; orr = o[1];
    }
};

struct Params
{
    int mode = 0, mfx = 0;
    float c1 = 0.5f, c2 = 0.5f, c3 = 0.5f;
    double bpm = 120.0;
};

class FxEngine
{
public:
    void prepare (float sampleRate)
    {
        sr = sampleRate;
        for (int c = 0; c < 2; ++c)
        {
            del[c].init ((int) (sr * 2.5f));
            sh[c].init (sr);
            loopBuf[c].assign ((size_t) (sr * 4.f), 0.f);
            for (auto& b : bq[c]) b.reset();
            for (auto& z : apZ[c]) z = 0.f;
        }
        rv.init (sr);
        looping = false; wr = 0;
    }

    void process (float* L, float* R, int n, const Params& p)
    {
        const bool want = (p.mode == 5) || (p.mode == 6 && p.mfx == 23);
        if (want && ! looping) freezeLoop (p);
        if (! want) looping = false;

        int pos = 0;
        while (pos < n)
        {
            const int m = std::min (32, n - pos);
            updateCoefs (p);
            for (int i = 0; i < m; ++i)
            {
                float l = L[pos + i], r = R[pos + i];
                tick (p, l, r);
                L[pos + i] = l; R[pos + i] = r;
            }
            pos += m;
        }
    }

    // for the UI (tape reel animation etc.)
    bool isLooping() const { return looping; }

private:
    float sr = 44100.f;
    Biquad bq[2][4];
    DelayLine del[2];
    Shifter sh[2];
    Reverb rv;
    std::vector<float> loopBuf[2];
    int wr = 0, loopStart = 0, loopLen = 1; float playPos = 0.f; bool looping = false;
    float apZ[2][4] = {}, fbState[2] = {}, lpState[2] = {}, holdV[2] = {}, noiseLp[2] = {};
    int holdCnt[2] = {};
    float lfo = 0.f, carrier = 0.f, env = 0.f, gateEnv = 0.f, sliceCount = 0.f, hiss = 0.f;
    uint32_t rng = 22222u;

    float rnd() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 8388608.f - 1.f; }

    void freezeLoop (const Params& p)
    {
        const int N = (int) loopBuf[0].size();
        float sec;
        if (p.mode == 5) sec = 0.05f + p.c1 * p.c1 * 1.95f;
        else
        {
            static const float beats[4] = { 1.f, 0.5f, 0.25f, 2.f };
            sec = beats[std::min (3, (int) (p.c1 * 4.f))] * 60.f / (float) std::max (30.0, p.bpm);
        }
        loopLen = std::max (64, std::min (N - 1, (int) (sec * sr)));
        loopStart = ((wr - loopLen) % N + N) % N;
        playPos = 0.f; looping = true;
    }

    void updateCoefs (const Params& p)
    {
        for (int c = 0; c < 2; ++c)
        {
            switch (p.mode)
            {
                case 1:
                    bq[c][0].set (Biquad::LP, sr, 20.f * std::pow (1000.f, p.c1), 0.6f + p.c2 * p.c2 * 12.f);
                    break;
                case 2:
                    bq[c][0].set (Biquad::LP, sr, 500.f * std::pow (32.f, p.c3), 0.707f);
                    break;
                case 4:
                    bq[c][0].set (Biquad::LP, sr, 300.f, 0.707f);
                    bq[c][1].set (Biquad::LP, sr, 3000.f, 0.707f);
                    break;
                case 6:
                    switch (p.mfx)
                    {
                        case 6: case 7: case 8:  bq[c][0].set (Biquad::LP, sr, 800.f + p.c2 * 9000.f, 0.707f); break;
                        case 9:   bq[c][0].set (Biquad::BP, sr, p.c3 > 0.5f ? 300.f + 2700.f * (0.5f + 0.5f * std::sin (lfo)) : 300.f * std::pow (10.f, p.c1), 2.f + p.c2 * 8.f); break;
                        case 10:  bq[c][0].set (Biquad::LP, sr, 300.f + p.c2 * 6000.f, 0.707f); break;
                        case 12:
                            bq[c][0].set (Biquad::LSHELF, sr, 200.f, 0.707f, (p.c1 - 0.5f) * 24.f);
                            bq[c][1].set (Biquad::PEAK, sr, 1000.f, 0.7f, (p.c2 - 0.5f) * 24.f);
                            bq[c][2].set (Biquad::HSHELF, sr, 4000.f, 0.707f, (p.c3 - 0.5f) * 24.f);
                            break;
                        case 15:  bq[c][0].set (Biquad::LP, sr, 1500.f + p.c2 * 10000.f, 0.707f); break;
                        case 16:
                            bq[c][0].set (Biquad::HP, sr, 300.f + 600.f * p.c1, 0.707f);
                            bq[c][1].set (Biquad::LP, sr, 2500.f + 2500.f * p.c1, 0.707f);
                            break;
                        case 22:
                            bq[c][0].set (Biquad::HP, sr, 20.f + p.c1 * p.c1 * 250.f, 0.707f);
                            bq[c][1].set (Biquad::HP, sr, 20.f + p.c1 * p.c1 * 250.f, 0.707f);
                            break;
                    }
                    break;
            }
        }
    }

    static float softClip (float x) { return std::tanh (x); }

    void tick (const Params& p, float& l, float& r)
    {
        // advance shared LFO (rate chosen per effect)
        float lfoRate = 1.f;
        if (p.mode == 6)
            switch (p.mfx)
            {
                case 2: case 3: case 4: lfoRate = 0.1f + p.c1 * p.c1 * 8.f; break;
                case 5: lfoRate = 0.5f + p.c1 * 11.f; break;
                case 9: lfoRate = 0.3f + p.c1 * 6.f; break;
                case 1: case 15: lfoRate = 0.8f; break;
                default: break;
            }
        lfo += 2.f * kPi * lfoRate / sr;
        if (lfo > 2.f * kPi) lfo -= 2.f * kPi;

        float in[2] = { l, r };

        // ----- looper engine (DJFX looper / BPM looper) -----
        const int N = (int) loopBuf[0].size();
        if (! looping)
        {
            loopBuf[0][(size_t) wr] = l; loopBuf[1][(size_t) wr] = r;
            if (++wr >= N) wr = 0;
        }
        else
        {
            const float speed = (p.mode == 5) ? std::pow (2.f, (p.c2 - 0.5f) * 2.f) : 1.f;
            const float lvl = (p.mode == 5) ? 0.3f + 0.7f * p.c3 : 1.f;
            const int ip = (int) playPos;
            const int idx = (loopStart + ip) % N;
            l = loopBuf[0][(size_t) idx] * lvl; r = loopBuf[1][(size_t) idx] * lvl;
            playPos += speed;
            while (playPos >= (float) loopLen) playPos -= (float) loopLen;
            return;
        }

        float out[2] = { l, r };

        if (p.mode == 6 && (p.mfx == 0 || p.mfx == 11 || p.mfx == 21))
        {
            if (p.mfx == 0) // reverb
            {
                float wl, wr2;
                rv.process (in[0], in[1], p.c1, p.c2, wl, wr2);
                out[0] = in[0] * (1.f - p.c3 * 0.5f) + wl * p.c3 * 2.5f;
                out[1] = in[1] * (1.f - p.c3 * 0.5f) + wr2 * p.c3 * 2.5f;
            }
            else if (p.mfx == 11) // compressor (linked)
            {
                const float lvl = std::max (std::fabs (in[0]), std::fabs (in[1]));
                const float coef = lvl > env ? 0.01f : 0.0005f;
                env += (lvl - env) * coef;
                const float thDb = -6.f - p.c1 * 30.f, ratio = 2.f + p.c2 * 10.f;
                const float envDb = 20.f * std::log10 (env + 1e-6f);
                float grDb = envDb > thDb ? (envDb - thDb) * (1.f - 1.f / ratio) : 0.f;
                const float g = std::pow (10.f, (p.c3 * 12.f - grDb) / 20.f);
                out[0] = in[0] * g; out[1] = in[1] * g;
            }
            else // center canceler
            {
                const float mid = 0.5f * (in[0] + in[1]);
                out[0] = in[0] - p.c1 * mid; out[1] = in[1] - p.c1 * mid;
            }
            l = out[0]; r = out[1];
            return;
        }

        for (int c = 0; c < 2; ++c)
        {
            const float x = in[c];
            float y = x;
            switch (p.mode)
            {
                case 1: // filter + drive
                {
                    const float g = 1.f + p.c3 * p.c3 * 20.f;
                    y = softClip (x * g) / (1.f + 0.12f * (g - 1.f));
                    y = bq[c][0].process (y);
                    break;
                }
                case 2: // voice trans (pitch shift)
                {
                    const float ratio = std::pow (2.f, ((p.c1 * 2.f - 1.f) * 12.f) / 12.f);
                    const float w = bq[c][0].process (sh[c].process (x, ratio));
                    y = x * (1.f - p.c2) + w * p.c2 * 1.4f;
                    break;
                }
                case 3: // delay
                {
                    const float t = (0.04f + p.c1 * p.c1 * 0.96f) * sr;
                    const float d = del[c].read (t);
                    del[c].push (x + d * p.c2 * 0.92f);
                    y = x + d * p.c3;
                    break;
                }
                case 4: // isolator
                {
                    auto g = [] (float v) { v = v >= 0.75f ? 1.f : v / 0.75f; return v * v; };
                    const float lo = bq[c][0].process (x), lp2 = bq[c][1].process (x);
                    y = lo * g (p.c1) + (lp2 - lo) * g (p.c2) + (x - lp2) * g (p.c3);
                    break;
                }
                case 6:
                    y = mfx (p, c, x);
                    break;
                default: break;
            }
            out[c] = y;
        }

        // two-channel post tweaks for special effects
        l = out[0]; r = out[1];
        if (p.mode == 6 && p.mfx == 5 && p.c3 >= 0.5f) // auto pan
        {
            const float pan = 0.5f + 0.5f * std::sin (lfo);
            l = in[0] * (1.f - p.c2 * pan); r = in[1] * (1.f - p.c2 * (1.f - pan));
        }
    }

    float mfx (const Params& p, int c, float x)
    {
        float y = x;
        switch (p.mfx)
        {
            case 1: // tape echo
            {
                const float t = (0.08f + p.c1 * 0.62f + 0.0015f * std::sin (lfo)) * sr;
                const float d = del[c].read (t);
                lpState[c] += 0.35f * (d - lpState[c]);
                del[c].push (x + lpState[c] * p.c2 * 0.9f);
                y = x + d * p.c3;
                break;
            }
            case 2: // chorus
            {
                const float t = (0.015f + 0.006f * p.c2 * std::sin (lfo + (float) c * 1.6f)) * sr;
                del[c].push (x);
                y = x + del[c].read (t) * p.c3;
                break;
            }
            case 3: // flanger
            {
                const float t = (0.0025f + 0.002f * std::sin (lfo + (float) c)) * sr;
                const float d = del[c].read (t);
                del[c].push (x + d * (p.c2 * 0.85f));
                y = x + d * p.c3;
                break;
            }
            case 4: // phaser
            {
                const float f = 300.f * std::pow (10.f, 0.5f + 0.5f * std::sin (lfo));
                const float tn = std::tan (kPi * clampf (f, 20.f, sr * 0.45f) / sr);
                const float a = (tn - 1.f) / (tn + 1.f);
                float v = x + fbState[c] * p.c2 * 0.85f;
                for (int s = 0; s < 4; ++s)
                {
                    const float o = a * v + apZ[c][s];
                    apZ[c][s] = v - a * o;
                    v = o;
                }
                fbState[c] = v;
                y = x + v * p.c3;
                break;
            }
            case 5: // tremolo (c3 < .5) / auto-pan handled after
                if (p.c3 < 0.5f) y = x * (1.f - p.c2 * (0.5f + 0.5f * std::sin (lfo)));
                break;
            case 6: // distortion
                y = bq[c][0].process (clampf (x * (1.f + p.c1 * 40.f), -1.f, 1.f)) * (0.2f + p.c3);
                break;
            case 7: // overdrive
                y = bq[c][0].process (softClip (x * (1.f + p.c1 * 10.f))) * (0.3f + p.c3);
                break;
            case 8: // fuzz
            {
                const float v = x * (1.f + p.c1 * 60.f);
                y = bq[c][0].process (v > 0.f ? 1.f - std::exp (-v) : -0.7f * (1.f - std::exp (v))) * (0.2f + p.c3);
                break;
            }
            case 9: // wah
                y = x * 0.5f + bq[c][0].process (x) * 1.5f;
                break;
            case 10: // octave down
            {
                const float w = bq[c][0].process (sh[c].process (x, 0.5f));
                y = x + w * p.c1 * 1.5f;
                break;
            }
            case 12: // eq
                y = bq[c][2].process (bq[c][1].process (bq[c][0].process (x)));
                break;
            case 13: // bit crash
            {
                const float step = std::pow (2.f, 15.f - p.c1 * 13.f);
                if (holdCnt[c] <= 0)
                {
                    holdV[c] = std::round (x * step) / step;
                    holdCnt[c] = 1 + (int) (p.c2 * p.c2 * 40.f);
                }
                --holdCnt[c];
                y = x * (1.f - p.c3) + holdV[c] * p.c3;
                break;
            }
            case 14: // noise gen
                noiseLp[c] += (0.05f + (1.f - p.c2) * 0.95f) * (rnd() - noiseLp[c]);
                y = x + noiseLp[c] * p.c1 * 0.3f;
                break;
            case 15: // vinyl sim
            {
                del[c].push (x);
                const float t = (0.006f + 0.002f * p.c3 * std::sin (lfo)) * sr;
                float v = bq[c][0].process (del[c].read (t));
                hiss = rnd();
                float crackle = (std::fabs (rnd()) > 1.f - p.c1 * 0.0008f) ? rnd() * 0.8f : 0.f;
                y = v + hiss * 0.01f * p.c1 + crackle;
                break;
            }
            case 16: // radio tuning
            {
                float v = bq[c][1].process (bq[c][0].process (x));
                v = softClip (v * (1.f + p.c3 * 8.f));
                y = v + rnd() * 0.06f * p.c2;
                break;
            }
            case 17: // slicer + flange
            {
                static const uint16_t pats[8] = { 0xAAAA, 0xEEEE, 0xF0F0, 0x8888, 0xB6B6, 0xDDDD, 0xC3C3, 0xA5A5 };
                const float stepLen = sr * 60.f / (float) std::max (30.0, p.bpm) / 4.f;
                if (c == 0) sliceCount += 1.f;
                const int step = ((int) (sliceCount / stepLen)) & 15;
                const float target = ((pats[std::min (7, (int) (p.c1 * 8.f))] >> step) & 1) ? 1.f : 1.f - p.c3;
                if (c == 0) gateEnv += (target - gateEnv) * 0.002f;
                y = x * gateEnv;
                const float d = del[c].read ((0.001f + 0.002f * (0.5f + 0.5f * std::sin (lfo)) ) * sr);
                del[c].push (y + d * 0.5f);
                y = y + d * p.c2;
                break;
            }
            case 18: // ring mod
            {
                if (c == 0) { carrier += 2.f * kPi * 50.f * std::pow (100.f, p.c1) / sr; if (carrier > 2.f * kPi) carrier -= 2.f * kPi; }
                y = x * (1.f - p.c2) + x * std::sin (carrier) * p.c2 * 1.5f;
                break;
            }
            case 19: // chromatic pitch shifter
            {
                const float semis = std::round ((p.c1 * 2.f - 1.f) * 12.f);
                y = x * (1.f - p.c3) + sh[c].process (x, std::pow (2.f, semis / 12.f)) * p.c3;
                break;
            }
            case 20: // pitch (continuous)
            {
                const float ratio = std::pow (2.f, (p.c1 * 2.f - 1.f));
                y = x * (1.f - p.c2) + sh[c].process (x, ratio) * p.c2;
                break;
            }
            case 22: // subsonic filter
                y = bq[c][1].process (bq[c][0].process (x));
                break;
            default: break;
        }
        return y;
    }
};

} // namespace dx

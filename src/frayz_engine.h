// frayz_engine.h - a delay + reverb that decides, once per LFO cycle, what to remember and how fast.
//
// SPDX-License-Identifier: MIT
//
//   in ─┬──────────────────────────────────────────────────────────────── dry ───────────────┐
//       └─ gate(Chance / Hold) ─► CLOCK DELAY (cells, written and read at clock 1/4..4)      │
//                 ▲                   │ forward read        │ reverse heads (Dissolve right)  │
//                 │ unity while       ▼                     ▼                                │
//                 │ repeating       crossfade ─► rate reducer (Dissolve left) ─► filter      │
//                 └── feedback (Smear) ◄── 4 allpasses ◄─────────┘                           │
//                                            └─► Smear tail (4-line FDN) ─► vibrato /        │
//                                                tremolo ─► duck ─────────────────────► Mix ─┴─► Level
//
// Decisions happen once per cycle of the LFO. With Seed > 0 the dice are a hash of (seed, place of the cycle in the
// pattern), so the same glitches come back every Bars, locked to the song position.
// Realtime: fixed buffers allocated once in prepare(); no transcendentals per sample.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace frz {

constexpr int kCells = 1 << 19;               // 2.7 s at 192 kHz of cells, 11 s at 48 kHz
constexpr int kMask = kCells - 1;
constexpr int kSteps = 16;                    // decisions shown on the stitch strip
enum Code { kShut = 0, kIn, kRepeat, kJump, kCursor };

struct Settings
{
    float rateHz = 1.5f;          // free rate
    float rateBeats = 1.0f;       // synced cycle length in quarter notes
    float depth = .2f, chance = .5f, smear = .35f, dissolve = 0.0f, glitch = 0.0f;
    float timeSec = .33f;         // delay time at clock 1
    float filter = 1.0f, mix = .45f, levelGain = 1.0f, spread = .5f, duck = 0.0f;
    int shape = 0, lfoDiv = 0, division = 0, seed = 0, barsIdx = 1, address = 0;
    bool engage = true, hold = false, tremolo = false, highPass = false, sync = false, trails = false, split = false;
    bool bend = false;
    float drops = 0, finger = 0, stuck = 0, cross = 0, holes = 0, hum = 0;
    double bpm = 120.0, ppq = 0.0, barQuarters = 4.0;
    bool playing = false;
};

inline constexpr float kBarsList[5] = { .5f, 1.f, 2.f, 4.f, 8.f };
inline constexpr float kLfoMul[6] = { 1.f, 2.f, 3.f, 4.f, .5f, .25f };
inline constexpr float kDivMul[4] = { 1.f, .75f, .6666667f, .5f };

struct Rng
{
    uint32_t s = 0x9e3779b9u;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) * (1.0f / 16777216.0f); }
};

inline float hash01(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x27d4eb2du ^ (b * 0x165667b1u + 0x61c88647u) ^ (c * 0x85ebca6bu + 0x7f4a7c15u);
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

inline float softClip(float x)           // straight up to 0.8, then bends over towards 1.3
{
    const float a = std::fabs(x);
    if (a <= .8f) return x;
    const float u = (a - .8f) * 2.0f;
    const float y = .8f + .5f * u / (1.0f + u);
    return x < 0 ? -y : y;
}

inline float finite(float x) { return (x > -16.f && x < 16.f) ? x : 0.0f; }   // false for NaN and inf too

struct Allpass
{
    std::vector<float> b; int n = 1, i = 0;
    void size(int len) { n = std::max(1, len); b.assign((size_t)n, 0.0f); i = 0; }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); }
    float run(float x, float g)
    {
        const float d = b[(size_t)i];
        const float v = x + g * d;
        b[(size_t)i] = v;
        if (++i >= n) i = 0;
        return d - g * v;
    }
};

struct Line
{
    std::vector<float> b; int n = 1, i = 0;
    void size(int len) { n = std::max(1, len); b.assign((size_t)n, 0.0f); i = 0; }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); }
    float read() const { return b[(size_t)i]; }
    void write(float x) { b[(size_t)i] = x; if (++i >= n) i = 0; }
};

class Engine
{
public:
    // ---- read-outs for the screen and the tests --------------------------------------------------------------------
    std::atomic<int> steps[kSteps];
    struct Decision { long long index; bool in; bool repeat; float clock; float cyclePhase; };
    Decision last{ 0, true, false, 1.0f, 0 };
    long long decisions = 0, inCount = 0, repeatCount = 0, jumpCount = 0;
    float clockNow() const { return clock_; }

    Engine() { for (auto& s : steps) s.store(kShut); }

    void prepare(double fs)
    {
        fs_ = (fs > 1000.0 && fs < 400000.0) ? fs : 48000.0;
        for (auto& c : ch_) c.cells.assign((size_t)kCells, 0.0f);
        const double k = fs_ / 48000.0;
        static const int ap[2][4] = { { 241, 419, 661, 1069 }, { 269, 449, 701, 1117 } };
        static const int ln[2][4] = { { 1423, 1777, 2069, 2399 }, { 1493, 1861, 2153, 2477 } };
        for (int c = 0; c < 2; ++c)
            for (int j = 0; j < 4; ++j) { ch_[c].ap[j].size((int)(ap[c][j] * k)); ch_[c].line[j].size((int)(ln[c][j] * k)); }
        for (auto& c : ch_) c.vib.assign(2048 * 4, 0.0f);
        slew_ = 1.0f - std::exp(-1.0f / (float)(.02 * fs_));
        slewT_ = 1.0f - std::exp(-1.0f / (float)(.08 * fs_));
        clockSlew_ = 1.0f - std::exp(-1.0f / (float)(.001 * fs_));
        gateStep_ = 1.0f / (float)(.006 * fs_);
        engStep_ = 1.0f / (float)(.012 * fs_);
        duckAtt_ = 1.0f - std::exp(-1.0f / (float)(.004 * fs_));
        duckRel_ = 1.0f - std::exp(-1.0f / (float)(.22 * fs_));
        slowEnv_ = 1.0f - std::exp(-1.0f / (float)(.08 * fs_));
        const double w = 6.283185307179586 * 100.0 / fs_;
        humC_ = std::cos(w); humS_ = std::sin(w);
        reset();
    }

    void reset()
    {
        for (auto& c : ch_)
        {
            std::fill(c.cells.begin(), c.cells.end(), 0.0f);
            std::fill(c.vib.begin(), c.vib.end(), 0.0f);
            for (auto& a : c.ap) a.clear();
            for (auto& l : c.line) l.clear();
            c.damp[0] = c.damp[1] = c.damp[2] = c.damp[3] = 0;
            c.f1 = c.f2 = c.hp1 = c.hp2 = 0; c.prevW = 0; c.hold = 0; c.holdPh = 1.0; c.revPh[0] = 0; c.revPh[1] = .5;
            c.revStart[0] = c.revStart[1] = 0; c.pos = 0.0; c.hole = 0; c.holeT = 0; c.vibW = 0;
        }
        freeBeat_ = 0; freeAcc_ = 0; key_ = -1; counter_ = 0; lfoCycle_ = 0;
        clock_ = clockT_ = 1.0f; gateIn_ = 1.0f; gateInT_ = 1.0f; rep_ = 0; repT_ = 0; envF_ = envS_ = 0;
        gap_ = 0; wetPeak_ = 0; quiet_ = 0; snap_ = true; started_ = false;
        rng_.s = 0x1234abcdu; bendRng_.s = 0x7ead5eedu; humX_ = 1.0; humY_ = 0.0;
        lfoA_ = 0; lfoB_ = 0;
        decisions = inCount = repeatCount = jumpCount = 0;
        head_ = 0;
        for (auto& s : steps) s.store(kShut);
    }

    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        if (ch_[0].cells.empty()) return;
        const double bpm = (s.bpm > 20.0 && s.bpm < 400.0) ? s.bpm : 120.0;
        const double bps = bpm / 60.0 / fs_;                 // beats per sample
        const float rateHz = std::min(40.0f, std::max(.05f, s.rateHz));
        double cycleBeats = s.sync ? (double)std::max(.03125f, s.rateBeats) : (bpm / 60.0) / (double)rateHz;
        const double patBeats = std::max(.5, (double)kBarsList[clampi(s.barsIdx, 0, 4)] * s.barQuarters);
        long long perPat = 1;
        if (s.seed > 0)
        {
            perPat = std::max(1LL, (long long)std::llround(patBeats / cycleBeats));
            cycleBeats = patBeats / (double)perPat;
        }
        const float lfoMul = kLfoMul[clampi(s.lfoDiv, 0, 5)];

        // per-block targets
        float timeS = std::min(1.6f, std::max(.012f, s.timeSec)) * kDivMul[clampi(s.division, 0, 3)];
        const float tDelay = (float)(timeS * fs_);
        const float tDepth = clamp01(s.depth), tSmear = clamp01(s.smear);
        const float mixV = clamp01(s.mix);
        const float tDry = mixV <= 0.0f ? 1.0f : std::cos(mixV * 1.5707963f);
        // the wet side is trimmed as feedback and tail pile up, so turning Mix up never gets louder than what went in
        const float tWet = mixV <= 0.0f ? 0.0f : std::sin(mixV * 1.5707963f) * .86f / (1.0f + .40f * tSmear);
        const float tLevel = s.levelGain;
        const float tSpread = clamp01(s.spread);
        const float f01 = clamp01(s.filter);
        float cut;
        if (s.highPass) cut = 20.0f * std::pow(150.0f, f01);
        else cut = 200.0f * std::pow(100.0f, f01);
        cut = std::min(cut, (float)(.45 * fs_));
        const float tCoef = 1.0f - std::exp(-6.2831853f * cut / (float)fs_);
        const float diss = std::fabs(s.dissolve) < .03f ? 0.0f : std::max(-1.0f, std::min(1.0f, s.dissolve));
        const float revAmt = diss > 0 ? std::min(1.0f, diss * 5.0f) : 0.0f;
        const float tailAmt = smooth01((tSmear - .2f) / .8f);
        const float fbT = tSmear <= 0.0f ? 0.0f : .12f + .80f * std::pow(tSmear, .8f);
        const float diffT = std::min(1.0f, tSmear * 1.6f);
        const bool bend = s.bend;
        const float bDrops = bend ? s.drops : 0, bFinger = bend ? s.finger : 0, bStuck = bend ? s.stuck : 0,
                    bCross = bend ? s.cross : 0, bHoles = bend ? s.holes : 0, bHum = bend ? s.hum : 0;
        const int bAddr = bend ? s.address : 0;

        if (snap_)
        {
            delay_ = tDelay; depth_ = tDepth; smear_ = tSmear; dry_ = tDry; wet_ = tWet; level_ = tLevel;
            spread_ = tSpread; coef_ = tCoef; fb_ = fbT; diff_ = diffT; tail_ = tailAmt; rev_ = revAmt;
            eng_ = s.engage ? 1.0f : 0.0f; snap_ = false;
        }
        const double ppqStart = s.playing ? s.ppq : freeBeat_;
        const float engT = s.engage ? 1.0f : 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float xl = finite(inL[i]), xr = finite(inR[i]);
            const float rawL = inL[i], rawR = inR[i];
            const double beat = ppqStart + (double)i * bps;

            // ---- the decision clock -------------------------------------------------------------------------------
            double cycPh;            // 0..1 through the present cycle
            long long key;
            if (s.seed > 0)
            {
                const double b = beat < 0 ? 0 : beat;
                const double pat = std::floor(b / patBeats);
                double in = b - pat * patBeats;
                long long idx = (long long)(in / cycleBeats);
                if (idx >= perPat) idx = perPat - 1;
                cycPh = in / cycleBeats - (double)idx;
                key = (long long)pat * perPat + idx;
                if (key != key_) { key_ = key; decide(s, idx); }
            }
            else
            {
                freeAcc_ += bps / cycleBeats;
                bool go = !started_;
                if (freeAcc_ >= 1.0) { freeAcc_ -= std::floor(freeAcc_); go = true; }
                cycPh = freeAcc_;
                if (go) { ++counter_; key_ = counter_; decide(s, counter_); }
            }
            started_ = true;

            // ---- envelope: ducking, envelope shape, onsets -----------------------------------------------------------
            const float mono = std::max(std::fabs(xl), std::fabs(xr));
            envF_ += (mono - envF_) * (mono > envF_ ? duckAtt_ : duckRel_);
            envS_ += (mono - envS_) * slowEnv_;
            if (gap_ > 0) --gap_;
            if (s.shape == 6 && s.seed == 0 && gap_ == 0 && envF_ > .03f && envF_ > envS_ * 2.2f)
            {
                freeAcc_ = 1.0;                                    // a hit rolls the dice again
                gap_ = (int)(.09 * fs_);
            }

            // ---- LFO -------------------------------------------------------------------------------------------------
            double lp = cycPh * (double)lfoMul;
            const long long wrap = (long long)std::floor(lp);
            lp -= (double)wrap;
            const long long lc = key_ * 8 + wrap;
            if (lc != lfoCycle_) { lfoCycle_ = lc; lfoA_ = lfoB_; lfoB_ = hash01((uint32_t)(s.seed + 17), (uint32_t)lc, 91u) * 2.0f - 1.0f; }
            const float ph = (float)lp;
            const float spr = .5f * spread_;
            const float modL = lfoValue(s.shape, ph);
            float phR = ph + spr; if (phR >= 1.0f) phR -= 1.0f;
            const float modR = lfoValue(s.shape, phR);
            const float mod[2] = { modL, modR };

            // ---- smoothing -------------------------------------------------------------------------------------------
            delay_ += (tDelay - delay_) * slewT_;
            depth_ += (tDepth - depth_) * slew_;
            smear_ += (tSmear - smear_) * slew_;
            dry_ += (tDry - dry_) * slew_;
            wet_ += (tWet - wet_) * slew_;
            level_ += (tLevel - level_) * slew_;
            spread_ += (tSpread - spread_) * slew_;
            coef_ += (tCoef - coef_) * slew_;
            fb_ += (fbT - fb_) * slew_;
            diff_ += (diffT - diff_) * slew_;
            tail_ += (tailAmt - tail_) * slew_;
            rev_ += (revAmt - rev_) * slew_;
            if (std::fabs(dry_ - tDry) < 1e-6f) dry_ = tDry;
            if (std::fabs(wet_ - tWet) < 1e-6f) wet_ = tWet;
            if (eng_ < engT) eng_ = std::min(engT, eng_ + engStep_);
            else if (eng_ > engT) eng_ = std::max(engT, eng_ - engStep_);
            if (gateIn_ < gateInT_) gateIn_ = std::min(gateInT_, gateIn_ + gateStep_);
            else if (gateIn_ > gateInT_) gateIn_ = std::max(gateInT_, gateIn_ - gateStep_);
            const float repWant = !s.engage ? 0.0f : s.hold ? 1.0f : repT_;      // Off: nothing loops for ever
            if (rep_ < repWant) rep_ = std::min(repWant, rep_ + gateStep_);
            else if (rep_ > repWant) rep_ = std::max(repWant, rep_ - gateStep_);

            clock_ += (clockT_ - clock_) * clockSlew_;
            if (std::fabs(clock_ - clockT_) < 1e-4f * clockT_) clock_ = clockT_;
            float c = clock_;
            if (bHum > 0)
            {
                const double nx = humX_ * humC_ - humY_ * humS_, ny = humX_ * humS_ + humY_ * humC_;
                const double g = 1.5 - .5 * (nx * nx + ny * ny);
                humX_ = nx * g; humY_ = ny * g;
                c *= 1.0f + bHum * .035f * (float)humY_;
            }
            if (bFinger > 0) c *= 1.0f + bFinger * (.20f * std::min(1.0f, envF_ * 3.0f) - .06f + .02f * (lfoA_ + (lfoB_ - lfoA_) * ph));
            c = std::min(4.4f, std::max(.2f, c));

            float wet[2], feed[2];
            for (int k = 0; k < 2; ++k)
            {
                Channel& h = ch_[k];
                const double np = h.pos + (double)c;
                float D = delay_ * (k ? 1.0f + .013f * spread_ : 1.0f);
                if (bAddr == 2) D *= .11f;
                if (bHoles > 0)
                {
                    if (--h.holeT <= 0)
                    {
                        h.holeT = (int)((.03f + .25f * bendRng_.next()) * (float)fs_);
                        h.holeTo = bendRng_.next() < bHoles * .8f ? bendRng_.next() * .6f * D : 0.0f;
                    }
                    h.hole += (h.holeTo - h.hole) * clockSlew_;
                    D += h.hole;
                }
                else h.hole = 0;
                const float dev = s.tremolo ? 0.0f : depth_ * (float)(.0045 * fs_) * (1.0f + mod[k]);
                D = std::min((float)(kCells - 4096), std::max(8.0f, D + dev));
                double rp = np - (double)D;
                if (bAddr == 1) rp = (double)(((long long)rp) ^ 0x300) + (rp - std::floor(rp));
                const float fwd = readCell(h, rp);

                // reverse heads: play what was just written, backwards, one delay long
                float out = fwd;
                const float len = std::max(64.0f, D);
                float rsum = 0;
                for (int q = 0; q < 2; ++q)
                {
                    h.revPh[q] += (double)c / (double)len;
                    if (h.revPh[q] >= 1.0) { h.revPh[q] -= std::floor(h.revPh[q]); h.revStart[q] = h.pos; }
                    const float p = (float)h.revPh[q];
                    const float win = p < .5f ? 2.0f * p : 2.0f - 2.0f * p;
                    if (rev_ > 0.0f) rsum += win * readCell(h, h.revStart[q] - 4.0 - (double)(p * len * revSpeed_));
                }
                if (rev_ > 0.0f) out = fwd + (rsum * 1.15f - fwd) * rev_;

                // Dissolve left (and the reversed side of right): fewer samples per second
                float ratio = 1.0f;
                if (diss < 0) ratio = dissRatio_ * std::min(2.0f, std::max(.25f, clock_));
                else if (diss > .5f) ratio = dissRatio_;
                if (ratio < 1.0f)
                {
                    h.holdPh += (double)ratio;
                    if (h.holdPh >= 1.0) { h.holdPh -= std::floor(h.holdPh); h.hold = out; }
                    out = h.hold;
                }
                if (bStuck > 0)
                {
                    const float steps_ = 6.0f + (1.0f - bStuck) * 90.0f;
                    float q = std::floor(out * steps_ + .5f);
                    if (bStuck > .5f && q > 0) q = std::floor(q * .5f) * 2.0f + 1.0f;
                    out = out + (q / steps_ - out) * std::min(1.0f, bStuck * 1.6f);
                }
                // filter (two one-poles)
                h.f1 += coef_ * (out - h.f1);
                h.f2 += coef_ * (h.f1 - h.f2);
                const float filt = s.highPass ? (out - h.f1) - h.hp(coef_, out - h.f1) : h.f2;

                // diffusion round the loop
                float dif = filt;
                for (int j = 0; j < 4; ++j) dif = h.ap[j].run(dif, .62f);
                const float loop = filt + (dif - filt) * diff_;

                wet[k] = filt;
                feed[k] = loop;
                raw_[k] = fwd;
            }
            for (int k = 0; k < 2; ++k)
            {
                Channel& h = ch_[k];
                const float x = (k ? xr : xl) * eng_;            // Engage off: nothing new goes in
                float fbs = feed[k];
                if (bCross > 0) fbs += (feed[1 - k] - fbs) * std::min(1.0f, bCross * 1.4f);
                const float fbg = std::min(.93f, fb_) + bCross * .14f;
                float g = gateIn_;
                if (bDrops > 0)
                {
                    if (--h.dropT <= 0) { h.dropT = (int)((.012f + .1f * bendRng_.next()) * (float)fs_); h.dropTo = bendRng_.next() < bDrops * .7f ? 0.0f : 1.0f; }
                    h.drop += (h.dropTo - h.drop) * clockSlew_;
                    g *= h.drop;
                }
                const float normal = x * g + fbs * fbg;
                float w = normal + (raw_[k] - normal) * rep_;
                w = finite(softClip(w));
                if (std::fabs(w) < 1e-18f) w = 0.0f;
                // write the cells the clock passed over in this sample
                const double np = h.pos + (double)c;
                const long long a = (long long)h.pos + 1, b = (long long)np;
                const float inv = 1.0f / c;
                for (long long j = a; j <= b; ++j)
                {
                    const float t = std::min(1.0f, (float)((double)j - h.pos) * inv);
                    h.cells[(size_t)(j & kMask)] = h.prevW + (w - h.prevW) * t;
                }
                h.prevW = w;
                h.pos = np;
                if (h.pos > 1.0e12) { h.pos -= std::floor(h.pos / kCells) * kCells; h.revStart[0] = h.revStart[1] = h.pos - 4.0; }
            }

            // ---- the tail: a small feedback delay network -------------------------------------------------------
            float tl[2] = { 0, 0 };
            if (tail_ > 0.0005f || wetPeak_ > 1e-4f)
            {
                const float g = .72f + .22f * smear_;
                for (int k = 0; k < 2; ++k)
                {
                    Channel& h = ch_[k];
                    float y[4];
                    for (int j = 0; j < 4; ++j)
                    {
                        const float v = h.line[j].read();
                        h.damp[j] += .55f * (v - h.damp[j]);
                        y[j] = h.damp[j];
                    }
                    const float a = y[0] + y[1], b = y[0] - y[1], cc = y[2] + y[3], d = y[2] - y[3];
                    const float m[4] = { .5f * (a + cc), .5f * (b + d), .5f * (a - cc), .5f * (b - d) };
                    const float in = wet[k] * .34f;
                    for (int j = 0; j < 4; ++j)
                    {
                        float v = in + g * m[j];
                        if (std::fabs(v) < 1e-18f) v = 0.0f;
                        h.line[j].write(finite(v));
                    }
                    tl[k] = (y[0] + y[2] + y[1] * .7f - y[3] * .7f) * .55f;
                }
            }

            // ---- out ---------------------------------------------------------------------------------------------------
            const float duckG = s.duck > 0 ? 1.0f / (1.0f + s.duck * envF_ * 14.0f) : 1.0f;
            float o[2];
            for (int k = 0; k < 2; ++k)
            {
                Channel& h = ch_[k];
                float w = wet[k] * (1.0f - .35f * tail_) + tl[k] * tail_;
                if (s.tremolo && !s.split) w *= 1.0f - depth_ * (.5f + .5f * mod[k]);
                w = softClip(w) * duckG;
                const float x = k ? xr : xl;
                float dryS = x;
                // Split: the dry side goes through the modulation
                h.vib[(size_t)h.vibW] = x;
                if (s.split)
                {
                    if (s.tremolo) dryS = x * (1.0f - depth_ * (.5f + .5f * mod[k]));
                    else if (depth_ > 0.0f)
                    {
                        const float d = depth_ * (float)(.0035 * fs_) * (1.0f + mod[k]);
                        const int di = (int)d; const float f = d - (float)di;
                        const int i0 = (h.vibW - di) & 8191, i1 = (h.vibW - di - 1) & 8191;
                        dryS = h.vib[(size_t)i0] + (h.vib[(size_t)i1] - h.vib[(size_t)i0]) * f;
                    }
                }
                h.vibW = (h.vibW + 1) & 8191;
                o[k] = dryS * dry_ + w * wet_;
                wetPeak_ = std::max(wetPeak_ * .9999f, std::fabs(w));
            }
            const float dl = rawL, dr = rawR;
            if (eng_ >= 1.0f) { outL[i] = o[0] * level_; outR[i] = o[1] * level_; quiet_ = 0; }
            else if (s.trails)
            {
                // dry comes back to unity, the tail rings on; once silent the path is bit exact again
                const float wl = (o[0] - dl * dry_) * level_, wr = (o[1] - dr * dry_) * level_;
                if (eng_ <= 0.0f && wetPeak_ < 2e-4f) ++quiet_; else quiet_ = 0;
                if (quiet_ > (int)(.3 * fs_)) { outL[i] = dl; outR[i] = dr; }
                else
                {
                    const float l1 = dl * (dry_ * level_ * eng_ + 1.0f - eng_), r1 = dr * (dry_ * level_ * eng_ + 1.0f - eng_);
                    outL[i] = l1 + wl; outR[i] = r1 + wr;
                }
            }
            else if (eng_ <= 0.0f) { outL[i] = dl; outR[i] = dr; }
            else { outL[i] = dl + eng_ * (o[0] * level_ - dl); outR[i] = dr + eng_ * (o[1] * level_ - dr); }
        }
        freeBeat_ = ppqStart + (double)n * bps;
        if (freeBeat_ > 1.0e9) freeBeat_ = 0;
    }

private:
    struct Channel
    {
        std::vector<float> cells, vib;
        Allpass ap[4];
        Line line[4];
        float damp[4] = {};
        float f1 = 0, f2 = 0, hp1 = 0, hp2 = 0, prevW = 0, hold = 0, hole = 0, holeTo = 0, drop = 1, dropTo = 1;
        double pos = 0, holdPh = 1.0, revStart[2] = {}, revPh[2] = { 0, .5 };
        int vibW = 0, holeT = 0, dropT = 0;
        float hp(float k, float x) { hp1 += k * (x - hp1); return hp1; }   // second high-pass pole
    };

    static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
    static float clamp01(float v) { return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f; }
    static float smooth01(float v) { v = clamp01(v); return v * v * (3.0f - 2.0f * v); }

    static float readCell(const Channel& h, double p)
    {
        const double fl = std::floor(p);
        const long long i = (long long)fl;
        const float f = (float)(p - fl);
        const float a = h.cells[(size_t)((i - 1) & kMask)], b = h.cells[(size_t)(i & kMask)],
                    c = h.cells[(size_t)((i + 1) & kMask)], d = h.cells[(size_t)((i + 2) & kMask)];
        const float c1 = .5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - .5f * d, c3 = .5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    static float sine01(float p)                 // sin(2 pi p), p in 0..1, parabolic with correction
    {
        const float x = p < .5f ? p : p - 1.0f;
        const float y = 8.0f * x - 16.0f * x * std::fabs(x);
        return .225f * (y * std::fabs(y) - y) + y;
    }

    float lfoValue(int shape, float p) const
    {
        switch (shape)
        {
            case 1: return p < .5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
            case 2: return p < .96f ? 2.0f * p / .96f - 1.0f : 1.0f - 2.0f * (p - .96f) / .04f;
            case 3: { const float s = sine01(p) * 6.0f; return s > 1.0f ? 1.0f : (s < -1.0f ? -1.0f : s); }
            case 4: { const float t = p * p * (3.0f - 2.0f * p); return lfoA_ + (lfoB_ - lfoA_) * t; }
            case 5: return p < .03f ? lfoA_ + (lfoB_ - lfoA_) * (p / .03f) : lfoB_;
            case 6: return std::min(1.0f, envF_ * 3.0f) * 2.0f - 1.0f;
            default: return sine01(p);
        }
    }

    void decide(const Settings& s, long long idx)
    {
        auto die = [&](int which) {
            return s.seed > 0 ? hash01((uint32_t)s.seed, (uint32_t)idx, (uint32_t)which) : rng_.next();
        };
        const float c = clamp01(s.chance);
        const float rIn = die(1), rRep = die(2), rGl = die(3), rStep = die(4), rRev = die(5);
        bool in = true, repeat = false;
        if (c < .495f) in = rIn < .06f + .94f * 2.0f * c;
        else if (c > .505f) repeat = rRep < (c - .5f) * 2.0f * .92f;
        float clk = 1.0f;
        const float g = s.glitch;
        if (g < -.03f) { if (rGl < -g) clk = (idx & 1) ? 2.0f : .5f; }
        else if (g > .03f)
        {
            if (rGl < g) clk = rStep < .16f ? .25f : rStep < .50f ? .5f : rStep < .84f ? 2.0f : 4.0f;
        }
        const float diss = std::fabs(s.dissolve) < .03f ? 0.0f : s.dissolve;
        revSpeed_ = 1.0f;
        if (diss > .4f)
        {
            const float p = (diss - .4f) / .6f;
            if (rRev < p) revSpeed_ = rRev < p * p * .5f ? .25f : .5f;
        }
        dissRatio_ = 1.0f;
        if (diss < 0) dissRatio_ = std::pow(2.0f, 5.2f * diss);             // once per decision: cheap
        else if (diss > .5f) dissRatio_ = std::pow(2.0f, -4.0f * (diss - .5f));
        gateInT_ = in ? 1.0f : 0.0f;
        repT_ = repeat ? 1.0f : 0.0f;
        clockT_ = clk;

        ++decisions;
        if (in && !repeat) ++inCount;
        if (repeat) ++repeatCount;
        if (clk != 1.0f) ++jumpCount;
        last = { idx, in, repeat, clk, 0 };

        const int code = clk != 1.0f ? kJump : repeat ? kRepeat : in ? kIn : kShut;
        head_ = (s.seed > 0) ? (int)(((idx % kSteps) + kSteps) % kSteps) : (head_ + 1) % kSteps;
        steps[head_].store(code, std::memory_order_relaxed);
        steps[(head_ + 1) % kSteps].store(kCursor, std::memory_order_relaxed);
    }

    double fs_ = 48000.0;
    Channel ch_[2];
    Rng rng_, bendRng_;
    float raw_[2] = {};
    float slew_ = .001f, slewT_ = .0003f, clockSlew_ = .02f, gateStep_ = .003f, engStep_ = .002f, duckAtt_ = .005f, duckRel_ = .0001f,
          slowEnv_ = .0003f;
    float delay_ = 12000, depth_ = 0, smear_ = 0, dry_ = 1, wet_ = 0, level_ = 1, spread_ = 0, coef_ = 1, fb_ = 0, diff_ = 0, tail_ = 0, rev_ = 0;
    float clock_ = 1, clockT_ = 1, gateIn_ = 1, gateInT_ = 1, rep_ = 0, repT_ = 0, eng_ = 1, envF_ = 0, envS_ = 0;
    float lfoA_ = 0, lfoB_ = 0, revSpeed_ = 1, dissRatio_ = 1, wetPeak_ = 0;
    double freeBeat_ = 0, freeAcc_ = 0, humX_ = 1, humY_ = 0, humC_ = 1, humS_ = 0;
    long long key_ = -1, counter_ = 0, lfoCycle_ = 0;
    int gap_ = 0, quiet_ = 0, head_ = 0;
    bool snap_ = true, started_ = false;
};

}  // namespace frz

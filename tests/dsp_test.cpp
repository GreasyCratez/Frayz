// Frayz engine tests: measured, with limits. The numbers go into docs/DESIGN.md. Also writes four demo WAVs.
// SPDX-License-Identifier: MIT
#include "frayz_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

using frz::Engine;
using frz::Settings;
constexpr double FS = 44100.0, PI2 = 6.283185307179586;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static double db(double a) { return 20.0 * std::log10(std::max(a, 1e-12)); }

struct Out { std::vector<float> L, R; std::vector<int> codes; std::vector<float> clocks; };

static Out render(const Settings& s, double sec, const std::function<float(int)>& src, int block = 64, double fs = FS,
                  const std::function<void(Settings&, int)>& each = nullptr)
{
    Engine e; e.prepare(fs);
    Settings st = s;
    const int total = (int)(sec * fs);
    Out o; o.L.resize((size_t)total); o.R.resize((size_t)total);
    long long seen = 0;
    for (int p = 0; p < total; p += block)
    {
        const int n = std::min(block, total - p);
        std::vector<float> l((size_t)n), r((size_t)n);
        for (int i = 0; i < n; ++i) l[(size_t)i] = r[(size_t)i] = src(p + i);
        if (each) each(st, p);
        st.ppq = s.ppq + p * st.bpm / (60.0 * fs);
        e.process(st, l.data(), r.data(), o.L.data() + p, o.R.data() + p, n);
        if (e.decisions != seen) { seen = e.decisions; o.codes.push_back((e.last.in ? 1 : 0) + (e.last.repeat ? 2 : 0)); o.clocks.push_back(e.last.clock); }
    }
    return o;
}

static std::function<float(int)> sine(double hz, double amp) { return [=](int i) { return (float)(amp * std::sin(PI2 * hz * i / FS)); }; }
static float noiseAt(int i) { uint32_t h = (uint32_t)i * 2654435761u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (float)(h >> 8) / 8388608.0f - 1.0f; }

static double rms(const std::vector<float>& v, size_t a, size_t b)
{
    double s = 0; for (size_t i = a; i < b; ++i) s += (double)v[i] * v[i];
    return std::sqrt(s / (double)std::max<size_t>(1, b - a));
}
static double peak(const std::vector<float>& v, size_t a = 0)
{
    double p = 0; for (size_t i = a; i < v.size(); ++i) p = std::max(p, (double)std::fabs(v[i])); return p;
}
static double tone(const std::vector<float>& v, size_t a, size_t n, double hz)
{
    double re = 0, im = 0, w = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double h = 0.5 - 0.5 * std::cos(PI2 * i / n);
        re += h * v[a + i] * std::cos(PI2 * hz * i / FS); im += h * v[a + i] * std::sin(PI2 * hz * i / FS); w += h;
    }
    return 2.0 * std::sqrt(re * re + im * im) / w;
}

// a wet-only, plain setting: no modulation, no glitch, no dissolve
static Settings dryless()
{
    Settings s; s.depth = 0; s.chance = .5f; s.glitch = 0; s.dissolve = 0; s.smear = 0; s.mix = 1.0f; s.spread = 0; s.filter = 1.0f;
    s.timeSec = .25f; s.seed = 0;
    return s;
}

// ------------------------------------------------------------------ Chance against its law over 1000 cycles
static void chanceLaw()
{
    std::printf("\n== Chance: 1000 cycles\n");
    for (float c : { 0.0f, .25f, .5f, .75f, 1.0f })
        for (int seed : { 0, 5 })
        {
            Engine e; e.prepare(FS);
            Settings s; s.chance = c; s.seed = seed; s.sync = true; s.rateBeats = .0625f; s.barsIdx = 4; s.playing = false;
            std::vector<float> z(64, 0.0f), l(64), r(64);
            while (e.decisions < 1000) e.process(s, z.data(), z.data(), l.data(), r.data(), 64);
            const double pin = (double)(e.inCount + 0) / (double)e.decisions, prep = (double)e.repeatCount / (double)e.decisions;
            const double wantIn = c < .5f ? .06 + .94 * 2.0 * c : 1.0 - (c - .5f) * 2.0 * .92;
            const double wantRep = c > .5f ? (c - .5) * 2.0 * .92 : 0.0;
            std::printf("Chance %3.0f seed %d: new sound let in %.3f (law %.3f), repeats %.3f (law %.3f)\n", c * 100, seed, pin, wantIn, prep, wantRep);
            CHECK(std::fabs(pin - wantIn) < .05, "in %.3f want %.3f", pin, wantIn);
            CHECK(std::fabs(prep - wantRep) < .05, "repeat %.3f want %.3f", prep, wantRep);
        }
}

// ------------------------------------------------------------------ clock jumps are exact octaves and do not click
static void clocks()
{
    std::printf("\n== Glitch: clock jumps\n");
    // measured pitch: a Glitch that stays put. Left Glitch alternates per cycle, so use long cycles
    for (float want : { 2.0f, .5f })
    {
        Engine e; e.prepare(FS);
        Settings s = dryless(); s.timeSec = .5f; s.sync = true; s.rateBeats = 4.0f;
        std::vector<float> in(64), l(64), r(64), out;
        for (int p = 0; p < (int)(2.0 * FS); p += 64)
        {
            for (int i = 0; i < 64; ++i) in[(size_t)i] = (float)(.3 * std::sin(PI2 * 441.0 * (p + i) / FS));
            e.process(s, in.data(), in.data(), l.data(), r.data(), 64);
        }
        s.hold = true; s.glitch = -1.0f; s.seed = 1; s.barsIdx = 4; s.rateBeats = 1.0f;
        for (int k = 0; k < 3000 && out.size() < 4096; ++k)
        {
            std::fill(in.begin(), in.end(), 0.0f);
            s.ppq = k * 64 * 120.0 / (60.0 * FS); s.playing = true;
            e.process(s, in.data(), in.data(), l.data(), r.data(), 64);
            if (std::fabs(e.clockNow() - want) < 1e-6f) out.insert(out.end(), l.begin(), l.end());
        }
        if (out.size() < 4096) { CHECK(false, "no %.1f window", want); continue; }
        const double a = tone(out, 0, 4096, 441.0 * want), b = tone(out, 0, 4096, 441.0);
        std::printf("clock x%.1f: a held 441 Hz plays at %.0f Hz (level %.3f; at 441 Hz %.4f)\n", want, 441.0 * want, a, b);
        CHECK(a > .1 && b < a * .1, "pitch %.3f %.3f", a, b);
    }
    // clicks: a held 110 Hz sine with random Glitch every cycle
    {
        Settings s = dryless(); s.glitch = 1.0f; s.sync = true; s.rateBeats = .25f; s.seed = 4; s.barsIdx = 2; s.playing = true; s.timeSec = .1f;
        const Out o = render(s, 8.0, sine(110, .3), 64);
        double m = 0; for (size_t i = (size_t)FS; i + 2 < o.L.size(); ++i) m = std::max(m, std::fabs((double)o.L[i + 2] - 2.0 * o.L[i + 1] + o.L[i]));
        // a 110 Hz sine at x4 (440 Hz), 0.3 peak: second difference 0.0012
        std::printf("Glitch 100: largest second difference %.4f (a clean 440 Hz sine of the same level: 0.0012); peak %.2f\n", m, peak(o.L));
        CHECK(m < .02, "click %.4f", m);
    }
}

// ------------------------------------------------------------------ Smear: from single echoes to a dense tail
static void density()
{
    std::printf("\n== Smear: impulse response\n");
    for (float sm : { 0.0f, .3f, .6f, 1.0f })
    {
        Settings s = dryless(); s.smear = sm;
        const Out o = render(s, 6.0, [](int i) { return i == 1000 ? .9f : 0.0f; });
        const double top = peak(o.L, 1100);
        int cnt = 0; for (size_t i = (size_t)(1.0 * FS); i < (size_t)(1.5 * FS); ++i) if (std::fabs(o.L[i]) > top * .002) ++cnt;
        int echoes = 0; double lastEnd = 0;
        for (size_t i = 1100; i < o.L.size(); ++i)
            if (std::fabs(o.L[i]) > top * .1 && (double)i > lastEnd) { ++echoes; lastEnd = (double)i + .02 * FS; }
        const double tail = db(rms(o.L, (size_t)(3 * FS), (size_t)(3.5 * FS)) / std::max(1e-9, rms(o.L, (size_t)(.2 * FS), (size_t)(.7 * FS))));
        std::printf("Smear %3.0f: samples above -54 dB in 1.0..1.5 s: %6d (%4.1f %%), loud events %d, 3 s tail %.1f dB\n",
                    sm * 100, cnt, 100.0 * cnt / (.5 * FS), echoes, tail);
        if (sm == 0.0f) CHECK(cnt < 100 && echoes <= 1, "smear 0 not a single echo");
        if (sm == 1.0f) CHECK(cnt > .25 * FS * .5, "smear 100 not dense");
    }
}

// ------------------------------------------------------------------ Reverse
static void reverse()
{
    std::printf("\n== Dissolve right: reverse\n");
    // two heads play the last delay-length backwards: at time i, head q reads the input 2 * phase * L ago
    Settings s = dryless(); s.dissolve = .3f; s.timeSec = .3f;
    const int L = 13230;
    const Out o = render(s, 4.0, [](int i) { return noiseAt(i / 8) * .3f; });
    auto predict = [&](int i, bool reversed) {
        double v = 0;
        for (int q = 0; q < 2; ++q)
        {
            double p = (double)(i + 1) / L + .5 * q; p -= std::floor(p);
            const double win = p < .5 ? 2 * p : 2 - 2 * p;
            const int at = i - (int)(reversed ? 2.0 * p * L : (double)L) - 5;
            if (at >= 0) v += win * noiseAt(at / 8) * .3;
        }
        return v;
    };
    double best = 0, fwd = 0;
    for (int lag = -60; lag <= 60; ++lag)
    {
        double xy = 0, xx = 0, yy = 0, fy = 0, ff = 0;
        for (int i = 2 * L; i < (int)o.L.size() - 64; ++i)
        {
            const double a = o.L[(size_t)(i + lag)], b = predict(i, true), c = predict(i, false);
            xy += a * b; xx += a * a; yy += b * b; fy += a * c; ff += c * c;
        }
        best = std::max(best, xy / std::sqrt(xx * yy)); fwd = std::max(fwd, std::fabs(fy) / std::sqrt(xx * ff));
    }
    std::printf("output against the input read backwards: correlation %.3f (against a plain echo %.3f)\n", best, fwd);
    CHECK(best > .85 && fwd < .3, "not reversed %.3f %.3f", best, fwd);
}

// ------------------------------------------------------------------ feedback bounded, Seed repeats, filter, mono
static void safety()
{
    std::printf("\n== bounds, seed, filter, mono\n");
    {
        Settings s = dryless(); s.smear = 1.0f; s.chance = 1.0f; s.glitch = 1.0f; s.dissolve = .9f; s.mix = 1.0f; s.depth = 1; s.spread = 1;
        const Out o = render(s, 60.0, [](int i) { return noiseAt(i) * .9f; }, 128);
        std::printf("60 s of loud noise, everything up: peak %.2f\n", peak(o.L));
        CHECK(peak(o.L) < 2.5 && peak(o.R) < 2.5, "unbounded");
        Settings b = s; b.bend = true; b.cross = 1; b.holes = 1; b.drops = 1; b.stuck = 1; b.finger = 1; b.hum = 1; b.address = 1; b.hold = true;
        const Out o2 = render(b, 60.0, [](int i) { return noiseAt(i) * .9f; }, 128);
        std::printf("60 s bent, held, everything up: peak %.2f\n", peak(o2.L));
        bool ok = true; for (float x : o2.L) ok = ok && std::isfinite(x);
        CHECK(ok && peak(o2.L) < 2.5, "bent unbounded");
    }
    {   // Seed: the same glitches every pattern, bit for bit from the same place
        Settings s; s.seed = 7; s.barsIdx = 1; s.sync = true; s.rateBeats = .25f; s.chance = .75f; s.glitch = .6f; s.playing = true; s.bpm = 120;
        const Out a = render(s, 8.0, sine(330, .3)), b = render(s, 8.0, sine(330, .3));
        bool same = a.L == b.L && a.R == b.R;
        CHECK(same, "not bit exact");
        // 4 decisions a beat, one bar = 16 decisions: pattern repeats
        int diff = 0; for (size_t i = 16; i < a.codes.size(); ++i) if (a.codes[i] != a.codes[i - 16] || a.clocks[i] != a.clocks[i - 16]) ++diff;
        std::printf("Seed 7, 1 bar: two renders bit exact %s; %zu decisions, %d differ from the one a bar earlier\n", same ? "yes" : "NO", a.codes.size(), diff);
        CHECK(diff == 0 && a.codes.size() > 40, "pattern does not repeat");
        const Out c = render(s, 8.0, sine(330, .3), 511);
        double err = 0; for (size_t i = 0; i < a.L.size(); ++i) err = std::max(err, (double)std::fabs(a.L[i] - c.L[i]));
        std::printf("Seed 7: block 64 against block 511, largest difference %.6f\n", err);
        CHECK(err < 1e-3, "block size changes the glitches %.4f", err);
    }
    {   // filter corners: level of a wet-only sine relative to 1 kHz
        for (int hp : { 0, 1 })
        {
            Settings s = dryless(); s.filter = .5f; s.highPass = hp == 1; s.chance = .5f;
            const double cut = hp ? 20.0 * std::pow(150.0, .5) : 200.0 * std::pow(100.0, .5);
            auto lv = [&](double f) { const Out o = render(s, 2.0, sine(f, .2)); return tone(o.L, (size_t)FS, 16384, f); };
            const double pass = lv(hp ? cut * 8 : cut / 8), corner = lv(cut), stop = lv(hp ? cut / 4 : cut * 4);
            std::printf("%s at 50 %% (%.0f Hz): corner %.1f dB, two octaves past %.1f dB\n", hp ? "High pass" : "Low pass", cut, db(corner / pass), db(stop / pass));
            CHECK(db(corner / pass) < -4 && db(corner / pass) > -9, "corner");
            CHECK(db(stop / pass) < -15, "slope");
        }
    }
    {   // mono loss at Spread 100
        Settings s = dryless(); s.spread = 1; s.mix = .5f; s.depth = .6f; s.smear = .5f;
        const Out o = render(s, 6.0, [](int i) { return noiseAt(i) * .3f; });
        std::vector<float> m(o.L.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = .5f * (o.L[i] + o.R[i]);
        const double loss = db(rms(m, (size_t)FS, m.size()) / std::sqrt(.5 * (std::pow(rms(o.L, (size_t)FS, o.L.size()), 2) + std::pow(rms(o.R, (size_t)FS, o.R.size()), 2))));
        std::printf("mono sum against the sides, Spread 100: %.1f dB\n", loss);
        CHECK(loss > -3.5, "mono %.1f", loss);
    }
}

// ------------------------------------------------------------------ bypass, Mix 0, Bend off, rates and blocks
static void contract()
{
    std::printf("\n== bypass, mix, bend, rates\n");
    {
        Settings s; s.engage = false;
        const Out o = render(s, 2.0, sine(220, .5), 96);
        bool exact = true; for (size_t i = 0; i < o.L.size(); ++i) exact = exact && o.L[i] == sine(220, .5)((int)i);
        std::printf("Engage off from the start: %s\n", exact ? "bit exact" : "NOT exact"); CHECK(exact, "bypass");
        Settings t = s; t.trails = true;
        const Out o2 = render(t, 12.0, [](int i) { return i < 20000 ? (float)(.4 * std::sin(i * .05)) : 0.0f; }, 96, FS,
                              [](Settings& st, int p) { st.engage = p < 20000; });
        std::printf("Trails: tail after switching off, rms 0.2..0.7 s %.4f, last second %.6f\n", rms(o2.L, 29000, 51000), rms(o2.L, o2.L.size() - 44100, o2.L.size()));
        CHECK(rms(o2.L, 29000, 51000) > .005, "no trail");
        CHECK(peak(o2.L, o2.L.size() - 44100) == 0.0, "trail never ends");
    }
    {
        Settings s; s.mix = 0.0f;
        const Out o = render(s, 3.0, sine(220, .5), 37);
        bool exact = true; for (size_t i = 0; i < o.L.size(); ++i) exact = exact && o.L[i] == sine(220, .5)((int)i);
        std::printf("Mix 0: %s\n", exact ? "dry, bit exact" : "NOT exact"); CHECK(exact, "mix 0");
    }
    {
        // click measure: Engage and Hold switching on a 110 Hz sine
        Settings s = dryless(); s.mix = .5f;
        const Out o = render(s, 6.0, sine(110, .3), 64, FS, [](Settings& st, int p) { st.engage = (p / 30000) % 2 == 0; st.hold = (p / 50000) % 2 == 1; });
        double m = 0; for (size_t i = 0; i + 2 < o.L.size(); ++i) m = std::max(m, std::fabs((double)o.L[i + 2] - 2.0 * o.L[i + 1] + o.L[i]));
        std::printf("Engage / Hold switching: largest second difference %.4f\n", m); CHECK(m < .01, "click %.4f", m);
    }
    {
        Settings a; a.bend = false; Settings b = a; b.drops = b.finger = b.stuck = b.cross = b.holes = b.hum = 1; b.address = 2;
        const Out x = render(a, 3.0, sine(220, .4)), y = render(b, 3.0, sine(220, .4));
        std::printf("Bend down, every bend up: %s\n", x.L == y.L && x.R == y.R ? "identical" : "DIFFERENT"); CHECK(x.L == y.L && x.R == y.R, "bend leak");
    }
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int block : { 1, 32, 511, 512 })
        {
            Settings s; s.smear = .8f; s.glitch = .8f; s.dissolve = .6f; s.chance = .9f;
            const Out o = render(s, 1.5, [&](int i) { return (float)(.4 * std::sin(PI2 * 300.0 * i / fs)); }, block, fs);
            bool ok = true; for (float v : o.L) ok = ok && std::isfinite(v) && std::fabs(v) < 3;
            CHECK(ok, "%g / %d", fs, block);
        }
    {   // time: the echo lands where the Time says
        Settings s = dryless(); s.timeSec = .3f;
        const Out o = render(s, 1.0, [](int i) { return i == 100 ? .8f : 0.0f; });
        size_t at = 0; for (size_t i = 200; i < o.L.size(); ++i) if (std::fabs(o.L[i]) > std::fabs(o.L[at])) at = i;
        std::printf("Time 300 ms: echo after %.1f ms\n", (at - 100) * 1000.0 / FS);
        CHECK(std::fabs((at - 100) / FS - .3) < .003, "time");
    }
}

static void cpu()
{
    std::printf("\n== CPU\n");
    Settings s; s.smear = 1; s.glitch = 1; s.dissolve = .9f; s.chance = .9f; s.depth = 1; s.mix = .6f;
    double best = 1e9;
    for (int k = 0; k < 6; ++k)
    {
        Engine e; e.prepare(FS);
        std::vector<float> in(128), l(128), r(128); for (int i = 0; i < 128; ++i) in[(size_t)i] = noiseAt(i) * .4f;
        const auto t0 = std::chrono::steady_clock::now();
        for (int p = 0; p < 10 * 44100 / 128; ++p) e.process(s, in.data(), in.data(), l.data(), r.data(), 128);
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
    std::printf("everything up: %.2f %% of one core (10 s of audio in %.3f s)\n", best * 10.0, best);
    CHECK(best * 10.0 < 3.0, "cpu");
}

// ------------------------------------------------------------------ demo WAVs
static void wav(const char* path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = std::fopen(path, "wb"); if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = (uint32_t)L.size() * 4;
    std::fwrite("RIFF", 1, 4, f); u32(36 + n); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(44100); u32(44100 * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(n);
    for (size_t i = 0; i < L.size(); ++i)
        for (float v : { L[i], R[i] }) u16((uint16_t)(int16_t)std::lround(std::max(-1.0f, std::min(1.0f, v)) * 32000.0f));
    std::fclose(f);
}
// our own little harp: decaying partials, a pentatonic figure
static float harp(int i)
{
    static const double notes[8] = { 392.0, 440.0, 523.25, 587.33, 659.25, 587.33, 523.25, 440.0 };
    const int step = (int)(.375 * 44100);
    double v = 0;
    for (int back = 0; back < 3; ++back)
    {
        const int k = i / step - back; if (k < 0 || k % 16 >= 10) continue;
        const double t = (i - k * step) / 44100.0, f = notes[k % 8];
        v += std::exp(-t * 4.0) * (std::sin(PI2 * f * t) + .35 * std::sin(PI2 * 2 * f * t) * std::exp(-t * 4) + .15 * std::sin(PI2 * 3 * f * t) * std::exp(-t * 8)) * std::min(1.0, t * 400);
    }
    return (float)(.2 * v);
}
static void demos()
{
    MKDIR("build"); MKDIR("build/demos");
    struct D { const char* name; Settings s; };
    Settings a; a.seed = 3; a.sync = true; a.rateBeats = 1; a.timeSec = .375f; a.chance = .66f; a.smear = .42f; a.glitch = .25f; a.playing = true;
    Settings b = a; b.glitch = .7f; b.chance = .75f; b.smear = .55f; b.rateBeats = .5f;
    Settings c = a; c.dissolve = .8f; c.smear = .65f; c.glitch = .3f;
    Settings d = a; d.smear = .95f; d.chance = .5f; d.glitch = 0; d.depth = .3f;
    const D list[4] = { { "build/demos/1_init.wav", a }, { "build/demos/2_sparrows.wav", b }, { "build/demos/3_unravel.wav", c }, { "build/demos/4_cloud.wav", d } };
    for (const D& x : list)
    {
        const Out o = render(x.s, 14.0, [](int i) { return i < 9 * 44100 ? harp(i) : 0.0f; });
        wav(x.name, o.L, o.R);
        std::printf("demo %s peak %.2f\n", x.name, std::max(peak(o.L), peak(o.R)));
    }
}

int main()
{
    chanceLaw(); clocks(); density(); reverse(); safety(); contract(); cpu(); demos();
    std::printf(fails ? "\ndsp_test: %d FAILURES\n" : "\ndsp_test: all passed\n", fails);
    return fails ? 1 : 0;
}

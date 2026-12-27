// Frayz.cpp - a delay + reverb pedal that decides once per LFO cycle what to remember, how fast and which way round.
//
// SPDX-License-Identifier: MIT
//
// The sound (and the signal-flow picture) is in src/frayz_engine.h, the parameter list in src/frayz_params.h. This file
// maps the parameters and the MPC's transport to the engine and shows the last 16 decisions as stitches.
//
// Threads: a screen thread writes and announces the 16 read-only stitch values, at most 12 times a second, only those
// that changed, nothing for two seconds after a load. process() never calls the host (the exception: the short report
// after a preset pick, gc_preset_report.h) and shares only relaxed atomics with that thread. prepare() / reset() may
// arrive on another thread, so they only leave a note.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "frayz_engine.h"
#include "frayz_params.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace fzp;

class Frayz : public mpc::Plugin
{
public:
    Frayz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        auto knob = [&](const char* id, const char* name, float def) { addParam(floatParam(id, name, 0.0f, 100.0f, def, "", 1)); };
        auto both = [&](const char* id, const char* name, float def) { addParam(floatParam(id, name, -100.0f, 100.0f, def, "", 0)); };
        auto list = [&](const char* id, const char* name, std::vector<std::string> c, int def) { addParam(choiceParam(id, name, std::move(c), def)); };
        addParam(floatParam("level", "Level", -24.0f, 12.0f, 0.0f, "", 1));
        // the pedal face
        knob("rate", "Rate", 55.0f);
        knob("depth", "Depth", 20.0f);
        knob("chance", "Chance", 66.0f);
        knob("smear", "Smear", 42.0f);
        list("shape", "Shape", { kShapeName, kShapeName + kNumShapes }, 0);
        both("dissolve", "Dissolve", 0.0f);
        both("glitch", "Glitch", 25.0f);
        knob("time", "Time", 62.0f);
        knob("filter", "Filter", 78.0f);
        knob("mix", "Mix", 48.0f);
        addParam(boolParam("engage", "Engage", true));
        addParam(boolParam("hold", "Hold", false));
        list("modtype", "Mod Type", { "Vibrato", "Tremolo" }, 0);
        list("filtertype", "Filter Type", { "Low Pass", "High Pass" }, 0);
        // ours
        addParam(boolParam("sync", "Sync", false));
        list("division", "Division", { "Whole", "Dotted", "Triplet", "Half" }, 0);
        list("lfodiv", "LFO Div", { "x1", "x2", "x3", "x4", "/2", "/4" }, 0);
        knob("spread", "Spread", 50.0f);
        {
            std::vector<std::string> seeds{ "Off" };
            for (int i = 1; i <= 16; ++i) seeds.push_back(std::to_string(i));
            list("seed", "Seed", seeds, 3);
        }
        list("bars", "Bars", { kBarsName, kBarsName + 5 }, 2);
        knob("duck", "Duck", 0.0f);
        addParam(boolParam("trails", "Trails", false));
        list("mixmode", "Mix Mode", { "Standard", "Split" }, 0);
        // BENT: every one is inert while Bend is down
        knob("b_drops", "Drops", 0.0f);
        knob("b_finger", "Finger", 0.0f);
        knob("b_stuck", "Stuck Bit", 0.0f);
        knob("b_cross", "Cross", 0.0f);
        knob("b_holes", "Moth Holes", 0.0f);
        knob("b_hum", "Hum", 0.0f);
        list("b_address", "Address", { "STOCK", "XOR", "SHORT" }, 0);
        addParam(boolParam("b_bend", "Bend", false));
        for (int i = 0; i < 16; ++i)
        {
            char id[8], name[16];
            std::snprintf(id, sizeof id, "d_s%d", i + 1);
            std::snprintf(name, sizeof name, "Stitch %d", i + 1);
            Param p = floatParam(id, name, 0.0f, 4.0f, 0.0f, "", 0);
            p.automatable = false;
            addParam(p);
        }
        if (numParams() != kNumParams) mpc::log("Frayz: parameter count mismatch");
        addPrograms();
    }

    ~Frayz() override { stopScreen(); }

    // Called by the entry point below: the thread never sees a half-built or half-deleted plugin.
    void startScreen()
    {
#if !defined(__wasm__)
        if (!screen_.joinable()) screen_ = std::thread([this] { screenLoop(); });
#endif
    }
    void stopScreen()
    {
        { std::lock_guard<std::mutex> lk(mutex_); quit_.store(true); }
        wake_.notify_all();
        if (screen_.joinable()) screen_.join();
    }

    void restDisplay(bool on)                                      // while a state is written the stitches lie flat
    {
        saving_.store(on);
        if (on) for (int i = 0; i < 16; ++i) setNormalised(kStep1 + i, 0.0f);
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
    }
    void reset() override
    {
        resetPending_.store(true, std::memory_order_release);
        quiet_.store(true, std::memory_order_release);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        mpc::ScopedDenormalsOff noDenormals;
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { engine_.prepare(newFs); resetPending_.store(false); ready_ = true; }
        if (!ready_) { engine_.prepare(ctx.sampleRate); ready_ = true; }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_.reset();

        frz::Settings s;
        const mpc::Transport& t = ctx.transport;
        if (t.valid && t.tempoValid) s.bpm = t.bpm;
        s.playing = t.valid && t.playing && t.ppqValid;
        s.ppq = t.ppqPos;
        if (t.valid && t.timeSigNumerator > 0 && t.timeSigDenominator > 0)
            s.barQuarters = 4.0 * t.timeSigNumerator / t.timeSigDenominator;
        s.sync = getBool(kSync);
        s.rateHz = rateHz(get(kRate));
        s.rateBeats = (float)kNoteQuarters[noteOf(get(kRate))];
        s.timeSec = s.sync ? (float)(kNoteQuarters[noteOf(100.0f - get(kTime))] * 60.0 / (s.bpm > 20.0 ? s.bpm : 120.0))
                           : timeSec(get(kTime));
        s.depth = get(kDepth) * .01f;
        s.chance = get(kChance) * .01f;
        s.smear = get(kSmear) * .01f;
        s.shape = getInt(kShape);
        s.dissolve = get(kDissolve) * .01f;
        s.glitch = get(kGlitch) * .01f;
        s.filter = get(kFilter) * .01f;
        s.mix = get(kMix) * .01f;
        s.levelGain = std::pow(10.0f, get(kLevel) * .05f);        // once per block
        s.engage = getBool(kEngage);
        s.hold = getBool(kHold);
        s.tremolo = getInt(kModType) == 1;
        s.highPass = getInt(kFilterType) == 1;
        s.division = getInt(kDivision);
        s.lfoDiv = getInt(kLfoDiv);
        s.spread = get(kSpread) * .01f;
        s.seed = getInt(kSeed);
        s.barsIdx = getInt(kBars);
        s.duck = get(kDuck) * .01f;
        s.trails = getBool(kTrails);
        s.split = getInt(kMixMode) == 1;
        s.bend = getBool(kBend);
        s.drops = get(kBDrops) * .01f;
        s.finger = get(kBFinger) * .01f;
        s.stuck = get(kBStuck) * .01f;
        s.cross = get(kBCross) * .01f;
        s.holes = get(kBHoles) * .01f;
        s.hum = get(kBHum) * .01f;
        s.address = getInt(kBAddress);

        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_.process(s, inL, inR, outL, outR, ctx.numFrames);
    }

    // ---- the knob laws, shared with the read-outs ---------------------------------------------------------------------
    static float rateHz(float v) { return .1f * std::pow(120.0f, v * .01f); }              // 0.1 .. 12 Hz
    static float timeSec(float v) { return .02f * std::pow(60.0f, v * .01f); }             // 20 ms .. 1.2 s
    static int noteOf(float v)                                                             // synced: a knob steps the notes
    {
        int k = (int)(v * .01f * (float)(kNumNotes - 1) + .5f);
        return k < 0 ? 0 : (k >= kNumNotes ? kNumNotes - 1 : k);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[40];
        const int iv = (int)std::lround(v);
        const bool sync = getBool(kSync);
        switch (index)
        {
            case kLevel: std::snprintf(buf, sizeof buf, "%+.1f dB", (double)v); break;
            case kRate:
                if (sync) { out = kNoteName[noteOf(v)]; return true; }
                std::snprintf(buf, sizeof buf, "%.2f Hz", (double)rateHz(v)); break;
            case kTime:
                if (sync) { out = kNoteName[noteOf(100.0f - v)]; return true; }
                if (timeSec(v) < 1.0f) std::snprintf(buf, sizeof buf, "%d ms", (int)std::lround(timeSec(v) * 1000.0f));
                else std::snprintf(buf, sizeof buf, "%.2f s", (double)timeSec(v));
                break;
            case kChance:
                if (iv == 50) { out = "Plain"; return true; }
                if (iv < 50) std::snprintf(buf, sizeof buf, "In %d %%", (int)std::lround(6.0f + 94.0f * v * .02f));
                else std::snprintf(buf, sizeof buf, "Loop %d %%", (int)std::lround((v - 50.0f) * 2.0f * .92f));
                break;
            case kGlitch:
                if (std::abs(iv) < 3) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%s %d", iv < 0 ? "Steps" : "Random", std::abs(iv)); break;
            case kDissolve:
                if (std::abs(iv) < 3) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%s %d", iv < 0 ? "Crumble" : "Reverse", std::abs(iv)); break;
            case kDepth: case kSmear: case kMix: case kSpread:
                std::snprintf(buf, sizeof buf, "%d %%", iv); break;
            case kFilter:
            {
                const float f = v * .01f;
                const float hz = getInt(kFilterType) == 1 ? 20.0f * std::pow(150.0f, f) : 200.0f * std::pow(100.0f, f);
                if (getInt(kFilterType) == 0 && iv >= 100) { out = "Open"; return true; }
                if (hz >= 1000.0f) std::snprintf(buf, sizeof buf, "%.1f kHz", (double)hz * .001);
                else std::snprintf(buf, sizeof buf, "%d Hz", (int)std::lround(hz));
                break;
            }
            case kDuck: case kBDrops: case kBFinger: case kBStuck: case kBCross: case kBHoles: case kBHum:
                if (iv <= 0) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d %%", iv); break;
            default:
                if (index >= kStep1) { out = ""; return true; }
                return false;
        }
        out = buf;
        return true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Frayz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('F', 'r', 'y', 'z');   // == "uid" in plugin.json
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        std::vector<float> def((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) def[(size_t)i] = param(i).def;
        struct KV { int p; float v; };
        auto prog = [&](const char* name, std::initializer_list<KV> kv) {
            std::vector<float> v = def;
            for (const KV& x : kv) v[(size_t)x.p] = x.v;
            addProgram(name, v);
        };
        prog("Init", {});
        prog("Plain Repeats", { { kChance, 50 }, { kGlitch, 0 }, { kSmear, 30 }, { kDepth, 0 }, { kTime, 66 }, { kMix, 40 } });
        prog("Soft Sweater", { { kChance, 50 }, { kGlitch, 0 }, { kSmear, 88 }, { kDepth, 30 }, { kRate, 38 }, { kFilter, 66 }, { kMix, 46 } });
        prog("Harp Hall", { { kLevel, -0.8f }, { kChance, 56 }, { kSmear, 80 }, { kGlitch, -20 }, { kTime, 74 }, { kShape, 4 }, { kDepth, 25 }, { kSpread, 80 } });
        prog("Dropped Words", { { kChance, 24 }, { kSmear, 40 }, { kTime, 58 }, { kRate, 64 }, { kGlitch, 0 }, { kMix, 55 } });
        prog("Stutter Loom", { { kSync, 1 }, { kRate, 67 }, { kTime, 67 }, { kChance, 86 }, { kSmear, 22 }, { kGlitch, 0 }, { kMix, 55 }, { kSeed, 5 }, { kBars, 1 } });
        prog("Octave Sparrows", { { kChance, 60 }, { kGlitch, 68 }, { kSmear, 58 }, { kRate, 62 }, { kTime, 64 }, { kSeed, 8 }, { kBars, 2 } });
        prog("Stepping Stones", { { kSync, 1 }, { kRate, 56 }, { kTime, 55 }, { kChance, 66 }, { kGlitch, -72 }, { kSmear, 35 }, { kSeed, 2 }, { kBars, 2 } });
        prog("Crumbled Keys", { { kDissolve, -55 }, { kChance, 62 }, { kSmear, 46 }, { kFilter, 72 }, { kDepth, 18 }, { kMix, 50 } });
        prog("Backwards Birds", { { kLevel, -0.8f }, { kDissolve, 45 }, { kChance, 58 }, { kSmear, 52 }, { kTime, 76 }, { kGlitch, 0 }, { kMix, 55 } });
        prog("Unravelling", { { kDissolve, 82 }, { kChance, 68 }, { kSmear, 66 }, { kGlitch, 38 }, { kTime, 70 }, { kMix, 52 } });
        prog("Drum Moths", { { kSync, 1 }, { kRate, 89 }, { kTime, 89 }, { kChance, 80 }, { kGlitch, 45 }, { kSmear, 18 }, { kDuck, 30 }, { kMix, 45 }, { kSeed, 11 }, { kBars, 1 } });
        prog("Ducked Cloud", { { kSmear, 90 }, { kDuck, 70 }, { kChance, 52 }, { kGlitch, 15 }, { kMix, 55 }, { kTime, 72 } });
        prog("Wobble Knit", { { kDepth, 70 }, { kRate, 58 }, { kShape, 0 }, { kChance, 50 }, { kGlitch, 0 }, { kSmear, 35 }, { kTime, 40 } });
        prog("Tremble Yarn", { { kModType, 1 }, { kDepth, 75 }, { kRate, 70 }, { kShape, 3 }, { kChance, 55 }, { kSmear, 45 }, { kSync, 1 } });
        prog("Telephone Threads", { { kFilterType, 1 }, { kFilter, 68 }, { kChance, 40 }, { kGlitch, 30 }, { kSmear, 40 }, { kMix, 55 } });
        prog("Modulation Only", { { kMixMode, 1 }, { kMix, 0 }, { kDepth, 55 }, { kRate, 52 }, { kShape, 1 }, { kChance, 50 }, { kGlitch, 0 } });
        prog("Envelope Dice", { { kShape, 6 }, { kSeed, 0 }, { kChance, 30 }, { kDepth, 45 }, { kGlitch, 40 }, { kSmear, 40 }, { kMix, 55 } });
        prog("Frozen Stitch", { { kChance, 80 }, { kSmear, 62 }, { kTime, 46 }, { kGlitch, -40 }, { kSeed, 7 }, { kBars, 1 }, { kRate, 50 } });
        prog("Long Scarf", { { kTime, 90 }, { kChance, 64 }, { kSmear, 72 }, { kGlitch, 20 }, { kRate, 36 }, { kSpread, 85 }, { kMix, 46 } });
        prog("Bent: Moth Holes", { { kBend, 1 }, { kBHoles, 75 }, { kBDrops, 30 }, { kSmear, 55 }, { kChance, 62 } });
        prog("Bent: Crossed Needles", { { kBend, 1 }, { kBCross, 85 }, { kBHum, 30 }, { kChance, 55 }, { kSmear, 40 }, { kTime, 58 } });
        prog("Bent: Short Thread", { { kLevel, -0.8f }, { kBend, 1 }, { kBAddress, 2 }, { kBFinger, 55 }, { kChance, 68 }, { kSmear, 55 }, { kGlitch, 45 }, { kTime, 56 } });
        prog("Bent: Scrambled Loom", { { kBend, 1 }, { kBAddress, 1 }, { kBStuck, 62 }, { kChance, 62 }, { kSmear, 45 }, { kLevel, -1.0f } });
    }

    // ---- screen thread ----
    void screenLoop()
    {
        int wait = 30;                                             // two seconds of peace after an open or a load
        std::unique_lock<std::mutex> lk(mutex_);
        while (!quit_.load())
        {
            wake_.wait_for(lk, std::chrono::milliseconds(80), [this] { return quit_.load(); });
            if (quit_.load()) break;
            if (quiet_.exchange(false, std::memory_order_acq_rel)) { wait = 25; for (float& v : shown_) v = -1.0f; }
            if (wait > 0) { --wait; continue; }
            for (int i = 0; i < 16; ++i)
            {
                const float v = (float)engine_.steps[i].load(std::memory_order_relaxed) * .25f;
                if (saving_.load() || (getNormalised(kStep1 + i) == v && shown_[i] == v)) continue;
                setNormalised(kStep1 + i, v);
                shown_[i] = v;
                notifyHostParameterChanged(kStep1 + i);
            }
        }
    }

    frz::Engine engine_;
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ false };
    bool ready_ = false;

    float shown_[16] = { -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f };
    std::thread screen_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<bool> quit_{ false }, quiet_{ true }, saving_{ false };
};

// Entry: GC_PLUGIN_ENTRY's (gc_preset_report.h), plus the screen thread: started once the plugin object is completely built,
// stopped on effClose before it is deleted. The stitches stay out of the saved project: they are put to rest before a
// state is written, so the same settings always give the same file.
namespace {
VstIntPtr frayzDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    if (opcode == effClose && e != nullptr && e->object != nullptr)
        static_cast<Frayz*>(static_cast<mpc::Plugin*>(e->object))->stopScreen();
    if (opcode == effGetChunk && e != nullptr && e->object != nullptr)
    {
        Frayz* p = static_cast<Frayz*>(static_cast<mpc::Plugin*>(e->object));
        p->restDisplay(true);
        const VstIntPtr r = gc::PresetReporting<Frayz>::dispatcher(e, opcode, index, value, ptr, opt);
        p->restDisplay(false);
        return r;
    }
    return gc::PresetReporting<Frayz>::dispatcher(e, opcode, index, value, ptr, opt);
}
}  // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    AEffect* e = gc::PresetReporting<Frayz>::create(host);
    if (e == nullptr) return nullptr;
    e->dispatcher = &frayzDispatcher;
    if (e->object != nullptr) static_cast<Frayz*>(static_cast<mpc::Plugin*>(e->object))->startScreen();
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif

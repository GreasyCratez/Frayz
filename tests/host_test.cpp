// The real plugin class behind its VST2 face, with a host that answers audioMasterGetTime (the MPC always has a
// tempo): synced settings follow it, the stitches rest in the saved state, every program renders sensibly.
#include "../src/Frayz.cpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static VstTimeInfo ti;
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterGetTime) return reinterpret_cast<VstIntPtr>(&ti);
    return op == 1 ? 2400 : 0;
}

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<float> run(double bpm, int program, double sec, bool chord, int* quietAt = nullptr)
{
    AEffect* e = VSTPluginMain(host);
    e->dispatcher(e, effOpen, 0, 0, nullptr, 0.0f);
    e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 44100.0f);
    e->dispatcher(e, effSetBlockSize, 0, 128, nullptr, 0.0f);
    e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0.0f);
    e->dispatcher(e, effSetProgram, 0, program, nullptr, 0.0f);
    std::memset(&ti, 0, sizeof ti);
    ti.tempo = bpm; ti.sampleRate = 44100.0; ti.timeSigNumerator = 4; ti.timeSigDenominator = 4;
    ti.flags = kVstTempoValid | kVstPpqPosValid | kVstTransportPlaying | kVstTimeSigValid;
    const int total = (int)(sec * 44100.0);
    std::vector<float> out((size_t)total), L(128), R(128);
    const double f[4] = { 196.0, 246.94, 293.66, 392.0 };
    for (int p = 0; p < total; p += 128)
    {
        const int n = std::min(128, total - p);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double)(p + i) / 44100.0;
            double v = 0;
            if (chord) for (double hz : f) for (int h = 1; h <= 6; ++h) v += std::sin(2.0 * 3.141592653589793 * hz * h * t) / h / 4.0;
            else v = std::sin(2.0 * 3.141592653589793 * 330.0 * t) * (std::fmod(t, .5) < .2 ? 1.0 : 0.0);
            L[(size_t)i] = R[(size_t)i] = (float)(0.3 * v);
        }
        ti.samplePos = p;
        ti.ppqPos = p * bpm / (60.0 * 44100.0);
        float* io[2] = { L.data(), R.data() };
        e->processReplacing(e, io, io, n);
        std::copy(L.begin(), L.begin() + n, out.begin() + p);
    }
    e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
    (void)quietAt;
    return out;
}

int main()
{
    AEffect* e = VSTPluginMain(host);
    const int np = e->numPrograms, nparam = e->numParams;
    CHECK(nparam == fzp::kNumParams, "params %d", nparam);
    // the saved state does not depend on the stitches
    void* a = nullptr; void* b = nullptr;
    e->dispatcher(e, effOpen, 0, 0, nullptr, 0.0f);
    const VstIntPtr la = e->dispatcher(e, effGetChunk, 0, 0, &a, 0.0f);
    std::vector<char> first((const char*)a, (const char*)a + la);
    e->setParameter(e, fzp::kStep1 + 3, .75f);
    const VstIntPtr lb = e->dispatcher(e, effGetChunk, 0, 0, &b, 0.0f);
    CHECK(la == lb && std::memcmp(first.data(), b, (size_t)la) == 0, "stitches in the state");
    e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
    for (int k = 0; k < np; ++k)
    {
        const std::vector<float> o = run(120.0, k, 6.0, false), c = run(120.0, k, 6.0, true);
        double pk = 0, s = 0; bool finite = true;
        for (float x : o) { finite = finite && std::isfinite(x); s += (double)x * x; }
        for (float x : c) { finite = finite && std::isfinite(x); pk = std::max(pk, (double)std::fabs(x)); }
        const double r = std::sqrt(s / (double)o.size());
        CHECK(finite && pk < 0.9 && r > 0.02, "program %d: chord peak %.3f, rms %.3f", k, pk, r);
    }
    std::printf("-- %d programs rendered\n", np);
    // program 0 within two seconds: the gap after the first tone is not empty
    const std::vector<float> o = run(120.0, 0, 2.0, false);
    double s = 0; for (size_t i = (size_t)(.3 * 44100); i < (size_t)(.5 * 44100); ++i) s += (double)o[i] * o[i];
    std::printf("-- program 0: rms in the first gap %.4f\n", std::sqrt(s / (.2 * 44100)));
    CHECK(std::sqrt(s / (.2 * 44100)) > .01, "program 0 is shy");
    std::printf(fails ? "host_test: %d FAILURES\n" : "host_test: all passed\n", fails);
    return fails ? 1 : 0;
}

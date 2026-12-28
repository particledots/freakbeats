// The engine's own tests: no JUCE, no host. The build workflow runs them on every push, on Linux, on an Intel Mac and on an
// Apple Silicon Mac. The stand-in host is Quids Axonanon's.

#include "freaks/Engine.h"
#include "freaks/Presets.h"
#include "freaks/Scales.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace freaks;

static long long checks = 0, failures = 0;
#define CHECK(cond, ...)                                                                   \
    do {                                                                                   \
        ++checks;                                                                          \
        if (! (cond)) {                                                                    \
            if (++failures <= 40) { std::printf ("FAIL line %d: %s   ", __LINE__, #cond);  \
                                    std::printf (__VA_ARGS__); std::printf ("\n"); }       \
        }                                                                                  \
    } while (0)

// ------------------------------------------------------------------------------------------------ a stand-in host

struct Ev { long long at; char kind; int channel, number, value; };      // kind: n note, p passed message
static bool operator== (const Ev& a, const Ev& b) { return a.at == b.at && a.kind == b.kind && a.channel == b.channel && a.number == b.number && a.value == b.value; }

struct Recorder final : Sink
{
    std::vector<Ev> all;
    long long base = 0;
    int size = 0, lastOffset = 0, badOrder = 0, badOffset = 0;
    void look (int o) { badOffset += o < 0 || (size > 0 && o >= size) ? 1 : 0; }
    void note (int o, int ch, int n, int v) override { look (o); badOrder += o < lastOffset ? 1 : 0; lastOffset = o; all.push_back ({ base + o, 'n', ch, n, v }); }
    void pass (int i) override                       { all.push_back ({ base + lastOffset, 'p', 0, i, 0 }); }
};

struct KeyAt { double q; bool on; int note; int nudge = 0; int channel = 0; };     // a key at a place in the song (nudge: samples of rounding)

struct Host
{
    Engine e;
    Settings s;
    Recorder r;
    double sr = 48000.0, bpm = 120.0, ppq = 0.0;
    int beats = 4, unit = 4;
    bool playing = true, looping = false;
    double loopStart = 0.0, loopEnd = 0.0;
    long long sample = 0;

    explicit Host (double rate = 48000.0) : sr (rate) { e.prepare (rate); }
    double qps() const { return bpm / 60.0 / sr; }

    void block (int n, const std::vector<InputEvent>& ev = {})
    {
        Block b;
        b.playing = playing; b.havePosition = true; b.looping = looping; b.ppq = ppq; b.bpm = bpm; b.sampleRate = sr;
        b.loopStart = loopStart; b.loopEnd = loopEnd; b.beats = beats; b.beatUnit = unit; b.numSamples = n;
        r.base = sample; r.size = n; r.lastOffset = 0;
        e.process (s, b, ev.data(), (int) ev.size(), r);
        sample += n;
        if (playing) ppq += n * qps();
        if (playing && looping && ppq >= loopEnd - 1.0e-9) ppq = loopStart + (ppq - loopEnd);
    }
    // Plays up to a place in the song. sizes: how big each block is.
    void playTo (double q, const std::function<int()>& sizes, const std::vector<KeyAt>& keys = {})
    {
        while (ppq < q - 1.0e-9)
        {
            int n = sizes();
            n = std::min (n, std::max (1, (int) std::llround ((q - ppq) / qps())));
            std::vector<InputEvent> ev;
            for (const auto& k : keys)
            {
                const long long o = std::llround ((k.q - ppq) / qps()) + k.nudge;
                if (o >= 0 && o < n) ev.push_back ({ (int) o, k.on ? InputEvent::noteOn : InputEvent::noteOff, (std::uint8_t) k.channel, (std::uint8_t) k.note });
            }
            std::stable_sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.offset < b.offset; });
            block (n, ev);
        }
    }
    void stop() { playing = false; block (64); }
};

static std::function<int()> fixed (int n) { return [n] { return n; }; }
static std::function<int()> mixed (unsigned seed)
{
    auto g = std::make_shared<std::mt19937> (seed);
    return [g] { static const int sizes[] = { 1, 7, 16, 32, 64, 100, 128, 256, 333, 512, 1024, 2048 }; return sizes[(*g)() % 12]; };
}

struct NoteEv { double q; int ch, pitch, vel; };
static std::vector<NoteEv> notesOf (const Host& h, double startQ, long long startSample = 0)
{
    std::vector<NoteEv> v;
    for (const auto& e : h.r.all) if (e.kind == 'n') v.push_back ({ startQ + (double) (e.at - startSample) * h.qps(), e.channel, e.number, e.value });
    return v;
}
// The same notes at the same places in the song (to within two samples)?
static bool sameNotes (const std::vector<NoteEv>& a, const std::vector<NoteEv>& b, double tol, const char* what)
{
    if (a.size() != b.size()) { std::printf ("   %s: %d against %d note messages\n", what, (int) a.size(), (int) b.size()); return false; }
    for (size_t i = 0; i < a.size(); ++i)
        if (std::fabs (a[i].q - b[i].q) > tol || a[i].ch != b[i].ch || a[i].pitch != b[i].pitch || a[i].vel != b[i].vel)
        {
            std::printf ("   %s: message %d: %.5f %d/%d against %.5f %d/%d\n", what, (int) i, a[i].q, a[i].pitch, a[i].vel, b[i].q, b[i].pitch, b[i].vel);
            return false;
        }
    return true;
}
static int leftOn (const std::vector<Ev>& all)
{
    std::map<std::pair<int, int>, bool> on;
    for (const auto& e : all) if (e.kind == 'n') on[{ e.channel, e.number }] = e.value > 0;
    int n = 0;
    for (auto& k : on) n += k.second ? 1 : 0;
    return n;
}


static Settings randomSettings (std::mt19937& g)
{
    Settings s;
    for (int i = 0; i < 2; ++i)
    {
        s.source[i] = g() % 5 < 3 ? sourceClock : (int) (g() % 3);
        s.clock[i] = (int) (g() % kNumClocks); s.fine[i] = g() % 2 ? 0 : (int) (g() % 2001) - 1000; s.free[i] = (int) (g() % kFreeSteps); s.down[i] = (int) (g() % 9);
    }
    s.late = g() % 2 ? 0 : (int) (g() % 100);
    s.restart = (int) (g() % kNumRestarts); s.fastest = (int) (g() % kNumFastest); s.length = g() % 2 ? lengthGate : (int) (g() % kNumLengths);
    s.scale = (int) (g() % 28); s.key = (int) (g() % 12); s.lowest = 12 + (int) (g() % 61); s.range = 1 + (int) (g() % 6);
    for (int i = 0; i < kRings; ++i) { s.on[i] = g() % 6 != 0; s.octave[i] = (int) (g() % 7) - 3; s.velocity[i] = 1 + (int) (g() % 127); s.channel[i] = 1 + (int) (g() % 4); }
    for (int& n : s.gate) n = 1 + (int) (g() % kGatePlaces);
    return s;
}
static std::vector<Ev> onsOf (const std::vector<Ev>& all, int channel = 0)
{
    std::vector<Ev> v;
    for (const auto& e : all) if (e.kind == 'n' && e.value > 0 && (channel == 0 || e.channel == channel)) v.push_back (e);
    return v;
}
static Settings clocks (int a, int b) { Settings s; s.clock[0] = a; s.clock[1] = b; return s; }

// ------------------------------------------------------------------------------------------------ 1. the circuit

// The module part by part, written from the schematic and without any of the engine's code: a pulse from the 4070 on every edge;
// the 40193 counts when a pulse ends while the other input's is not there; the 4555s wired as drawn.
struct Module
{
    static constexpr double pulse = 48.0e-9;                                  // 220 ohms x 220 pF
    std::vector<std::pair<double, int>> trace { { 0.0, 0 } };
    double together = 1.0e9;                                                  // the first time two pulses overlap: the real chip then loses one
    Module (const std::vector<double>& in1, const std::vector<double>& in2)
    {
        struct End { double at; int input; double began; };
        std::vector<End> ends;
        for (double t : in1) ends.push_back ({ t + pulse, 0, t });
        for (double t : in2) ends.push_back ({ t + pulse, 1, t });
        std::sort (ends.begin(), ends.end(), [] (auto& a, auto& b) { return a.at < b.at; });
        int count = 0;
        for (size_t i = 1; i < ends.size(); ++i) if (ends[i].input != ends[i - 1].input && ends[i].at - ends[i - 1].at < pulse) { together = ends[i - 1].at; break; }
        for (auto& e : ends)
        {
            const auto& other = e.input == 0 ? in2 : in1;
            auto k = std::upper_bound (other.begin(), other.end(), e.at);
            if (k != other.begin() && e.at < *(k - 1) + pulse) continue;        // the other clock is low: this one does not count
            count = (count + (e.input == 0 ? 1 : 15)) % 16;
            trace.push_back ({ e.at, count });
        }
    }
    // One half of a 4555: enable (active low), A, B -> output 0..3 or none.
    static int half4555 (bool enableBar, bool a, bool b) { return enableBar ? -1 : (b ? (a ? 3 : 2) : (a ? 1 : 0)); }
    static void lights (int count, int (&out)[4])
    {
        const bool q1 = count & 1, q2 = count & 2, q3 = count & 4, q4 = count & 8;                // 40193 pins 3, 2, 6, 7
        out[0] = half4555 (q1, q2, q3);                                                           // 4555 A: pins 1, 2, 3
        out[1] = half4555 (q2, q3, q4);                                                           // 4555 A: pins 15, 14, 13
        out[2] = half4555 (q3, q4, q1);                                                           // 4555 B: pins 1, 2, 3
        out[3] = half4555 (q4, q1, q2);                                                           // 4555 B: pins 15, 14, 13
    }
};

static void testCircuit()
{
    for (int c = 0; c < 16; ++c) { int l[4]; Module::lights (c, l); for (int r = 0; r < 4; ++r) CHECK (lightAt (r, c) == l[r], "count %d ring %d", c, r); }

    // The places, as traced on the board and turned round to the front: outputs 0, 1, 2, 3 of each ring.
    const int places[4][4] = { { bottomRight, topRight, topLeft, bottomLeft }, { topLeft, bottomLeft, bottomRight, topRight }, { bottomRight, topRight, topLeft, bottomLeft }, { bottomRight, topRight, topLeft, bottomLeft } };
    for (int r = 0; r < 4; ++r) for (int l = 0; l < 4; ++l) CHECK (placeOf (r, l) == places[r][l], "ring %d light %d sits at %d", r, l, places[r][l]);

    // The engine's formula against the module, for random speeds from slow clocks to audio.
    std::mt19937 g (1);
    long long compared = 0, wrong = 0; int met = 0;
    for (int round = 0; round < 1200; ++round)
    {
        Settings s; s.restart = restartOff;
        const double bpm = 60.0 + (double) (g() % 1200) / 10.0;
        double hz[2];
        for (int i = 0; i < 2; ++i)
        {
            s.source[i] = (int) (g() % 2); s.clock[i] = (int) (g() % kNumClocks); s.fine[i] = (int) (g() % 2001) - 1000; s.free[i] = (int) (g() % kFreeSteps);
            const double fine = 1.0 + s.fine[i] / 10000.0;
            hz[i] = fine * (s.source[i] == sourceClock ? bpm / 60.0 * 960000.0 / (double) clockTicks (s.clock[i], 4 * kTicksPerQuarter) : (double) freeTenthMilliHz (s.free[i]) / 10000.0);
        }
        s.late = (int) (g() % 100);
        const double seconds = std::min (300.0, 400.0 / std::max (hz[0], hz[1]));
        std::vector<double> in[2];
        for (int i = 0; i < 2; ++i) for (int k = 0;; ++k) { const double t = 1.0e-6 + (k * 0.5 + (i == 1 ? s.late / 100.0 : 0.0)) / hz[i]; if (t > seconds) break; in[i].push_back (t); }
        const Module m (in[0], in[1]);
        for (size_t k = 1; k + 1 < m.trace.size(); ++k)
        {
            const double a = m.trace[k].first, b = m.trace[k + 1].first;
            if (b >= m.together) { ++met; break; }                               // both at the same instant is the engine's own rule: they cancel
            if (b - a < 4.0e-6) continue;                                        // the engine's ticks are about half a millionth of a second
            const Tick at = (Tick) std::llround (((a + b) * 0.5 - 1.0e-6) * bpm / 60.0 * 960000.0);
            ++compared; wrong += Engine::countAt (s, 4 * kTicksPerQuarter, bpm, at) != m.trace[k].second;
        }
    }
    CHECK (wrong == 0 && compared > 200000, "the count is the module's at %lld places (%lld wrong)", compared, wrong);
    std::printf ("against the module, part by part: 1200 pairs of speeds, %lld places, %lld different (%d pairs followed until two edges fell together)\n", compared, wrong, met);

    // What the build guide says of the rings. Steps a light makes on its ring while the count runs through.
    auto step = [] (int ring, int a, int b) { return (placeOf (ring, b) - placeOf (ring, a)) & 3; };       // 1 = one place clockwise
    for (int up = 0; up < 2; ++up)
    {
        int turned[4] = {}, jumps[4] = {}, lit[4] = {}, gates[4] = {};
        for (int r = 0; r < 4; ++r)
        {
            int last = -1, before = -1;
            for (int i = 0; i <= 160; ++i)
            {
                const int c = (up ? i : 1600 - i) % 16, l = lightAt (r, c);
                if (l >= 0 && last >= 0 && l != last) { const int d = step (r, last, l); if (d == 1) ++turned[r]; else if (d == 3) --turned[r]; else ++jumps[r]; }
                if (l >= 0) { last = l; ++lit[r]; if (l != before) ++gates[r]; }
                before = l;
            }
        }
        const int way = up ? -1 : 1;
        CHECK (way * turned[0] >= 78 && way * turned[1] >= 38 && way * turned[1] <= 41, "IN 1 %s: top and second turn %s, the second at half the speed (%d, %d)", up ? "faster" : "slower", up ? "anticlockwise" : "clockwise", turned[0], turned[1]);
        CHECK (jumps[2] >= 58 && std::abs (turned[2]) <= 21 && jumps[0] == 0 && jumps[1] == 0, "the third jumps across (%d jumps)", jumps[2]);
        CHECK (way * turned[3] >= 68 && gates[3] >= 80 && gates[0] >= 80 && gates[3] <= 82 && gates[0] <= 82, "the bottom one turns in bursts, as many gates as the top (%d, %d)", gates[3], gates[0]);
        for (int r = 0; r < 4; ++r) CHECK (lit[r] >= 80 && lit[r] <= 82, "each ring is lit half the time");
    }
    int burst[16]; for (int c = 0; c < 16; ++c) burst[c] = lightAt (3, c) >= 0; for (int c = 0; c < 16; ++c) CHECK (burst[c] == (c < 8), "eight counts on, eight off");
}

static void testMenus()
{
    const Tick bar = 4 * kTicksPerQuarter;
    const double quarters[kNumClocks] = { 16, 8, 4, 3, 2, 4.0 / 3, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.375, 0.25, 1.0 / 6, 0.125, 1.0 / 12 };
    for (int i = 0; i < kNumClocks; ++i) CHECK (std::fabs ((double) clockTicks (i, bar) - quarters[i] * 960000.0) < 1.0e-6, "clock %d is exact", i);
    CHECK (freeTenthMilliHz (0) == 500 && freeTenthMilliHz (kFreeSteps - 1) == 20000000, "0.05 to 2000 Hz");
    for (int i = 1; i < kFreeSteps; ++i) CHECK (freeTenthMilliHz (i) > freeTenthMilliHz (i - 1) && (double) freeTenthMilliHz (i) <= 1.0101 * (double) freeTenthMilliHz (i - 1), "step %d", i);
    for (double hz : { 0.05, 0.1, 1.0, 7.5, 8.0, 110.0, 440.0, 441.0, 999.0, 1000.0, 2000.0 }) CHECK (std::fabs ((double) freeTenthMilliHz (freeStepFor (hz)) / 10000.0 - hz) < 1.0e-9, "%.2f Hz can be set exactly", hz);
    CHECK (freeStepFor (8.0) == Settings().free[0] && freeStepFor (7.5) == Settings().free[1], "the defaults are 8 and 7.5 Hz (%d, %d)", freeStepFor (8.0), freeStepFor (7.5));
    // Every key at every octave down: the number of edges in 100 seconds is twice its frequency times 100.
    double worst = 0.0;
    for (int down = 0; down <= kMaxDown; ++down) for (int note = 0; note < 128; note += 1)
    {
        Host h; h.s.source[0] = sourceKeys; h.s.source[1] = sourceKeys; h.s.down[0] = h.s.down[1] = down; h.s.restart = restartOff;
        h.block (64, { { 0, InputEvent::noteOn, 0, (std::uint8_t) note } });
        const Rate r = h.e.rateNow (0);
        const double hz = 440.0 * std::pow (2.0, (note - 69) / 12.0 - down), mine = (double) r.num / (double) r.den * 960000.0 * 2.0 / 2.0;
        worst = std::max (worst, std::fabs (mine / hz - 1.0));                   // edges per tick * ticks per second (120 bpm: 1,920,000) / 2
    }
    CHECK (worst < 1.0e-9, "keys have the frequency of their pitch (worst %.1e)", worst);
}

// ------------------------------------------------------------------------------------------------ 2. drift, matching, the limit

static void testBehaviour()
{
    {   // two clocks in perfect step: one light on each ring, nothing moves
        Host h; h.s = clocks (clock8, clock8); h.s.restart = restart4; h.playTo (15.9, fixed (256));
        CHECK (onsOf (h.r.all).size() == 4, "matched and in step: one note each, then nothing (%d)", (int) onsOf (h.r.all).size());
        h.playTo (31.9, fixed (256)); CHECK (onsOf (h.r.all).size() == 8, "and again at the restart");
    }
    {   // half a wave late: it flickers on one light
        Host h; h.s = clocks (clock8, clock8); h.s.late = 25; h.s.restart = restartOff; h.playTo (32.0, fixed (256));
        std::set<int> seen; for (auto& e : onsOf (h.r.all, 1)) seen.insert (e.number);
        CHECK (seen.size() == 1 && onsOf (h.r.all, 1).size() > 60, "matched, one a little late: the top ring flickers on one light (%d lights, %d notes)", (int) seen.size(), (int) onsOf (h.r.all, 1).size());
    }
    for (int fine : { 100, -100, 25, 1000 })
    {   // nearly equal: a slow drift. One turn of the top ring is 8 counts, so 4 cycles of difference.
        Settings s = clocks (clock8, clock8); s.fine[1] = fine; s.restart = restartOff;
        const Tick bar = 4 * kTicksPerQuarter, end = bar * 400;
        long long moved = 0; int before = Engine::countAt (s, bar, 120.0, 0);
        for (Tick t = 0; t <= end; t += 40000) { const int c = Engine::countAt (s, bar, 120.0, t); int d = (c - before) & 15; if (d > 7) d -= 16; moved += d; before = c; }
        const double want = -2.0 * 400.0 * 8.0 * fine / 10000.0;                                       // counts: two for every cycle of difference
        CHECK (std::fabs ((double) moved - want) <= 2.0, "%.2f %% apart: %lld counts in 400 bars, %.0f expected", fine / 100.0, moved, want);
    }
    // Real notes of a slow drift: each light in turn, the way it should go.
    for (int way : { 1, -1 })
    {
        Host h; h.s = clocks (clock4, clock4); h.s.fine[1] = 200 * way; h.s.restart = restartOff; h.playTo (800.0, fixed (512));
        int turned = 0, last = -1;
        for (auto& e : onsOf (h.r.all, 1)) { int l = -1; for (int i = 0; i < 4; ++i) if (gatePitch (0, i, h.s) == e.number) l = i; if (last >= 0 && l != last) { const int d = (l - last) & 3; turned += d == 1 ? 1 : (d == 3 ? -1 : 100000); } last = l; }
        CHECK (std::abs (turned + way * 16) <= 1, "IN 2 2 %% %s for 200 bars: %d steps of the top ring", way > 0 ? "faster" : "slower", turned);
    }
    {   // audio: 440 against 441 Hz turns the top ring once in 4 seconds, however few notes there are
        Host h; h.s.source[0] = h.s.source[1] = sourceFree; h.s.free[0] = freeStepFor (440.0); h.s.free[1] = freeStepFor (441.0); h.s.restart = restartOff;
        const Tick bar = 4 * kTicksPerQuarter;
        for (int k = 0; k < 20; ++k) { const Tick t = 1920000LL * 4 * k + 9; const int c = Engine::countAt (h.s, bar, 120.0, t); CHECK (((c + 8 * k + 1) & 15) <= 2, "after %d seconds it has turned %d times (count %d)", 4 * k, k, c); }
        h.playTo (128.0, fixed (512)); CHECK (onsOf (h.r.all, 1).size() >= 30 && h.e.tooFastToFollow(), "and it is heard (%d notes)", (int) onsOf (h.r.all, 1).size());
    }

    // The limit: never two strikes of a ring in one window, whatever the settings and the keys.
    std::mt19937 g (5);
    long long strikes = 0, broken = 0; double most = 0.0;
    for (int round = 0; round < 500; ++round)
    {
        Host h; h.s = randomSettings (g); for (int i = 0; i < 4; ++i) { h.s.channel[i] = i + 1; h.s.on[i] = true; }
        if (round % 3 == 0) { h.s.source[0] = h.s.source[1] = sourceFree; h.s.free[0] = 3000 + (int) (g() % 1201); h.s.free[1] = 3000 + (int) (g() % 1201); }
        std::vector<KeyAt> keys; for (int i = 0; i < 30; ++i) { const double q = (double) (g() % 30000) / 1000.0; const int n = 30 + (int) (g() % 60); keys.push_back ({ q, true, n }); keys.push_back ({ q + 0.7, false, n }); }
        h.playTo (32.0, fixed (256), keys);
        const Tick w = fastestTicks (h.s.fastest), every = restartTicks (h.s.restart, 4 * kTicksPerQuarter);
        std::map<std::pair<int, Tick>, int> per;
        // two samples of slack: a note at the very edge of a window belongs to the next one
        for (auto& e : onsOf (h.r.all)) { const Tick t = (Tick) std::llround ((double) (e.at + 2) * h.qps() * 960000.0) - kSettle, rel = every > 0 ? t % every : t, base = every > 0 ? t / every * 100000 : 0; ++strikes; ++per[{ e.channel, base + rel / w }]; }
        for (auto& p : per) broken += p.second > 1;
        for (int c = 1; c <= 4; ++c) most = std::max (most, (double) onsOf (h.r.all, c).size() / 32.0 * (double) w / 960000.0);
    }
    CHECK (broken == 0 && most <= 1.02, "no ring ever strikes twice in a window (%lld of %lld do, at most %.2f a window)", broken, strikes, most);
    std::printf ("the limit: %lld notes at 500 settings, up to 2000 Hz: never two of a ring in one window\n", strikes);

    // With every edge slower than the window, nothing is lost but what the limit forbids: every opening gate is a note at its place.
    for (int a = 0; a < kNumClocks; ++a) for (int b = 0; b < kNumClocks; ++b)
    {
        Host h; h.s = clocks (a, b); h.s.restart = restartOff; h.playTo (32.0, fixed (512));
        if (h.e.tooFastToFollow()) continue;
        const Tick bar = 4 * kTicksPerQuarter, w = fastestTicks (fastest32);
        for (int r = 0; r < 4; ++r)
        {
            std::vector<Tick> want; int lit = -1;
            for (Tick t = 0; t < bar * 8 - 2000; t += 10000) { const int l = lightAt (r, Engine::countAt (h.s, bar, 120.0, t)); if (l >= 0 && l != lit) want.push_back (t); lit = l; }
            const auto got = onsOf (h.r.all, r + 1);
            std::set<Tick> places; for (auto& e : got) places.insert ((Tick) std::llround (((double) e.at * h.qps() * 960000.0 - (double) kSettle) / 10000.0) * 10000);
            int missing = 0, alone = 0;
            for (size_t i = 0; i < want.size(); ++i) { const bool first = i == 0 || want[i - 1] / w != want[i] / w; if (! first) continue; ++alone; if (places.count (want[i]) == 0 && ! (i >= 2 && want[i - 2] / w == want[i - 1] / w)) ++missing; }
            CHECK (missing == 0, "clocks %d and %d, ring %d: every gate is heard where it opens (%d of %d missing)", a, b, r, missing, alone);
        }
    }
}

// ------------------------------------------------------------------------------------------------ 3. the same on every processor

// Every note of 600 random settings, boiled down to one number. The number is written here: Linux, Apple Silicon and Intel must
// all arrive at it.
static void testFingerprint()
{
    std::uint64_t f = 1469598103934665603u;
    auto add = [&f] (std::int64_t v) { for (int i = 0; i < 8; ++i) { f ^= (std::uint64_t) (v >> (8 * i)) & 0xFFu; f *= 1099511628211u; } };
    std::mt19937 g (42);
    long long notes = 0;
    for (int round = 0; round < 600; ++round)
    {
        Host h; h.s = randomSettings (g); h.bpm = 60.0 + (double) (g() % 1800) / 10.0;
        std::vector<KeyAt> keys; for (int i = 0; i < 12; ++i) { const int n = 30 + (int) (g() % 60); keys.push_back ({ i * 2.5, true, n }); keys.push_back ({ i * 2.5 + 1.75, false, n }); }
        while (h.ppq < 32.0 - 1.0e-6) { const double q = h.ppq; h.playTo (std::min (32.0, q + 256.0 * h.qps()), fixed (256), keys); add (h.e.count()); }
        for (const auto& e : h.r.all) { add (e.at); add (e.kind); add (e.channel * 65536 + e.number * 256 + e.value); notes += e.kind == 'n'; }
    }
    std::printf ("fingerprint: %016llx over %lld note messages\n", (unsigned long long) f, notes);
    CHECK (f == 0xa00403416878886eu, "this processor and compiler give exactly the notes of every other (%016llx)", (unsigned long long) f);
}

// ------------------------------------------------------------------------------------------------ 4. the same place plays the same notes

static void testSamePlace()
{
    std::mt19937 g (3);
    int compared = 0; long long total = 0;
    for (int round = 0; round < 400; ++round)
    {
        Settings s = randomSettings (g);
        for (int i = 0; i < 2; ++i) if (s.source[i] == sourceKeys) s.source[i] = (int) (g() % 2);          // keys: see testKeys
        const double end = 40.0, bpm = 70.0 + (double) (g() % 1000) / 10.0;
        Host whole; whole.s = s; whole.bpm = bpm; whole.playTo (end, fixed (512));
        const auto all = notesOf (whole, 0.0);
        for (int k = 0; k < 3; ++k)
        {
            const double from = (double) (g() % 32000) / 1000.0, rates[] = { 48000.0, 44100.0, 96000.0 };
            Host part (rates[k]); part.s = s; part.bpm = bpm; part.ppq = from;
            part.playTo (end, k == 0 ? fixed (64) : (k == 1 ? fixed (1024) : mixed ((unsigned) round)));
            std::vector<NoteEv> x, y;
            for (auto& n : all) if (n.vel > 0 && n.q >= from + 0.012 && n.q < end - 0.01) x.push_back (n);
            for (auto& n : notesOf (part, from)) if (n.vel > 0 && n.q >= from + 0.012 && n.q < end - 0.01) y.push_back (n);
            CHECK (sameNotes (x, y, 1.5e-4, "from the middle"), "round %d: from %.3f as from the beginning (restart %d, fastest %d)", round, from, s.restart, s.fastest);
            ++compared; total += (long long) x.size();
            // with notes as long as their gates, what sounds there is what would be sounding
            if (s.length != lengthGate) continue;
            Host a, b; a.s = b.s = s; a.bpm = b.bpm = bpm; a.playTo (from + 0.05, fixed (64)); b.ppq = from; b.playTo (from + 0.05, fixed (64));
            for (int r = 0; r < 4; ++r) if (a.e.soundingLight (r) != b.e.soundingLight (r))
            {
                // allowed only for a light that came on too early for its window (and is not struck again before the next)
                const auto v = onsOf (a.r.all, 0); CHECK (a.e.soundingLight (r) < 0 || b.e.soundingLight (r) < 0, "round %d: ring %d sounds as if played from the beginning (%d, %d)", round, r, a.e.soundingLight (r), b.e.soundingLight (r)); (void) v;
            }
            if (! a.e.tooFastToFollow()) CHECK (a.e.count() == b.e.count() || whole.s.source[0] == sourceFree || whole.s.source[1] == sourceFree, "and the count is the same");
        }
    }
    std::printf ("same place, same notes: %d starts, %lld notes, three sample rates, block sizes 1 to 2048\n", compared, total);
    // Every control moved while playing and moved back: the same notes from there on.
    for (int round = 0; round < 80; ++round)
    {
        Settings s = randomSettings (g); s.source[0] = (int) (g() % 2); s.source[1] = (int) (g() % 2);
        Host a, b; a.s = b.s = s;
        for (int i = 0; i < 20; ++i) { b.s = randomSettings (g); b.playTo (0.7 * (i + 1), fixed (128)); }
        b.s = s; b.playTo (14.4, fixed (128)); a.playTo (14.4, fixed (128));
        a.r.all.clear(); b.r.all.clear(); a.playTo (30.0, fixed (128)); b.playTo (30.0, fixed (128));
        CHECK (onsOf (a.r.all) == onsOf (b.r.all) && a.e.count() == b.e.count(), "round %d: after every control was moved and moved back, the notes are what they would have been", round);
    }
}

static void testCycleAndJumps()
{
    std::mt19937 g (2);
    for (int round = 0; round < 120; ++round)
    {
        const Settings s = randomSettings (g);
        const double a = (double) (g() % 8), len = 1.0 + (double) (g() % 12) * 0.5;
        Host h; h.s = s; h.looping = true; h.loopStart = a; h.loopEnd = a + len; h.ppq = a;
        const auto sizes = mixed ((unsigned) round);
        const long long lap = std::llround (len / h.qps());
        while (h.sample < lap * 4)
        {
            const int n = (int) std::min ((long long) sizes(), lap * 4 - h.sample);
            std::vector<InputEvent> ev;                                                                  // the same keys on every pass
            for (long long at : { 0LL, 11000LL, 20000LL }) for (int k = 0; k < 5; ++k) { const long long o = at + k * lap - h.sample; if (o >= 0 && o < n) ev.push_back ({ (int) o, at == 20000 ? InputEvent::noteOff : InputEvent::noteOn, 0, (std::uint8_t) (at == 11000 ? 67 : 60) }); }
            for (int k = 1; k < 5; ++k) { const long long o = k * lap - 5000 - h.sample; if (o >= 0 && o < n) ev.push_back ({ (int) o, InputEvent::noteOff, 0, 67 }); }
            std::stable_sort (ev.begin(), ev.end(), [] (auto& x, auto& y) { return x.offset < y.offset; });
            h.block (n, ev);
        }
        std::vector<Ev> laps[4];
        for (auto e : h.r.all) if (e.kind == 'n' && e.value > 0) { const int k = (int) std::min (3LL, e.at / lap); e.at -= k * lap; laps[k].push_back (e); }
        for (int k = 1; k < 4; ++k)
        {
            bool same = laps[k].size() == laps[0].size();
            for (size_t i = 0; same && i < laps[0].size(); ++i) same = std::llabs (laps[k][i].at - laps[0][i].at) <= 2 && laps[k][i].number == laps[0][i].number;
            CHECK (same || lap <= 25000, "round %d: time round %d plays the same notes (%d, %d)", round, k + 1, (int) laps[0].size(), (int) laps[k].size());
        }
        std::vector<InputEvent> off { { 0, InputEvent::noteOff, 0, 60 }, { 0, InputEvent::noteOff, 0, 67 } };
        h.playing = false; h.block (64, off);
        int voices = 0; for (int i = 0; i < 4; ++i) voices += h.e.soundingLight (i) >= 0; CHECK (voices == 0 && leftOn (h.r.all) == 0, "cycle: nothing left on");

        Host j; j.s = s; j.playTo (3.3, fixed (256));                             // a jump: as if started there
        const double to = (double) (g() % 20);
        j.ppq = to; const long long from = j.sample; const size_t mark = j.r.all.size();
        j.playTo (to + 8.0, fixed (256));
        Host k; k.s = s; k.ppq = to; k.playTo (to + 8.0, fixed (256));
        std::vector<Ev> x, y;
        for (size_t i = mark; i < j.r.all.size(); ++i) { auto e = j.r.all[i]; e.at -= from; if (e.kind == 'n' && e.value > 0) x.push_back (e); }
        for (auto& e : k.r.all) if (e.kind == 'n' && e.value > 0) y.push_back (e);
        CHECK (x == y, "round %d: a jump plays what a start there plays (%d, %d)", round, (int) x.size(), (int) y.size());
        j.stop(); CHECK (leftOn (j.r.all) == 0, "jump: nothing left on");
    }
}

static void testTempoAndBars()
{
    // The tempo sweeps while playing: with tempo clocks the same notes at the same places.
    for (int round = 0; round < 20; ++round)
    {
        std::mt19937 g ((unsigned) round + 60); Settings s = randomSettings (g); s.source[0] = s.source[1] = sourceClock;
        Host a, b; a.s = b.s = s; a.playTo (64.0, fixed (256));
        std::vector<std::pair<double, int>> x, y; for (auto& n : notesOf (a, 0.0)) if (n.vel > 0 && n.q < 63.9) x.push_back ({ n.q, n.pitch });
        const auto sizes = mixed ((unsigned) round);
        while (b.ppq < 64.0) { b.bpm = 120.0 + 70.0 * std::sin (b.ppq * 0.7); const double q = b.ppq, step = b.qps(); const size_t mark = b.r.all.size(); const long long at = b.sample; b.block (sizes()); for (size_t i = mark; i < b.r.all.size(); ++i) if (b.r.all[i].kind == 'n' && b.r.all[i].value > 0) { const double w = q + (double) (b.r.all[i].at - at) * step; if (w < 63.9) y.push_back ({ w, b.r.all[i].number }); } }
        bool same = x.size() == y.size(); for (size_t i = 0; same && i < x.size(); ++i) same = std::fabs (x[i].first - y[i].first) < 2.0e-4 && x[i].second == y[i].second;
        CHECK (same, "round %d: tempo changes: the same notes at the same places (%d, %d)", round, (int) x.size(), (int) y.size());
        b.stop(); CHECK (leftOn (b.r.all) == 0, "tempo changes: nothing left on");
    }
    // Every restart in 4/4, 3/4 and 7/8: all four rings start again, at that bar.
    for (int beats : { 4, 3, 7 }) for (int restart = restart1; restart < kNumRestarts; ++restart)
    {
        Host t; t.beats = beats; t.unit = beats == 7 ? 8 : 4; t.s.restart = restart; t.bpm = 200.0;
        const Tick every = restartTicks (restart, barTicksFor (beats, t.unit)), place = every * (1 + restart % 2);
        t.ppq = (double) place / 960000.0 - 0.6; t.playTo ((double) place / 960000.0 - 0.001, fixed (128)); t.r.all.clear(); t.playTo ((double) place / 960000.0 + 0.01, fixed (32));
        CHECK (t.e.stretchStart() == place && onsOf (t.r.all).size() == 4 && t.e.count() == 0, "%d/%d restart %d: all four rings begin again (%d)", beats, t.unit, restart, (int) onsOf (t.r.all).size());
    }
    Host c; c.ppq = -4.0; c.playTo (0.0, fixed (256)); CHECK (onsOf (c.r.all).size() > 4, "a count-in plays");
}

// ------------------------------------------------------------------------------------------------ 5. notes

static void testNotes()
{
    CHECK (scales::kNumScales == 28, "28 scales");
    // A gate's note, against a search written another way.
    std::mt19937 g (9);
    for (int round = 0; round < 60000; ++round)
    {
        const Settings s = randomSettings (g);
        const int ring = (int) (g() % 4), light = (int) (g() % 4), p = gatePitch (ring, light, s), top = std::min (127, s.lowest + 12 * s.range);
        std::set<int> of; for (int i = 0; i < scales::kScales[s.scale].count; ++i) of.insert (scales::kScales[s.scale].notes[(size_t) i]);
        int left = s.gate[ring * 4 + light], n = s.lowest - 1;
        while (left > 0) { ++n; if (of.count ((n - s.key + 120) % 12)) --left; }
        while (n > top) n -= 12;
        n += 12 * s.octave[ring];
        CHECK (p >= 0 && p <= 127 && (n < 0 || n > 127 ? (p - n) % 12 == 0 : p == n), "ring %d light %d: %d, expected %d", ring, light, p, n);
    }
    // The notes of the approved draft.
    const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const char* const draft[16] = { "C2", "D#2", "G2", "C3", "C1", "G1", "D#1", "G#1", "C3", "G#2", "G3", "D#3", "C3", "D3", "D#3", "G3" };
    for (int i = 0; i < 16; ++i) { const int p = gatePitch (i / 4, i % 4, Settings()); CHECK (std::string (names[p % 12]) + std::to_string (p / 12 - 2) == draft[i], "gate %d of ring %d is %s", i % 4 + 1, i / 4 + 1, draft[i]); }

    // First load: four rings at once on Play, in key.
    Host h; h.block (512); CHECK (onsOf (h.r.all).size() == 4, "first load: Play makes four notes at once (%d)", (int) onsOf (h.r.all).size());
    h.playTo (32.0, fixed (256));
    int per[5] = {}; for (auto& e : onsOf (h.r.all)) { ++per[e.channel]; CHECK ((allowedNotes (5) >> (e.number % 12)) & 1u, "in key (%d)", e.number); }
    std::printf ("defaults: %d notes in 8 bars: %d, %d, %d and %d\n", (int) onsOf (h.r.all).size(), per[1], per[2], per[3], per[4]);
    CHECK (per[1] > 60 && per[2] > 30 && per[3] > 50 && per[4] > 50, "first load: every ring plays");

    // Length: how long each note is.
    for (int length = 0; length < kNumLengths; ++length)
    {
        Host p; p.s.length = length; p.s.restart = restartOff; p.s.clock[0] = clock4; p.s.clock[1] = clock4D; p.playTo (31.0, mixed ((unsigned) length));
        for (int ch = 1; ch <= 4; ++ch)
        {
            std::vector<NoteEv> v; for (auto& n : notesOf (p, 0.0)) if (n.ch == ch) v.push_back (n);
            int wrong = 0, count = 0;
            for (size_t i = 0; i + 2 < v.size(); ++i)
            {
                if (v[i].vel == 0) continue;
                ++count; wrong += v[i + 1].vel != 0 || v[i + 1].pitch != v[i].pitch;
                const double is = v[i + 1].q - v[i].q, toNext = v[i + 2].q - v[i].q, want = (double) lengthTicks (length) / 960000.0;
                if (length == lengthNext) wrong += std::fabs (is - toNext) > 1.0e-4;
                else if (length != lengthGate) wrong += std::fabs (is - std::min (want, toNext)) > 1.0e-4;
                else
                {
                    const Tick from = (Tick) std::llround (v[i].q * 960000.0) - kSettle; Tick t = (from + 2000) / 5000 * 5000;        // as long as the light is lit
                    const int light = lightAt (ch - 1, Engine::countAt (p.s, 4 * kTicksPerQuarter, 120.0, t));
                    while (lightAt (ch - 1, Engine::countAt (p.s, 4 * kTicksPerQuarter, 120.0, t)) == light) t += 5000;
                    wrong += std::fabs ((double) (t - from) / 960000.0 - is) > 2.0e-4;
                }
            }
            CHECK (wrong == 0 && count > 6, "length %d ring %d: every note as long as it should be (%d notes, %d wrong)", length, ch, count, wrong);
        }
    }

    // Changing controls while a note sounds: it is ended on the channel and pitch it began with; a ring switched off ends at once.
    Host x; x.s = clocks (clockBar, clock4Bars); x.s.length = lengthNext; x.s.restart = restartOff; x.playTo (0.3, fixed (64));
    const int was = x.e.soundingPitch (1); CHECK (was >= 0, "ring 2 sounds");
    x.s.octave[1] = 2; x.s.channel[1] = 9; x.s.scale = 27; x.s.gate[4] = 9; x.r.all.clear(); x.playTo (0.6, fixed (64)); CHECK (x.r.all.empty() && x.e.soundingPitch (1) == was, "a sounding note stays as it is");
    x.s.on[1] = false; x.block (64); CHECK (x.e.soundingPitch (1) < 0 && x.r.all.size() == 1 && x.r.all[0].value == 0 && x.r.all[0].number == was && x.r.all[0].channel == 2, "a ring switched off ends at once, where it began");
    Host t; for (int i = 0; i < 4; ++i) { t.s.channel[i] = 1; t.s.octave[i] = 0; } for (int& n : t.s.gate) n = 8;                            // everything on one note
    t.playTo (16.0, fixed (64)); t.stop(); CHECK (leftOn (t.r.all) == 0, "four rings on one note: none is left");
}

// ------------------------------------------------------------------------------------------------ 6. keys

static void testKeys()
{
    // Keys on the grid, with the host rounding them a sample either way, at any block size and rate: always the same notes.
    for (int which = 0; which < 3; ++which) for (int down : { 0, 5, 8 }) for (int restart : { restart1, restartOff })
    {
        std::vector<NoteEv> want;
        for (int variant = 0; variant < 12; ++variant)
        {
            std::vector<KeyAt> keys;
            for (int i = 0; i < 30; ++i)
            {
                const int note = 40 + (i * 5) % 34, len = 1 + i % 4;
                keys.push_back ({ i * 0.5, true, note, i == 0 ? 0 : variant % 3 - 1 }); keys.push_back ({ i * 0.5 + 0.25 * len, false, note, (variant + 1) % 3 - 1 });
            }
            Host h (variant < 9 ? 48000.0 : 44100.0); if (which != 1) h.s.source[0] = sourceKeys; if (which != 0) h.s.source[1] = sourceKeys;
            h.s.down[0] = h.s.down[1] = down; h.s.restart = restart;
            h.playTo (15.9, variant < 3 ? fixed (512) : (variant < 6 ? fixed (32) : mixed ((unsigned) variant)), keys);
            const auto v = notesOf (h, 0.0);
            if (variant == 0) { want = v; CHECK (v.size() > 24, "keys make notes (%d)", (int) v.size()); }
            else CHECK (sameNotes (want, v, 1.2e-4, "keys on the grid"), "keys on %s, %d down, restart %d: rounding variant %d", which == 0 ? "IN 1" : (which == 1 ? "IN 2" : "both"), down, restart, variant);
        }
    }
    auto both = [] (Host& h) { h.s.source[0] = h.s.source[1] = sourceKeys; h.s.restart = restartOff; };
    auto hz = [] (const Rate& r) { return (double) r.num / (double) r.den * 960000.0; };
    {   // the lowest and the highest key
        Host h; both (h);
        h.block (256); CHECK (! h.e.rateNow (0).moves() && ! h.e.rateNow (1).moves(), "no key: both stand still");
        h.block (4800, { { 0, InputEvent::noteOn, 0, 69 } }); CHECK (std::fabs (hz (h.e.rateNow (0)) - 13.75) < 1e-6 && h.e.rateNow (0) == h.e.rateNow (1), "one key: both follow it (%f)", hz (h.e.rateNow (0)));
        h.r.all.clear(); h.playTo (8.0, fixed (256)); CHECK (onsOf (h.r.all).empty(), "and they match, so nothing moves");
        h.block (4800, { { 0, InputEvent::noteOn, 0, 81 }, { 0, InputEvent::noteOn, 0, 76 } }); CHECK (std::fabs (hz (h.e.rateNow (0)) - 13.75) < 1e-6 && std::fabs (hz (h.e.rateNow (1)) - 27.5) < 1e-6, "three keys: the lowest and the highest");
        h.r.all.clear(); h.playTo (12.0, fixed (256)); CHECK (onsOf (h.r.all).size() > 20, "and they turn");
        h.block (4800, { { 0, InputEvent::noteOff, 0, 69 }, { 0, InputEvent::noteOff, 0, 81 }, { 0, InputEvent::noteOff, 0, 76 } }); CHECK (! h.e.rateNow (0).moves() && ! h.e.rateNow (1).moves(), "all let go: they stand still");
        h.playTo (13.0, fixed (256)); h.r.all.clear(); h.playTo (20.0, fixed (256)); CHECK (onsOf (h.r.all).empty(), "and nothing plays");
    }
    {   // a key never heard itself; held while Play is pressed; at a restart
        Host p; both (p); p.playing = false; p.block (64, { { 3, InputEvent::noteOn, 0, 64 } }); CHECK (p.r.all.empty(), "used keys are not heard, also when stopped");
        p.playing = true; p.playTo (0.1, fixed (64)); CHECK (p.e.rateNow (0).moves(), "a key held while Play is pressed counts");
        Host r; both (r); r.s.restart = restart1; r.playTo (4.2, fixed (64), { { 1.0, true, 60 }, { 2.0, true, 67 } }); CHECK (r.e.rateNow (0).moves() && ! (r.e.rateNow (0) == r.e.rateNow (1)), "keys still held go on after a restart");
        Host u; u.s.source[1] = sourceKeys; u.playTo (8.0, fixed (256)); CHECK (onsOf (u.r.all).size() > 40, "one input on Keys and no key: the other turns the rings by itself (%d)", (int) onsOf (u.r.all).size());
    }
    {   // a knob moved and moved back: the keys played before still count
        Host a, b; for (auto* h : { &a, &b }) { h->s.source[0] = sourceKeys; h->s.restart = restartOff; }
        const std::vector<KeyAt> k { { 1.2, true, 60 }, { 1.4, false, 60 }, { 3.2, true, 43 }, { 3.9, false, 43 }, { 5.0, true, 70 }, { 9.4, false, 70 } };
        a.playTo (6.2, fixed (64), k); b.playTo (4.0, fixed (64), k); b.s.down[0] = 2; b.s.clock[1] = clock16; b.playTo (6.2, fixed (64), k); b.s = a.s; a.playTo (12.0, fixed (64), k); b.playTo (12.0, fixed (64), k);
        CHECK (a.e.count() == b.e.count(), "a knob moved and moved back: the keys played before still count");
        Host c; both (c); c.block (512, { { 0, InputEvent::noteOn, 0, 50 }, { 9, InputEvent::noteOn, 0, 57 } }); c.playTo (2.0, fixed (128)); c.s.source[0] = c.s.source[1] = sourceClock; c.playTo (4.0, fixed (128)); both (c); c.playTo (6.0, fixed (128));
        c.block (64, { { 0, InputEvent::noteOff, 0, 50 }, { 0, InputEvent::noteOff, 0, 57 } }); c.stop(); CHECK (leftOn (c.r.all) == 0, "from Keys to clocks and back");
    }
}

static void testPassing()
{
    for (int source = 0; source < kNumSources; ++source) for (bool playing : { false, true })
    {
        Host h; h.s.source[0] = source; h.playing = playing; for (auto& o : h.s.on) o = false; h.block (512);
        h.r.all.clear();
        h.block (512, { { 1, InputEvent::other, 0, 0 }, { 5, InputEvent::noteOn, 2, 60 }, { 5, InputEvent::other, 0, 0 }, { 100, InputEvent::noteOff, 2, 60 }, { 511, InputEvent::other, 1, 0 } });
        std::vector<int> got; for (auto& e : h.r.all) if (e.kind == 'p') got.push_back (e.number);
        CHECK (got == (h.s.usesKeys() ? std::vector<int> { 0, 2, 4 } : std::vector<int> { 0, 1, 2, 3, 4 }), "source %d: what passes", source);
    }
    {   // a key on a ring's own note and channel: letting it go does not cut the ring's note
        Host v; v.s = clocks (clock4Bars, clock4Bars); v.block (512); const int p = v.e.soundingPitch (0); v.r.all.clear();
        v.block (512, { { 0, InputEvent::noteOn, 0, (std::uint8_t) p }, { 300, InputEvent::noteOff, 0, (std::uint8_t) p } }); int ends = 0; for (auto& e : v.r.all) ends += (e.kind == 'n' && e.value == 0) || (e.kind == 'p' && e.number == 1); CHECK (ends == 0 && p >= 0 && v.e.soundingPitch (0) == p, "the ring goes on");
        v.r.all.clear(); v.stop(); CHECK (leftOn (v.r.all) == 0 && v.r.all.size() == 4, "and ends its note itself");
    }
    Host h; h.block (256, { { 0, InputEvent::noteOn, 0, 60 } }); h.s.source[0] = sourceKeys; h.r.all.clear(); h.block (256, { { 9, InputEvent::noteOff, 0, 60 } });
    int passed = 0; for (auto& e : h.r.all) passed += e.kind == 'p'; CHECK (passed == 1, "a key that went on is also ended after the source changes");
}

// ------------------------------------------------------------------------------------------------ 7. presets

static void testPresets()
{
    std::set<std::vector<int>> tunes;
    for (int i = 0; i < presets::kNum; ++i)
    {
        Host h; h.s = presets::make (i); h.playTo (64.0 * 4.0, fixed (512));
        const auto on = onsOf (h.r.all);
        std::vector<int> perBar (64, 0), tune; std::set<int> different;
        for (auto& e : on) { ++perBar[(size_t) std::min (63LL, e.at / 96000)]; different.insert (e.number); if (tune.size() < 60) tune.push_back (e.number); }
        int empty = 0; for (int k = 0; k < 64; k += 2) empty += perBar[(size_t) k] + perBar[(size_t) k + 1] == 0;
        CHECK (empty == 0, "%s plays in every two bars (%d empty)", presets::kNames[i], empty);
        CHECK (different.size() >= 6, "%s: %d different notes", presets::kNames[i], (int) different.size());
        CHECK (tunes.insert (tune).second, "%s is its own", presets::kNames[i]);
        int lo = 127, hi = 0; for (auto& e : on) { lo = std::min (lo, e.number); hi = std::max (hi, e.number); }
        CHECK (lo >= 24 && hi <= 108, "%s stays on the keyboard (%d to %d)", presets::kNames[i], lo, hi);
        for (int r = 0; r < 4; ++r) CHECK (h.s.on[r] == ! onsOf (h.r.all, r + 1).empty(), "%s: ring %d plays if it is on", presets::kNames[i], r + 1);
        CHECK (on.size() < 64 * 50, "%s does not flood (%d a bar)", presets::kNames[i], (int) on.size() / 64);
        Settings mine; mine.scale = 12; mine.key = 7; mine.channel[3] = 12;
        const auto a = presets::apply (i, mine);
        CHECK (a.scale == 12 && a.key == 7 && a.channel[3] == 12 && a.clock[0] == presets::make (i).clock[0], "%s leaves Scale, Key and the channels alone", presets::kNames[i]);
        std::printf ("   %-14s %2d notes a bar (%d, %d, %d, %d), %d different\n", presets::kNames[i], (int) on.size() / 64, (int) onsOf (h.r.all, 1).size() / 64, (int) onsOf (h.r.all, 2).size() / 64, (int) onsOf (h.r.all, 3).size() / 64, (int) onsOf (h.r.all, 4).size() / 64, (int) different.size());
    }
    std::printf ("presets: %d, each plays in every two of 64 bars and is its own tune\n", presets::kNum);
}

// ------------------------------------------------------------------------------------------------ 8. rough treatment

static int sounding (const Engine& e) { int n = 0; for (int i = 0; i < kRings; ++i) n += e.soundingLight (i) >= 0; return n; }
static void testFuzz()
{
    std::mt19937 g (77);
    long long events = 0, notes = 0, left = 0;
    for (int round = 0; round < 300; ++round)
    {
        Host h; h.s = randomSettings (g); h.ppq = (double) (g() % 64) - 8.0;
        std::map<std::pair<int, int>, int> rx;                                  // what a synth has on: per channel and note
        std::map<std::pair<int, int>, bool> player;                             // keys down
        std::vector<InputEvent> ev;
        auto feed = [&]
        {
            for (const auto& e : h.r.all)
            {
                if (e.kind == 'n') { rx[{ e.channel, e.number }] = e.value > 0; ++notes; }
                if (e.kind == 'p')
                {
                    const auto& i = ev[(size_t) e.number];
                    if (i.type == InputEvent::noteOn) rx[{ i.channel + 1, i.note }] = 1;
                    if (i.type == InputEvent::noteOff) rx[{ i.channel + 1, i.note }] = 0;
                    if (i.type == InputEvent::allNotesOff) for (auto& k : rx) if (k.first.first == i.channel + 1) k.second = 0;
                }
            }
            h.r.all.clear();
        };
        for (int b = 0; b < 400; ++b)
        {
            const int n = (int) (g() % 10 == 0 ? g() % 3 : 1 + g() % 1500);
            ev.clear();
            std::vector<int> places;
            for (int k = (int) (g() % 4); k > 0 && n > 0; --k) places.push_back ((int) (g() % (unsigned) n));
            std::sort (places.begin(), places.end());
            for (int place : places)
            {
                const int ch = (int) (g() % 2), note = 40 + (int) (g() % 40); const bool down = player[{ ch, note }];
                InputEvent e { place, down ? InputEvent::noteOff : InputEvent::noteOn, (std::uint8_t) ch, (std::uint8_t) note };
                if (g() % 40 == 0) { e.type = InputEvent::allNotesOff; for (auto& p : player) if (p.first.first == ch) p.second = false; } else player[{ ch, note }] = ! down;
                ev.push_back (e); ++events;
            }
            if (g() % 12 == 0) { const auto keep = h.s; h.s = randomSettings (g); if (g() % 2) { h.s.source[0] = keep.source[0]; h.s.source[1] = keep.source[1]; } }                    // often two voices on one channel
            if (g() % 30 == 0) h.playing = ! h.playing;
            if (g() % 40 == 0) h.ppq = (double) (g() % 64000) / 1000.0;
            if (g() % 50 == 0) { h.looping = ! h.looping; h.loopStart = std::floor (h.ppq); h.loopEnd = h.loopStart + (g() % 3 == 0 ? 0.05 : 2.0); }
            if (g() % 60 == 0) h.e.requestReset();
            if (g() % 70 == 0) h.e.prepare (h.sr);
            if (g() % 40 == 0) { h.r.lastOffset = 0; h.e.bypass (ev.data(), (int) ev.size(), h.r); feed(); CHECK (sounding (h.e) == 0, "bypass ends every ring"); }
            else { h.block (n, ev); feed(); }
        }
        // Let every key go, stop: nothing may be left on.
        ev.clear();
        for (auto& p : player) if (p.second) ev.push_back ({ 0, InputEvent::noteOff, (std::uint8_t) p.first.first, (std::uint8_t) p.first.second });
        h.playing = false; h.block (64, ev); feed();
        int stuck = 0; for (auto& k : rx) stuck += k.second;
        left += stuck;
        CHECK (stuck == 0 && sounding (h.e) == 0, "round %d: %d notes left on", round, stuck);
        CHECK (h.r.badOffset == 0 && h.r.badOrder == 0, "round %d: every message inside its block, in order", round);
    }
    std::printf ("stuck-note fuzz: 300 sessions, %lld keys, %lld note messages, %lld left on\n", events, notes, left);
}

// ------------------------------------------------------------------------------------------------ 9. the load

static void testCpu()
{
    using clk = std::chrono::steady_clock;
    double worst = 0.0;
    const char* names[] = { "defaults, 256-sample blocks", "2000 Hz twice, 240 bpm, 64-sample blocks", "keys in every block, 64-sample blocks", "a knob automated all the time, no restart, bar 2000, 64-sample blocks", "a key on every 1/32 note while the tempo moves, 128-sample blocks" };
    for (int kind = 0; kind < 5; ++kind)
    {
        Host h;
        if (kind == 1) { h.s.source[0] = h.s.source[1] = sourceFree; h.s.free[0] = h.s.free[1] = kFreeSteps - 1; h.s.fine[1] = -37; h.bpm = 240.0; h.s.restart = restartOff; }
        if (kind == 2 || kind == 4) { h.s.source[0] = h.s.source[1] = sourceKeys; h.s.down[0] = h.s.down[1] = 5; h.s.restart = restart32; }
        if (kind == 3) { h.s = clocks (clock16, clock16D); h.s.restart = restartOff; h.ppq = 8000.0; }
        const std::vector<InputEvent> ev { { 0, InputEvent::noteOn, 0, 60 }, { 20, InputEvent::noteOff, 0, 60 } };
        const int n = kind == 0 ? 256 : (kind == 4 ? 128 : 64);
        const double seconds = 60.0;
        const auto t0 = clk::now();
        for (long long i = 0; i < (long long) (seconds * h.sr / n); ++i) { if (kind == 3) h.s.fine[0] = (int) (i % 1001); if (kind == 4) h.bpm = 100.0 + (double) (i % 4000) / 100.0; h.block (n, kind == 2 || (kind == 4 && i % 24 == 0) ? ev : std::vector<InputEvent> {}); if (h.r.all.size() > 50000) h.r.all.clear(); }
        const double load = 100.0 * std::chrono::duration<double> (clk::now() - t0).count() / seconds;
        std::printf ("CPU: %s: %.4f %% of one core\n", names[kind], load);
        worst = std::max (worst, load);
    }
    CHECK (worst < 0.5, "the engine stays under 0.5 %% of one core (%.4f)", worst);
}

int main()
{
    testCircuit();
    testMenus();
    testBehaviour();
    testFingerprint();
    testSamePlace();
    testCycleAndJumps();
    testTempoAndBars();
    testNotes();
    testKeys();
    testPassing();
    testPresets();
    testFuzz();
    testCpu();
    std::printf ("engine tests: %lld checks, %lld failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

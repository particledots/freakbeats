// The Freaks Beat engine: the host's song position and incoming MIDI in, notes out. Plain C++17, no JUCE, no memory allocation
// while it runs. The counter and the rings are in Circuit.h; the handling of the song position and the notes is adapted from
// Quids Axonanon 0.1.0.
//
// Rules (also in the README):
//   - Time is counted in ticks, 960,000 to a quarter note, from bar 1.
//   - The song is cut into stretches by Restart. A stretch begins at count 0 with both inputs at the start of a wave. The count
//     at any place is the edges of IN 1 less the edges of IN 2 since then: a formula, not a history. So any start, jump, cycle or
//     changed setting lands on the same notes.
//   - A gate that opens strikes its note. A ring strikes at most once in each window (Fastest, counted from the restart). A light
//     that comes on too early is struck at the next window if it is still lit.
//   - An input whose edges are closer together than a window is too fast to follow. The rings are then looked at once per window.
//   - What a ring still remembers from earlier windows is dropped every 32 windows, so nothing has to be worked out from further
//     back than that.
//   - Keys: IN 1 takes the lowest key held, IN 2 the highest. A new key starts a new wave; with no key the input stands still.
//   - The host may round a key a sample either way. A key belongs to the nearest 1/960 of a quarter note, and everything is heard
//     1/960 (half a millisecond at 120 bpm) after its place.
//   - Every note-on is remembered with its channel and pitch and ended from that record, so changing a control can never
//     leave a note on.

#pragma once

#include "freaks/Circuit.h"

#include <array>
#include <cstdint>

namespace freaks
{
    inline constexpr Tick kTicksPerQuarter = 960000;

    // ---- the menus -------------------------------------------------------------------------------------------------
    enum Source { sourceClock, sourceFree, sourceKeys, kNumSources };
    enum Clock { clock4Bars, clock2Bars, clockBar, clock2D, clock2, clock2T, clock4D, clock4, clock4T, clock8D, clock8, clock8T, clock16D, clock16, clock16T,
                 clock32, clock32T, kNumClocks };
    enum Restart { restartOff, restart1, restart2, restart4, restart8, restart16, restart32, kNumRestarts };
    enum Fastest { fastest4, fastest8, fastest8T, fastest16, fastest16T, fastest32, kNumFastest };
    enum Length { lengthGate, length64, length32, length16, length8, length4, length2, lengthNext, kNumLengths };

    Tick clockTicks (int clock, Tick barTicks);          // one whole cycle
    Tick restartTicks (int restart, Tick barTicks);      // 0 = Off
    Tick fastestTicks (int fastest);
    Tick lengthTicks (int length);                       // 0 = as the gate, or until the next

    // The free rate: 0.05 to 2000 Hz in steps of three digits (0.0500, 0.0501 ... 9.99, 10.0 ... 999, 1000, 1010 ... 2000), so
    // that every step is a whole number of 0.1 mHz.
    inline constexpr int kFreeSteps = 4201;
    Tick freeTenthMilliHz (int step);
    int freeStepFor (double hz);

    inline constexpr int kMaxFine = 1000;                // hundredths of a percent, both ways
    inline constexpr int kMaxDown = 8;                   // octaves
    inline constexpr int kMaxLate = 99;                  // % of a cycle
    inline constexpr int kGatePlaces = 49;               // a gate's note: 1 = the lowest allowed note, 2 = the next ...

    struct Settings
    {
        int source[2] = { sourceClock, sourceClock };
        int clock[2] = { clock8, clock8T };
        int fine[2] = { 0, 0 };
        int free[2] = { 2100, 2050 };                    // 8.00 and 7.50 Hz
        int down[2] = { 5, 5 };
        int late = 0;                                    // IN 2 only
        int restart = restart8, fastest = fastest32, length = lengthGate;
        int scale = 5, key = 0, lowest = 36, range = 4;  // Aeolian on C, from C1, octaves
        bool on[kRings] = { true, true, true, true };
        int octave[kRings] = { 0, 0, 0, 0 };
        int velocity[kRings] = { 100, 96, 78, 84 };
        int channel[kRings] = { 1, 2, 3, 4 };
        int gate[kGates] = { 8, 10, 12, 15,   1, 5, 3, 6,   15, 13, 19, 17,   15, 16, 17, 19 };       // by ring, then by light

        bool usesKeys() const { return source[0] == sourceKeys || source[1] == sourceKeys; }
    };

    unsigned allowedNotes (int scale);                   // the semitones above the Key, one bit each
    // The note of a gate: that many allowed notes up from Lowest, folded down by octaves if it leaves the Range, then the ring's octave.
    int gatePitch (int ring, int light, const Settings&);

    // What the host says at the start of an audio block.
    struct Block
    {
        bool playing = false, havePosition = false, looping = false;
        double ppq = 0.0;                                // quarter notes; bar 1 beat 1 = 0
        double bpm = 120.0, sampleRate = 48000.0;
        double loopStart = 0.0, loopEnd = 0.0;
        int beats = 4, beatUnit = 4;                     // the time signature
        int numSamples = 0;
    };

    // One incoming MIDI message, in time order. Everything that is not a note is "other".
    struct InputEvent
    {
        enum Type : std::uint8_t { noteOn, noteOff, allNotesOff, other };
        int offset = 0;
        Type type = other;
        std::uint8_t channel = 0;                        // 0..15
        std::uint8_t note = 0;
    };

    // Everything that goes out, in time order.
    struct Sink
    {
        virtual ~Sink() = default;
        virtual void note (int sampleOffset, int channel /*1..16*/, int number, int velocity /*0 = off*/) = 0;
        virtual void pass (int eventIndex) = 0;          // the incoming message goes on unchanged
    };

    inline constexpr double kJumpTolerance = 0.02;       // quarter notes: a bigger surprise in the position is a jump
    inline constexpr Tick   kSettle        = 1000;       // ticks; see the rules above
    inline constexpr Tick   kKeyGrid       = 1000;
    inline constexpr Tick   kStartRoom     = 1920;       // a strike this far behind the start position still plays
    inline constexpr Tick   kChaseRoom     = 9600;       // starting this close before something happens: wait for it
    inline constexpr Tick   kWindowsPerRun = 32;
    inline constexpr Tick   kShortest      = kTicksPerQuarter / 32;     // a note as long as its gate lasts at least 1/128 note

    Tick barTicksFor (int beats, int beatUnit);

    class Engine
    {
    public:
        Engine() = default;
        void prepare (double sampleRate);                // the next block ends every note and starts afresh

        void process (const Settings&, const Block&, const InputEvent* events, int numEvents, Sink&);
        // Bypassed: ends every note; messages pass untouched. Afterwards it starts afresh from the song position.
        void bypass (const InputEvent* events, int numEvents, Sink&);
        void requestReset() { resetPending = true; }

        // For the panel and the tests.
        bool running() const { return isRunning; }
        int count() const { return shownCount; }         // the count now (at the end of the last block), 0..15
        int soundingLight (int ring) const { return voices[(std::size_t) ring].on ? voices[(std::size_t) ring].light : -1; }
        int soundingPitch (int ring) const { return voices[(std::size_t) ring].on ? voices[(std::size_t) ring].pitch : -1; }
        Rate rateNow (int input) const { return rateAt (input, shownTick); }
        Tick stretchStart() const { return curStretch.start; }
        Tick stretchLength() const { return curStretch.length; }
        Tick tickNow() const { return shownTick; }
        bool tooFastToFollow() const { return sampledAt (shownTick); }

        // The count at a place with no keys, for the tests.
        static int countAt (const Settings&, Tick barTicks, double bpm, Tick at);

    private:
        struct Stretch { Tick start = 0, length = 0; };  // length 0 = no end
        struct Plan                                      // everything the rings depend on; a change works them out again
        {
            Tick bar = 4 * kTicksPerQuarter, restart = 0, window = kTicksPerQuarter / 8;
            int length = lengthGate;
            bool keys[2] = { false, false };
            Rate rate[2];                                // clock and free
            Tick late = 0;                               // ticks
            Tick milliBpm = 120000;                      // 0 when nothing depends on it
            int down[2] = { 0, 0 };
            bool operator== (const Plan& o) const
            {
                return bar == o.bar && restart == o.restart && window == o.window && length == o.length && keys[0] == o.keys[0] && keys[1] == o.keys[1]
                    && rate[0] == o.rate[0] && rate[1] == o.rate[1] && late == o.late && milliBpm == o.milliBpm && down[0] == o.down[0] && down[1] == o.down[1];
            }
        };
        struct Wave { Tick at; int note; Tick base; };   // from `at` on this key (-1: none); base: the edges up to and with `at`
        struct Ring { int lit = -1; bool struck = true; Tick used = -1; };
        struct Voice { bool on = false; int channel = 1, pitch = 0, light = 0; double off = -1.0, from = 0.0; };      // off < 0: until something else ends it
        struct Segment { double from, to, qps; int offset, last; };
        struct Seen { unsigned closed = 0, strikes = 0; };                  // one bit per ring

        static Plan planFor (const Settings&, Tick bar, double bpm);
        static Stretch stretchAt (const Plan&, Tick t);
        static double heard (Tick at) { return (double) (at + kSettle) / (double) kTicksPerQuarter; }
        static Rate keyRate (const Plan&, int input, int note);

        // the inputs
        int waveAt (int input, Tick t) const;                               // index into waves, -1 = before the first
        Rate rateAt (int input, Tick t) const;
        static Tick edgesOf (const Plan&, int input, Tick t);
        Tick edgesAt (int input, Tick t) const;
        Tick nextChange (int input, Tick t) const;                          // the first tick after t at which it does anything
        bool sampledAt (Tick t) const;
        int countOf (Tick t) const { return (int) ((edgesAt (0, t) - edgesAt (1, t)) & 15); }

        // the rings
        void beginRun (Tick t);
        Seen visit (Tick t);
        Tick nextVisit (Tick after) const;
        void workOut (Tick upTo);                                           // the rings as they are at this tick

        // the keys
        void setHeld (int note, bool down);
        void keysNow (Tick at);                                             // what is held counts from this tick
        void addWave (int input, Tick at, int note);
        void rebuildWaves();
        void keysAtRestart (Tick start);
        void forgetKeys();                                                  // everything: stop, a jump, All Notes Off
        void clearWaves() { numWaves[0] = numWaves[1] = 0; }

        // the notes
        static int offsetOf (double q, const Segment&);
        void startVoice (int ring, double q, int offset, const Settings&, Sink&);
        void endVoice (int ring, int offset, Sink&);
        void endAll (int offset, Sink&);

        void playVisit (const Settings&, Tick at, int offset, Sink&);
        void catchUp (double q);
        void settle (const Settings&, double q, bool recount);                            // after a changed setting
        void jumpTo (const Settings&, double q, const Segment&, Sink&);
        void render (const Settings&, const Segment&, const InputEvent*, int numEvents, int upTo, Sink&);
        void takeEvent (const InputEvent&, int index, double q, bool useKeys, bool running, Sink&);

        Plan plan;
        Stretch curStretch;
        std::array<Ring, kRings> rings {};
        bool ringsValid = false;
        Tick lastTick = 0, shownTick = 0;
        int shownCount = 0;

        std::array<Voice, kRings> voices {};
        std::uint8_t voiceCount[17][128] {};             // our notes on, per channel (1..16) and pitch
        bool passedOn[16][128] {};                       // keys passed on and still down

        static constexpr int kMaxWaves = 512;
        std::array<Wave, kMaxWaves> waves[2] {};
        int numWaves[2] = { 0, 0 };
        bool held[128] {};

        bool isRunning = false, resetPending = true;
        double expected = 0.0, overshoot = -1.0, previousQps = 0.0;
        int previousSamples = 0, eventIndex = 0;
    };
}

#include "freaks/Engine.h"
#include "freaks/Scales.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace freaks
{
    namespace
    {
        constexpr Tick kQ = kTicksPerQuarter;
        constexpr Tick kNever = INT64_MAX;
        int between (int lo, int v, int hi) { return std::min (hi, std::max (lo, v)); }

        // The frequencies of C8 to B8 (MIDI 120 to 131) in millionths of a hertz; every other octave is exactly halves of them.
        constexpr Tick kTop[12] = { 8372018090, 8869844191, 9397272573, 9956063479, 10548081821, 11175303406, 11839821527, 12543853951,
                                    13289750323, 14080000000, 14917240370, 15804265640 };
    }

    // ------------------------------------------------------------------------------------------------ the menus

    Tick barTicksFor (int beats, int beatUnit) { return std::max ((Tick) 15000, kQ * 4 * between (1, beats, 99) / between (1, beatUnit, 64)); }

    Tick clockTicks (int clock, Tick bar)
    {
        switch (clock)
        {
            case clock4Bars: return 4 * bar;
            case clock2Bars: return 2 * bar;
            case clockBar:   return bar;
            case clock2D:    return kQ * 3;
            case clock2:     return kQ * 2;
            case clock2T:    return kQ * 4 / 3;
            case clock4D:    return kQ * 3 / 2;
            case clock4:     return kQ;
            case clock4T:    return kQ * 2 / 3;
            case clock8D:    return kQ * 3 / 4;
            case clock8:     return kQ / 2;
            case clock8T:    return kQ / 3;
            case clock16D:   return kQ * 3 / 8;
            case clock16:    return kQ / 4;
            case clock16T:   return kQ / 6;
            case clock32:    return kQ / 8;
            case clock32T:   return kQ / 12;
            default:         return kQ / 2;
        }
    }

    Tick restartTicks (int restart, Tick bar) { return restart <= restartOff || restart >= kNumRestarts ? 0 : bar << (restart - restart1); }

    Tick fastestTicks (int f)
    {
        constexpr Tick t[kNumFastest] = { kQ, kQ / 2, kQ / 3, kQ / 4, kQ / 6, kQ / 8 };
        return t[between (0, f, kNumFastest - 1)];
    }

    Tick lengthTicks (int l)
    {
        constexpr Tick t[kNumLengths] = { 0, kQ / 16, kQ / 8, kQ / 4, kQ / 2, kQ, kQ * 2, 0 };
        return t[between (0, l, kNumLengths - 1)];
    }

    Tick freeTenthMilliHz (int step)
    {
        step = between (0, step, kFreeSteps - 1);
        if (step < 500) return 500 + step;                     // 0.0500 to 0.0999 Hz
        step -= 500;
        Tick unit = 10;                                        // 0.100 to 0.999 Hz, and so on
        for (int i = step / 900; i > 0; --i) unit *= 10;
        return (100 + step % 900) * unit;
    }

    int freeStepFor (double hz)
    {
        const double want = hz * 10000.0;
        int lo = 0, hi = kFreeSteps - 1;
        while (lo < hi) { const int mid = (lo + hi) / 2; if ((double) freeTenthMilliHz (mid) < want - 1.0e-6) lo = mid + 1; else hi = mid; }
        return lo > 0 && want - (double) freeTenthMilliHz (lo - 1) < (double) freeTenthMilliHz (lo) - want ? lo - 1 : lo;
    }

    // ------------------------------------------------------------------------------------------------ which notes

    unsigned allowedNotes (int scale)
    {
        const auto& s = scales::kScales[between (0, scale, scales::kNumScales - 1)];
        unsigned bits = 0;
        for (int i = 0; i < s.count; ++i) bits |= 1u << s.notes[(std::size_t) i];
        return bits;
    }

    int gatePitch (int ring, int light, const Settings& s)
    {
        const unsigned allowed = allowedNotes (s.scale);
        const int from = between (0, s.lowest, 127), to = std::min (127, from + 12 * between (1, s.range, 10));
        int perOctave = 0, notes[128], n = 0;
        for (int i = 0; i < 12; ++i) perOctave += (int) ((allowed >> i) & 1u);
        for (int p = from; p <= to; ++p) if (((allowed >> ((p - s.key + 120) % 12)) & 1u) != 0) notes[n++] = p;
        if (n == 0) return from;                               // cannot happen: every octave holds a note of every scale
        int i = between (1, s.gate[ring * kLights + light], kGatePlaces) - 1;
        while (i >= n) i -= perOctave;
        int p = notes[std::max (0, i)] + 12 * s.octave[ring];
        while (p < 0) p += 12;
        while (p > 127) p -= 12;
        return p;
    }

    // ------------------------------------------------------------------------------------------------ the plan

    Engine::Plan Engine::planFor (const Settings& s, Tick bar, double bpm)
    {
        Plan p;
        p.bar = bar;
        p.restart = restartTicks (s.restart, bar);
        p.window = fastestTicks (s.fastest);
        p.length = s.length;
        const Tick b = std::max ((Tick) 1000, (Tick) std::llround (bpm * 1000.0));
        bool needsTempo = false;
        for (int i = 0; i < 2; ++i)
        {
            const Tick fine = 10000 + between (-kMaxFine, s.fine[i], kMaxFine);
            p.keys[i] = s.source[i] == sourceKeys;
            p.down[i] = p.keys[i] ? between (0, s.down[i], kMaxDown) : 0;
            // edges per tick: two a cycle
            if (s.source[i] == sourceClock) p.rate[i] = { 2 * fine, clockTicks (s.clock[i], bar) * 10000 };
            if (s.source[i] == sourceFree)  p.rate[i] = { freeTenthMilliHz (s.free[i]) * fine, b * 80000 * 10000 };
            needsTempo = needsTempo || s.source[i] != sourceClock;
        }
        p.milliBpm = needsTempo ? b : 0;
        if (! p.keys[1] && s.late > 0) p.late = (Tick) ((Big) 2 * p.rate[1].den * between (0, s.late, kMaxLate) / ((Big) 100 * p.rate[1].num));
        return p;
    }

    Rate Engine::keyRate (const Plan& p, int input, int note)
    {
        if (note < 0 || p.milliBpm <= 0) return {};
        const int octave = note / 12;                          // 10 = C8 and up
        return { kTop[note % 12], (p.milliBpm * 8000000) << (10 - octave + p.down[input]) };
    }

    Engine::Stretch Engine::stretchAt (const Plan& p, Tick t)
    {
        if (p.restart > 0) return { floorDiv (t, p.restart) * p.restart, p.restart };
        if (t >= 0) return { 0, 0 };
        const Tick before = 32 * p.bar;                        // Off: before bar 1 (a count-in) in stretches of 32 bars
        return { floorDiv (t, before) * before, before };
    }

    // ------------------------------------------------------------------------------------------------ the two inputs

    int Engine::waveAt (int input, Tick t) const
    {
        const auto begin = waves[input].begin(), end = begin + numWaves[input];
        if (begin == end || (end - 1)->at <= t) return numWaves[input] - 1;                       // nearly always
        return (int) (std::upper_bound (begin, end, t, [] (Tick v, const Wave& w) { return v < w.at; }) - begin) - 1;
    }

    Rate Engine::rateAt (int input, Tick t) const
    {
        if (! plan.keys[input]) return plan.rate[input];
        const int i = waveAt (input, t);
        return i < 0 ? Rate {} : keyRate (plan, input, waves[input][(std::size_t) i].note);
    }

    // A clock's or free rate's edges up to and with this place in the stretch. The first one is at its very start.
    Tick Engine::edgesOf (const Plan& p, int input, Tick t)
    {
        const Tick from = input == 1 ? p.late : 0;
        return t < from ? 0 : 1 + p.rate[input].edgesIn (t - from);
    }

    Tick Engine::edgesAt (int input, Tick t) const
    {
        if (plan.keys[input])
        {
            const int i = waveAt (input, t);
            if (i < 0) return 0;
            const auto& w = waves[input][(std::size_t) i];
            return w.base + keyRate (plan, input, w.note).edgesIn (t - w.at);
        }
        return edgesOf (plan, input, t - curStretch.start);
    }

    Tick Engine::nextChange (int input, Tick t) const
    {
        Tick from = curStretch.start + (input == 1 ? plan.late : 0), best = kNever;
        Rate r = plan.rate[input];
        if (plan.keys[input])
        {
            const int i = waveAt (input, t);
            if (i + 1 < numWaves[input]) best = waves[input][(std::size_t) i + 1].at;
            if (i < 0) return best;
            from = waves[input][(std::size_t) i].at;
            r = keyRate (plan, input, waves[input][(std::size_t) i].note);
        }
        else if (t < from) return from;
        return r.moves() ? std::min (best, from + r.timeOf (r.edgesIn (t - from) + 1)) : best;
    }

    bool Engine::sampledAt (Tick t) const { return rateAt (0, t).fasterThan (plan.window) || rateAt (1, t).fasterThan (plan.window); }

    int Engine::countAt (const Settings& s, Tick bar, double bpm, Tick at)
    {
        const Plan p = planFor (s, bar, bpm);
        const Tick t = at - stretchAt (p, at).start;
        return (int) (((p.keys[0] ? 0 : edgesOf (p, 0, t)) - (p.keys[1] ? 0 : edgesOf (p, 1, t))) & 15);
    }

    // ------------------------------------------------------------------------------------------------ the rings

    // Every 32 windows, and when the rings are worked out afresh: what they show just before this tick.
    void Engine::beginRun (Tick t)
    {
        const bool first = t <= curStretch.start;
        const int c = first ? 0 : countOf (sampledAt (t - 1) ? t - plan.window : t - 1);
        for (int r = 0; r < kRings; ++r) rings[(std::size_t) r] = { first ? -1 : lightAt (r, c), true, -1 };
    }

    Engine::Seen Engine::visit (Tick t)
    {
        const Tick rel = t - curStretch.start, w = rel / plan.window;
        if (rel % (plan.window * kWindowsPerRun) == 0) beginRun (t);
        Seen seen;
        if (sampledAt (t) && rel % plan.window != 0) return seen;             // too fast to follow: only at the windows
        const int c = countOf (t);
        for (int r = 0; r < kRings; ++r)
        {
            auto& ring = rings[(std::size_t) r];
            const int now = lightAt (r, c);
            if (now != ring.lit)
            {
                ring.lit = now;
                ring.struck = now < 0;
                seen.closed |= 1u << r;
            }
            if (! ring.struck && ring.used != w)
            {
                ring.struck = true;
                ring.used = w;
                seen.strikes |= 1u << r;
            }
        }
        return seen;
    }

    // The first tick after this one at which a ring could change, inside the stretch or at its end.
    Tick Engine::nextVisit (Tick after) const
    {
        const Tick rel = after - curStretch.start, run = plan.window * kWindowsPerRun;
        Tick next = curStretch.start + (floorDiv (rel, run) + 1) * run;
        if (curStretch.length > 0) next = std::min (next, curStretch.start + curStretch.length);
        bool window = sampledAt (after);
        for (const auto& r : rings) window = window || ! r.struck;
        if (window) next = std::min (next, curStretch.start + (floorDiv (rel, plan.window) + 1) * plan.window);
        if (! sampledAt (after)) return std::min (next, std::min (nextChange (0, after), nextChange (1, after)));
        for (int i = 0; i < 2; ++i)                                           // a key can end the hurry
            if (plan.keys[i]) { const int w = waveAt (i, after) + 1; if (w < numWaves[i]) next = std::min (next, waves[i][(std::size_t) w].at); }
        return next;
    }

    void Engine::workOut (Tick upTo)
    {
        curStretch = stretchAt (plan, upTo);
        const Tick run = plan.window * kWindowsPerRun;
        for (Tick t = curStretch.start + (upTo - curStretch.start) / run * run; t <= upTo; t = nextVisit (t)) visit (t);
        ringsValid = true;
    }

    // ------------------------------------------------------------------------------------------------ keys

    void Engine::setHeld (int note, bool down) { held[note & 127] = down; }

    void Engine::addWave (int input, Tick at, int note)
    {
        auto& w = waves[input];
        int& n = numWaves[input];
        while (n > 0 && w[(std::size_t) n - 1].at >= at) --n;                 // the same moment: only the last word counts
        if ((n > 0 ? w[(std::size_t) n - 1].note : -1) == note) return;       // still the same key: its wave goes on
        if (n == kMaxWaves)                                                   // full: the older half goes, all at once
        {
            std::copy (w.begin() + n / 2, w.end(), w.begin());
            n -= n / 2;
        }
        Tick edges = 0;
        if (n > 0) { const auto& p = w[(std::size_t) n - 1]; edges = p.base + keyRate (plan, input, p.note).edgesIn (std::max ((Tick) 0, at - 1 - p.at)); }
        // The wave starts high; an input without a key ends low.
        const bool high = (edges & 1) != 0;
        w[(std::size_t) n++] = { at, note, edges + (high != (note >= 0) ? 1 : 0) };
    }

    void Engine::keysNow (Tick at)
    {
        int lo = -1, hi = -1;
        for (int i = 0; i < 128; ++i) if (held[i]) { if (lo < 0) lo = i; hi = i; }
        addWave (0, at, lo);
        addWave (1, at, hi);
    }

    void Engine::rebuildWaves()                                               // the rates have changed: count the edges again
    {
        for (int i = 0; i < 2; ++i)
        {
            const int n = numWaves[i];
            numWaves[i] = 0;
            for (int k = 0; k < n; ++k) { const auto w = waves[i][(std::size_t) k]; addWave (i, w.at, w.note); }
        }
    }

    void Engine::keysAtRestart (Tick start)                                   // a key still held begins again with the stretch
    {
        for (int i = 0; i < 2; ++i)
        {
            const int at = waveAt (i, start), n = numWaves[i];
            const int note = at < 0 ? -1 : waves[i][(std::size_t) at].note;
            numWaves[i] = 0;
            addWave (i, start, note);
            for (int k = at + 1; k < n; ++k) { const auto w = waves[i][(std::size_t) k]; addWave (i, w.at, w.note); }
        }
    }

    void Engine::forgetKeys() { clearWaves(); for (auto& h : held) h = false; }

    // ------------------------------------------------------------------------------------------------ notes

    int Engine::offsetOf (double q, const Segment& g)
    {
        const double o = (double) g.offset + (q - g.from) / g.qps;
        if (! (o > (double) g.offset)) return std::min (g.offset, g.last);
        if (o >= (double) g.last) return g.last;
        return std::min (g.last, (int) std::lround (o));
    }

    void Engine::startVoice (int ring, double q, int offset, const Settings& s, Sink& out)
    {
        endVoice (ring, offset, out);
        const int light = rings[(std::size_t) ring].lit;
        if (! s.on[ring] || light < 0) return;
        const int channel = between (1, s.channel[ring], 16), pitch = gatePitch (ring, light, s);
        auto& count = voiceCount[channel][pitch];
        if (count > 0) out.note (offset, channel, pitch, 0);          // two rings on one note: strike it again
        ++count;
        const Tick length = lengthTicks (s.length);
        voices[(std::size_t) ring] = { true, channel, pitch, light, length > 0 ? q + (double) length / (double) kQ : -1.0, q };
        out.note (offset, channel, pitch, between (1, s.velocity[ring], 127));
    }

    void Engine::endVoice (int ring, int offset, Sink& out)
    {
        auto& v = voices[(std::size_t) ring];
        if (! v.on) return;
        v.on = false;
        auto& count = voiceCount[v.channel][v.pitch];
        if (count > 0) --count;
        // Still wanted by another ring, or by a key passed on and held: its own end will come.
        if (count == 0 && ! passedOn[v.channel - 1][v.pitch]) out.note (offset, v.channel, v.pitch, 0);
    }

    void Engine::endAll (int offset, Sink& out) { for (int i = 0; i < kRings; ++i) endVoice (i, offset, out); }

    // ------------------------------------------------------------------------------------------------ playing

    void Engine::playVisit (const Settings& s, Tick at, int offset, Sink& out)
    {
        const Stretch st = stretchAt (plan, at);
        if (st.start != curStretch.start || at == st.start)                   // a restart
        {
            endAll (offset, out);
            keysAtRestart (st.start);
        }
        curStretch = st;
        const Seen seen = visit (at);
        for (int r = 0; r < kRings; ++r)                                      // every end before every new note
        {
            auto& v = voices[(std::size_t) r];
            const double least = v.from + (double) kShortest / (double) kQ;
            if (((seen.strikes >> r) & 1u) != 0) endVoice (r, offset, out);
            else if (((seen.closed >> r) & 1u) != 0 && s.length == lengthGate && v.on)
            {
                if (heard (at) >= least) endVoice (r, offset, out);
                else v.off = least;                                           // a gate too short to hear
            }
        }
        for (int r = 0; r < kRings; ++r)
            if (((seen.strikes >> r) & 1u) != 0) startVoice (r, heard (at), offset, s, out);
        lastTick = at;
    }

    // The rings as they are at this place, worked out afresh. What the old settings had left for later is not made up for.
    void Engine::catchUp (double q)
    {
        lastTick = std::max (lastTick, (Tick) std::floor (q * (double) kQ) - kSettle - 1);
        workOut (lastTick);
    }

    // A setting has changed. The rings are worked out with the new ones; a sounding note keeps its pitch and ends when its light
    // does, or after its length.
    void Engine::settle (const Settings& s, double q, bool recount)
    {
        if (recount) rebuildWaves();
        catchUp (q);
        for (int r = 0; r < kRings; ++r)
        {
            auto& v = voices[(std::size_t) r];
            if (! v.on) continue;
            const Tick length = lengthTicks (s.length);
            if (s.length == lengthGate) { v.off = -1.0; if (rings[(std::size_t) r].lit != v.light) v.off = std::max (q, v.from + (double) kShortest / (double) kQ); }
            else if (length > 0) { if (v.off < 0.0) v.off = q + (double) length / (double) kQ; }
            else v.off = -1.0;
        }
    }

    // Start, a jump, or the cycle coming round: the rings at this place. A note that would be sounding here starts now, unless
    // something is about to happen anyway.
    void Engine::jumpTo (const Settings& s, double q, const Segment& g, Sink& out)
    {
        const Tick t = (Tick) std::ceil (q * (double) kQ) - kSettle;
        lastTick = t - kStartRoom - 1;
        workOut (lastTick);
        if (lengthTicks (s.length) > 0) return;
        const Tick next = nextVisit (lastTick);
        unsigned soon = 0;                                                    // the rings about to change by themselves
        if (next - t < kChaseRoom)
        {
            if (curStretch.length > 0 && next >= curStretch.start + curStretch.length) return;
            const auto keep = rings;
            const Seen seen = visit (next);
            soon = seen.closed | seen.strikes;
            rings = keep;
        }
        for (int r = 0; r < kRings; ++r)
            if (((soon >> r) & 1u) == 0 && rings[(std::size_t) r].lit >= 0 && rings[(std::size_t) r].struck) startVoice (r, q, offsetOf (q, g), s, out);
    }

    // ------------------------------------------------------------------------------------------------ incoming messages

    // useKeys: an input takes the keys, so they are not heard themselves.
    void Engine::takeEvent (const InputEvent& e, int index, double q, bool useKeys, bool running, Sink& out)
    {
        const int ch = e.channel & 15, note = e.note & 127;
        const auto count = [&]
        {
            if (running) keysNow (std::max (lastTick + 1, (Tick) std::llround (q * (double) kQ / (double) kKeyGrid) * kKeyGrid));
        };
        switch (e.type)
        {
            case InputEvent::noteOn:
                if (useKeys)
                {
                    setHeld (note, true);
                    count();
                    return;
                }
                passedOn[ch][note] = true;
                break;
            case InputEvent::noteOff:
                if (held[note]) { setHeld (note, false); count(); }
                if (! passedOn[ch][note] && useKeys) return;
                passedOn[ch][note] = false;                                   // its note-on went on, so does this,
                if (voiceCount[ch + 1][note] > 0) return;                     // unless a ring plays the same note: that one ends it
                break;
            case InputEvent::allNotesOff:
                endAll (e.offset, out);                                       // they sound again when each ring's next light comes on
                forgetKeys();
                if (running) catchUp (q);
                for (auto& p : passedOn[ch]) p = false;
                break;
            case InputEvent::other: break;
        }
        out.pass (index);
    }

    // ------------------------------------------------------------------------------------------------ a stretch of a block

    void Engine::render (const Settings& s, const Segment& g, const InputEvent* events, int numEvents, int upTo, Sink& out)
    {
        constexpr double kNo = 1.0e300, kSame = 1.0e-9;
        for (int guard = 0; guard < 100000; ++guard)
        {
            const Tick next = nextVisit (lastTick);
            const double visitAt = heard (next) < g.to - kSame ? heard (next) : kNo;

            int ending = -1;
            double endAt = kNo;
            for (int i = 0; i < kRings; ++i)
            {
                const auto& v = voices[(std::size_t) i];
                if (v.on && v.off >= 0.0 && v.off < g.to - kSame && v.off < endAt) { ending = i; endAt = v.off; }
            }
            const double first = std::min (visitAt, endAt);
            const int firstOffset = first < kNo ? offsetOf (std::max (first, g.from), g) : INT_MAX;

            if (eventIndex < numEvents && events[eventIndex].offset < upTo && events[eventIndex].offset <= firstOffset)
            {
                const auto& e = events[eventIndex];
                takeEvent (e, eventIndex, g.from + (e.offset - g.offset) * g.qps, s.usesKeys(), true, out);
                ++eventIndex;
            }
            else if (first >= kNo) break;
            else if (endAt <= first + kSame) endVoice (ending, firstOffset, out);
            else playVisit (s, next, firstOffset, out);
        }
    }

    // ------------------------------------------------------------------------------------------------ a block

    void Engine::prepare (double) { resetPending = true; }

    void Engine::bypass (const InputEvent* events, int numEvents, Sink& out)
    {
        endAll (0, out);
        forgetKeys();
        isRunning = false;
        resetPending = false;
        overshoot = -1.0;
        for (int i = 0; i < numEvents; ++i) takeEvent (events[i], i, 0.0, false, false, out);
        forgetKeys();
    }

    void Engine::process (const Settings& s, const Block& b, const InputEvent* events, int numEvents, Sink& out)
    {
        eventIndex = 0;
        if (b.numSamples <= 0)                                 // no room for a note; messages still go through
        {
            for (int i = 0; i < numEvents; ++i) takeEvent (events[i], i, expected, s.usesKeys(), isRunning && ! resetPending, out);
            return;
        }
        for (int i = 0; i < kRings; ++i) if (! s.on[i]) endVoice (i, 0, out);          // a switch acts at once

        const bool run = b.playing && b.havePosition && b.sampleRate > 0.0 && std::isfinite (b.ppq) && std::fabs (b.ppq) < 1.0e6;
        if (resetPending || (! run && isRunning))
        {
            endAll (0, out);
            forgetKeys();
            isRunning = false;
            resetPending = false;
        }
        if (! run)
        {
            overshoot = -1.0;
            for (int i = 0; i < numEvents; ++i) takeEvent (events[i], i, 0.0, s.usesKeys(), false, out);
            return;
        }

        const double bpm = std::isfinite (b.bpm) && b.bpm > 0.0 ? std::min (b.bpm, 2000.0) : 120.0;
        const double qps = bpm / 60.0 / b.sampleRate;
        const Plan now = planFor (s, barTicksFor (b.beats, b.beatUnit), bpm);
        const bool changed = ! (now == plan);
        // A new tempo leaves the edges of keys already let go as they were counted; only another setting counts them again.
        const bool recount = now.keys[0] != plan.keys[0] || now.keys[1] != plan.keys[1] || now.down[0] != plan.down[0] || now.down[1] != plan.down[1] || plan.milliBpm == 0;
        plan = now;

        const int last = b.numSamples - 1;
        const bool loop = b.looping && std::isfinite (b.loopStart) && std::isfinite (b.loopEnd) && b.loopEnd > b.loopStart + kJumpTolerance;
        Segment g { b.ppq, b.ppq + b.numSamples * qps, qps, 0, last };
        const auto tickOf = [] (double q) { return (Tick) std::llround (q * (double) kQ / (double) kKeyGrid) * kKeyGrid; };

        if (! isRunning)
        {
            isRunning = true;
            clearWaves();
            keysNow (tickOf (b.ppq));                          // a key held while Play is pressed counts
            jumpTo (s, b.ppq, g, out);
        }
        else if (std::fabs (b.ppq - expected) > kJumpTolerance + std::fabs (qps - previousQps) * previousSamples)
        {
            const bool cameRound = loop && std::fabs (b.ppq - b.loopStart) <= kJumpTolerance && expected >= b.loopEnd - kJumpTolerance;
            const bool alreadyRound = loop && overshoot >= 0.0 && b.ppq >= b.loopStart - kJumpTolerance
                                      && b.ppq <= b.loopStart + overshoot + kJumpTolerance;
            if (! alreadyRound)                                // else: the last block already played past the cycle end
            {
                endAll (0, out);
                clearWaves();
                if (cameRound) keysNow (tickOf (b.loopStart));                 // a key held while the cycle comes round is still held
                else forgetKeys();
                jumpTo (s, cameRound ? std::min (b.ppq, b.loopStart) : b.ppq, g, out);
            }
            else if (changed) settle (s, b.ppq, recount);
        }
        else if (changed) settle (s, b.ppq, recount);
        previousQps = qps;
        previousSamples = b.numSamples;

        // A block that runs over the cycle end continues from the cycle start (several times for a tiny cycle).
        bool wrapped = false;
        for (int turns = 0; loop && turns < 64 && g.from < b.loopEnd - 1.0e-9 && g.to > b.loopEnd + 1.0e-9; ++turns)
        {
            const double over = g.to - b.loopEnd;
            const int at = offsetOf (b.loopEnd, g);
            Segment before = g;
            before.to = b.loopEnd;
            render (s, before, events, numEvents, at, out);
            endAll (at, out);
            clearWaves();
            keysNow (tickOf (b.loopStart));
            g = { b.loopStart, b.loopStart + over, qps, at, last };
            jumpTo (s, b.loopStart, g, out);
            wrapped = true;
        }
        render (s, g, events, numEvents, INT_MAX, out);
        expected = g.to;
        overshoot = wrapped ? g.to - b.loopStart : -1.0;
        shownTick = std::max (curStretch.start, (Tick) std::floor (g.to * (double) kQ) - kSettle);
        if (curStretch.length > 0) shownTick = std::min (shownTick, curStretch.start + curStretch.length - 1);
        shownCount = countOf (shownTick);
    }
}

// The factory presets: Init and twelve of our own. Their names and order are fixed (the Preset control's menu).
//
// A preset sets both inputs, the timing, Lowest and Range, the rings' switches, octaves and velocities, and the sixteen gate
// notes. It never touches Scale or Key, nor what belongs to the track: the MIDI channels and the zoom. Built like Quids Axonanon's.

#pragma once

#include "freaks/Engine.h"

#include <initializer_list>

namespace freaks
{
namespace presets
{
    inline constexpr int kNum = 13;
    inline constexpr const char* kNames[kNum] = { "Init", "Clock Shop", "Slow Drift", "One Light", "Carousel", "Low Wheel", "Half Asleep",
                                                  "Diagonals", "Bursts", "Beating Pair", "Night Radio", "Hold a Note", "Dotted Orbit" };

    inline Settings make (int preset)
    {
        Settings s;                                              // Init: every default
        auto clocks = [&s] (int a, int b, int fineB = 0, int late = 0) { s.clock[0] = a; s.clock[1] = b; s.fine[1] = fineB; s.late = late; };
        auto free = [&s] (double a, double b) { s.source[0] = s.source[1] = sourceFree; s.free[0] = freeStepFor (a); s.free[1] = freeStepFor (b); };
        auto timing = [&s] (int restart, int fastest, int length) { s.restart = restart; s.fastest = fastest; s.length = length; };
        auto range = [&s] (int lowest, int octaves) { s.lowest = lowest; s.range = octaves; };
        auto rings = [&s] (std::initializer_list<int> velocities)        // 0 = off
        {
            int i = 0;
            for (int v : velocities) { s.on[i] = v > 0; if (v > 0) s.velocity[i] = v; ++i; }
        };
        auto octaves = [&s] (int a, int b, int c, int d) { s.octave[0] = a; s.octave[1] = b; s.octave[2] = c; s.octave[3] = d; };
        auto gates = [&s] (std::initializer_list<int> g) { int i = 0; for (int v : g) s.gate[i++] = v; };
        switch (preset)
        {
            case 1:  // Clock Shop: quarter triplets against eighths, short and high
                clocks (clock4T, clock8); timing (restart8, fastest32, length32); range (48, 4);
                rings ({ 92, 80, 66, 72 }); gates ({ 8, 12, 15, 17,  1, 5, 8, 3,  19, 22, 24, 17,  15, 17, 19, 22 });
                break;
            case 2:  // Slow Drift: two quarter-note clocks, one of them 3 % fast; long notes that hand over
                clocks (clock4, clock4, 300, 25); timing (restart32, fastest16, lengthNext); range (36, 4);
                rings ({ 74, 82, 58, 62 }); gates ({ 8, 10, 12, 14,  1, 4, 6, 3,  15, 17, 19, 16,  17, 19, 21, 22 });
                break;
            case 3:  // One Light: nearly the same clock twice, a quarter of a wave apart: it flickers in place and moves on now and then
                clocks (clock4T, clock4T, 200, 25); timing (restart32, fastest32, lengthGate); range (48, 3);
                rings ({ 88, 96, 60, 66 }); gates ({ 8, 10, 12, 11,  1, 5, 3, 4,  15, 12, 17, 14,  15, 16, 17, 19 });
                break;
            case 4:  // Carousel: a fast clock against a very slow one: it turns and turns, clockwise
                clocks (clockBar, clock8); timing (restart16, fastest32, length16); range (48, 4);
                rings ({ 94, 86, 60, 70 }); gates ({ 15, 12, 10, 8,  5, 3, 1, 4,  17, 19, 22, 24,  22, 19, 17, 15 });
                break;
            case 5:  // Low Wheel: two rings, a bass line, anticlockwise
                clocks (clock16D, clock4D); timing (restart8, fastest16, length16); range (24, 3);
                rings ({ 104, 98, 0, 0 }); gates ({ 8, 5, 10, 12,  1, 3, 5, 4,  15, 13, 19, 17,  15, 16, 17, 19 });
                break;
            case 6:  // Half Asleep: half-note triplets against quarters, everything held until the next
                clocks (clock2T, clock4); timing (restart16, fastest8, lengthNext); range (36, 4);
                rings ({ 66, 74, 48, 54 }); gates ({ 10, 12, 14, 8,  1, 5, 4, 3,  15, 19, 17, 21,  17, 19, 22, 24 });
                break;
            case 7:  // Diagonals: only the two jumping rings, sixteenths
                clocks (clock8D, clock16); timing (restart8, fastest32, length64); range (48, 4);
                rings ({ 0, 0, 92, 78 }); gates ({ 8, 10, 12, 15,  1, 5, 3, 6,  8, 5, 15, 12,  17, 19, 22, 24 });
                break;
            case 8:  // Bursts: runs of eight over a slow bass
                clocks (clock2, clock8T); timing (restart8, fastest32, lengthGate); range (36, 4);
                rings ({ 0, 100, 0, 90 }); gates ({ 8, 10, 12, 15,  1, 6, 4, 5,  15, 13, 19, 17,  22, 19, 17, 15 });
                break;
            case 9:  // Beating Pair: 110 Hz against 111: too fast to follow, and yet it turns slowly
                free (110.0, 111.0); timing (restart16, fastest16, lengthGate); range (36, 4);
                rings ({ 84, 92, 66, 72 }); gates ({ 8, 12, 15, 17,  1, 5, 3, 4,  15, 19, 22, 17,  19, 17, 15, 12 });
                break;
            case 10: // Night Radio: two rates that have nothing to do with each other or with the tempo
                free (3.7, 2.9); timing (restart32, fastest32, length16); range (48, 4);
                rings ({ 86, 90, 62, 68 }); octaves (0, -1, 0, 0); gates ({ 8, 11, 13, 15,  1, 4, 5, 3,  15, 18, 20, 17,  17, 15, 20, 22 });
                break;
            case 11: // Hold a Note: turns by itself; a key held against it changes the pace and the way it turns
                clocks (clock8, clock8T); s.source[1] = sourceKeys; s.down[1] = 6; timing (restart4, fastest32, lengthGate); range (36, 4);
                rings ({ 96, 90, 70, 78 }); gates ({ 8, 10, 12, 15,  1, 3, 5, 4,  15, 12, 19, 17,  15, 17, 19, 22 });
                break;
            case 12: // Dotted Orbit: dotted quarters against dotted eighths, a pattern longer than the bar
                clocks (clock4D, clock8D); timing (restart16, fastest16, length8); range (36, 4);
                rings ({ 94, 90, 64, 74 }); gates ({ 12, 10, 8, 5,  1, 4, 3, 5,  17, 15, 22, 19,  15, 19, 17, 22 });
                break;
            default: break;
        }
        return s;
    }

    // The preset laid over the present settings: what a preset leaves alone stays.
    inline Settings apply (int preset, const Settings& now)
    {
        Settings s = make (preset);
        s.scale = now.scale;
        s.key = now.key;
        for (int i = 0; i < kRings; ++i) s.channel[i] = now.channel[i];
        return s;
    }
}
}

// The counter and the four rings, as the schematic (page 3 of the build guide) has them. Whole numbers only.
//
//   - Every edge of IN 1, up or down, counts one up; every edge of IN 2 counts one down (4070 pulses into a 40193, 0 to 15).
//   - Four decoders (two 4555) read the same four bits of the count, each shifted by one:
//       ring     dark while   which light (two bits)
//       top      bit 1 is set     bits 2, 4
//       second   bit 2 is set     bits 4, 8
//       third    bit 4 is set     bits 8, 1
//       bottom   bit 8 is set     bits 1, 2
//   - Where each light sits on its ring was traced on the board (page 4), which shows the back; here as seen from the front.

#pragma once

#include <cstdint>

namespace freaks
{
    using Tick = std::int64_t;
    __extension__ typedef __int128 Big;

    inline constexpr int kRings = 4, kLights = 4, kGates = kRings * kLights;

    // Which light of a ring is lit at this count, 0..3 in the order they turn when IN 1 is faster; -1 = the ring is dark.
    constexpr int lightAt (int ring, int count)
    {
        const auto bit = [count] (int i) { return (count >> (i & 3)) & 1; };
        return bit (ring) != 0 ? -1 : bit (ring + 1) + 2 * bit (ring + 2);
    }

    // Where a light sits: 0 top left, 1 top right, 2 bottom right, 3 bottom left (clockwise).
    enum Place { topLeft, topRight, bottomRight, bottomLeft };
    constexpr int placeOf (int ring, int light)
    {
        constexpr int first[kRings] = { bottomRight, topLeft, bottomRight, bottomRight };
        return (first[ring] + 4 - light) & 3;                 // counting up turns anticlockwise
    }

    constexpr Tick floorDiv (Tick a, Tick b) { return a / b - (a % b != 0 && (a < 0) != (b < 0) ? 1 : 0); }

    // How fast an input is: num / den edges per tick. num = 0: it stands still (nothing plugged in).
    struct Rate
    {
        Tick num = 0, den = 1;
        bool moves() const { return num > 0; }
        Tick edgesIn (Tick t) const                                                                          // whole ones, t >= 0
        {
            if (num <= 0) return 0;
            Tick product = 0;
            if (! __builtin_mul_overflow (t, num, &product)) return product / den;                           // the same result, faster
            return (Tick) ((Big) t * num / den);
        }
        Tick timeOf (Tick edge) const { return (Tick) (((Big) edge * den + num - 1) / num); }                // the first tick at which there are that many
        bool fasterThan (Tick spacing) const { return (Big) num * spacing > (Big) den; }                     // edges closer together than this
        bool operator== (const Rate& o) const { return num == o.num && den == o.den; }
    };
}

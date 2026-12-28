# Freaks Beat

An original AU MIDI effect for Logic Pro: two clocks are compared, and four rings of lights turn with the difference, playing sixteen
notes in spurts, runs and stutters. Inspired by the Nonlinearcircuits Beat Freqs. It is not a copy, contains no Nonlinearcircuits artwork,
and is not affiliated with Nonlinearcircuits. The module has no firmware; its published build guide was used to understand how it behaves.

In Logic: a MIDI FX slot of a Software Instrument track, **Audio Units > particledots > Freaks Beat**.

Status: **version 0.1.0 (milestone 1 of 1), finished. Tested in Logic Pro on 2026-12-28, on both Macs: everything works as described.**

## What it does

Put it above an instrument and press Play. Every edge of IN 1 counts one up, every edge of IN 2 one down, round and round from 0 to 15.
All four rings read that one number, each in its own way. If IN 1 is faster they turn anticlockwise, if IN 2 is faster clockwise; the further
apart, the faster. If the two match, the lights stand or flicker in place. It runs only while Logic plays.

| Ring | What it does |
|---|---|
| Main (top) | A light on every second count, then one place on. |
| Half speed | The same turn at half the speed. |
| Diagonal | Jumps between two opposite lights for 4 counts, rests for 4, then the other pair. |
| Bursts (bottom) | One place on at every count for 8 counts (two turns), then rests for 8. As many notes as the top ring, all at once. |

## The controls

| Control | What it does |
|---|---|
| IN 1, IN 2: Source | *Tempo clock*; *Free rate*, not locked to the tempo; *Keys*, the notes you hold. |
| Clock | One cycle is 4 bars to 1/32, dotted and triplets included. Each cycle counts twice (up and down edge). |
| Fine | Up to 10% faster or slower. Two nearly equal clocks drift slowly. Works on Clock and Free rate. |
| Free rate | 0.05 to 2000 Hz, in three-digit steps (440 and 441 can both be set). |
| Keys | The pitch is the frequency, true or up to 8 octaves down. IN 1 takes the lowest key held, IN 2 the highest. |
| Starts late (IN 2) | 0 to 99% of a cycle. Two equal clocks in perfect step cancel each other; 25% late, they flicker instead. |
| Restart | Every 1 to 32 bars everything begins again at count 0. Off: only at bar 1. |
| Fastest | No ring plays more than one note in this time: 1/4 to 1/32. |
| Length | *As the gate* (as long as the light is lit), 1/64 to 1/2, or *Until the next* note of the ring. |
| Scale, Key | One of the 28 scales of the other particledots plugins. Chromatic is the off position. |
| Lowest, Range | The lowest note, and 1 to 6 octaves above it. |
| Gates | Each light's note: drag it up or down the scale (49 places). Beyond the Range it folds down by octaves. |
| Ring: On, Octave, Velocity, Channel | Each ring's own. Click the lamp; drag the numbers. |
| Preset | Init and twelve presets (see below). Choosing the one shown loads it again. |
| Zoom | 75% to 200%, saved with the project. |

## The presets

They set both inputs, the timing, Lowest, Range, the rings' switches, octaves and velocities, and the gates' notes. They never change
Scale, Key, the MIDI channels or the zoom. Opening a project never loads one: it opens as it was saved.

| Preset | What it is |
|---|---|
| Init | Every default (except what presets leave alone). |
| Clock Shop | Quarter triplets against eighths, short and high. |
| Slow Drift | Two quarter-note clocks, one 3% fast; long notes that hand over. |
| One Light | Nearly the same triplets twice: flickers in place, moves on now and then. |
| Carousel | A fast clock against a very slow one: turns and turns, clockwise. |
| Low Wheel | Two rings: a bass line, anticlockwise. |
| Half Asleep | Half-note triplets against quarters, everything held. |
| Diagonals | Only the two lower rings, very short. |
| Bursts | Runs of eight over a slow bass. |
| Beating Pair | 110 against 111 Hz: too fast to follow, and yet it turns slowly. |
| Night Radio | Two rates that have nothing to do with each other or the tempo. |
| Hold a Note | Turns by itself; a key held against it changes the pace. |
| Dotted Orbit | Dotted quarters against dotted eighths. |

## The speed limit

- Fastest cuts the song into windows, counted from the restart. In each window a ring strikes at most one note: 16 a second at 1/32 and
  120 bpm, 64 for all four rings.
- A light that comes on too early for its window is struck at the next one, if it is still lit.
- An input whose edges come faster than one a window cannot be followed. The rings are then looked at once per window, and play what is
  lit. The slow turning of two nearly equal audio rates stays audible that way.
- What a ring still remembers from earlier windows is dropped every 32 windows.

## The same place plays the same notes

- The count at any place is a formula: the edges of IN 1 less the edges of IN 2 since the last restart. So any start, jump, cycle pass or
  bounce lands on the same notes, at any buffer size.
- Everything is counted in whole numbers (960,000 to a quarter note), so Apple Silicon and Intel agree exactly. Every build proves it: one
  number worked out from 188,000 note messages must be the same on Linux, on an Intel Mac and on an Apple Silicon Mac.
- **Limit 1: keys.** If you start playing between two restarts, keys recorded earlier in that stretch have not been heard, so that
  stretch can differ until the next restart. The last 256 key changes of a stretch are always remembered, older ones may be dropped.
- **Limit 2: a tempo that changes** within a stretch, with Free rate or Keys: the count is worked out with the tempo of now, so the pattern
  shifts. Tempo clocks are not affected.
- **Limit 3: a control that is moving.** Logic hands a moving control over once per audio buffer, so another buffer size can catch it at a
  slightly different value.
- To be safe against a sample of rounding in Logic, a key belongs to the nearest 1/960 of a quarter note, and every note comes 1/960
  after its place (half a millisecond at 120 bpm).

## Notes, keys and other MIDI

- **When a setting changes while a note sounds**, the note keeps its pitch and channel and ends when its light goes out or its length is
  over. A ring switched off ends its note at once; its lights go on.
- Stop, a jump, each pass of the cycle, a restart, bypass, a reset and All Notes Off end every note the plugin has on.
- Keys used by an input are not heard themselves, also while Logic is stopped. A new lowest or highest key starts a new wave; a key still
  held at a restart begins again with it. With no key held the input stands still, like a jack with nothing in it.
- With no input on Keys, keys pass through, and everything else always does, unchanged, at its own sample. No latency.

## From the module to the plugin

| Module | Plugin |
|---|---|
| IN 1, IN 2 | The sections IN 1 and IN 2 |
| 16 gate jacks | 16 notes, each beside its light |
| 16 lights | The same lights in the same places |

**From the schematic** (page 3 of the build guide): a comparator on each input; two 4070 gates per input make a pulse at every edge; the
40193 counts IN 1 up and IN 2 down; the two 4555 give four decoders, each reading the same four bits shifted by one. **From the board**
(page 4, seen from behind): which output lights which light, and so the way they turn. The four rings' characters in the guide's text
follow from this wiring.

**This version's own, not the module's:**

- Two edges at the same instant cancel. (In the real chip two pulses within about 50 nanoseconds can lose a count.)
- The three sources, Fine and Starts late. The waves are square; the module takes any wave, at about 1.2 V.
- Restart and the start at count 0. The real counter wakes up anywhere.
- The speed limit, scales, notes, Length and octaves. A gate shorter than 1/128 note is held that long.
- The Keys rules (lowest, highest, no key).

How a real module sounds was not checked.

## Left out

- Input voltages, and gates at audio speed.

## Later (ideas, not built unless asked)

- Nothing yet.

## The panel

The "gold sections" look of Anamnesis 0.3.1 (`Style.h` copied; only the panel's size and the title's text and place differ), 900 x 790
units. Blue is the only colour. The lights show the counter itself; a gate's box lights while its note sounds. The fixed artwork is drawn
once into a stored picture; 30 times a second each live part looks at the plugin and redraws itself only if it changed.

## Folders

| Folder | What it is |
|---|---|
| `engine/` | The engine, plain C++: `Circuit.h` (the counter and rings; new), `Engine` (the inputs, the speed limit; new; song position and notes adapted from Quids Axonanon 0.1.0), `Presets.h` (new), `Scales.h` (from COMPLICATOR). |
| `plugin/` | What Logic sees, the control list (`Parameters`) and the panel (`PluginEditor`, `Controls`, `Style`; fonts with their licences). |
| `check/` | `FreaksCheck`: tests the plugin layer without a host; `golden/` holds the control list and a saved state of each version. |
| `tools/` | The shared installer, `INSTALL.txt`. |

## Checks run on every push (each one can turn the build red)

- **Engine test** (Linux, Apple Silicon and Intel): the count against a separate part-by-part copy of the schematic at over a million places;
  the rings' characters and both ways of turning; drift, matching, 440 against 441 Hz; the speed limit at 500 settings up to 2000 Hz; every
  gate heard at its place for all pairs of clocks slow enough to follow; the fingerprint, the same number on all three; the same place plays the
  same notes from 1200 random starts at three sample rates; every control moved and moved back; cycles, jumps, tempo changes, time
  signatures; the notes of all 28 scales against a separate search; every Length; keys with rounding either way; passing through; every
  preset plays through 64 bars; a stuck-note fuzz; CPU (limit 0.5% of one core at the busiest settings).
- **Plugin-layer check**: golden control list and a saved state of every version; every control is heard; each preset sets what it should
  and leaves the rest alone, and opening a project never loads one; the MIDI path byte for byte; every control automated at once with stops,
  jumps, resets and bypass; the panel at five zooms (title in the drawn pixels, every text and menu entry fits, nothing is cut off, touches or
  overlaps, every control moves only its own parameter, what does nothing is dimmed); the lights, gates and count against what the plugin
  really does; drawing cost. Pictures: artifact **FreaksBeat-panel-pictures**.
- **macOS build**: universal, macOS 11 or newer, ad-hoc signed; `auval -v aumi Frbt Pdot` on Apple Silicon and on Intel; pluginval at
  strictness 5 (AU and VST3); the name as macOS reads it; the package.

## Tested in Logic

2026-12-28, build `feb018c`, by Bryn, on both Macs: an M4 Mac mini (macOS Tahoe, Logic Pro 11.2.2) and an Intel Mac (macOS 12.7.8, Logic
Pro 10.7.8). Every step works as described; no issues, no fix needed.

1. Installs with the shared installer and shows up under Audio Units > particledots.
2. First load: Play with no notes held makes the rings turn clockwise and play in C minor.
3. An 8-bar cycle plays the same notes on both passes; Stop leaves silence.
4. IN 1 on 1/16 (now the faster one) turns the rings anticlockwise.
5. Slow Drift, Carousel, Low Wheel and Beating Pair play, and leave Scale and Key alone.
6. Hold a Note: holding C4 turns the rings clockwise, and the key itself is not heard.
7. Key and Zoom are still set after saving, closing and reopening the project.

## Fixed names

Plugin code `Frbt`, manufacturer `Pdot`, bundle id `com.particledots.freaksbeat`, AU type `aumi`, bundle `FreaksBeat`. The 51 controls
(ids, order, ranges, menu lists) are in `check/golden/` and never change; new ones are only added at the end.

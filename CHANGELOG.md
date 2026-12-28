# Changelog

## 0.1.0 (milestone 1 of 1, built 2026-12-27, tested in Logic 2026-12-28)

- **Tested in Logic on both Macs** (M4 Mac mini, macOS Tahoe, Logic Pro 11.2.2; Intel Mac, macOS 12.7.8, Logic Pro 10.7.8): every
  step of the test list works as described. No fix was needed. The list is in the README.

- First build. AU MIDI effect (type `aumi`) and VST3, no audio buses, no latency. Codes `Frbt` / `Pdot`.
- **The counter and the four rings** as the schematic has them, checked against a separate part-by-part copy of the circuit.
- **Two inputs**, each a tempo clock, a free rate (0.05 to 2000 Hz) or the keys you hold, with Fine for slow drift.
- **Sixteen gates, sixteen notes** in one of 28 scales; each ring with its own switch, octave, velocity and channel.
- **Fastest**: no ring ever plays more than one note in this time.
- **The same place plays the same notes**: everything is worked out from the last restart, in whole numbers.
- **Presets**: Init and twelve.
- **The panel** as approved in the draft (2026-12-27, blue lights), in the look of Anamnesis 0.3.1.
- The complete control list (51 controls) is stored in `check/golden/layout-0.1.0.txt`.

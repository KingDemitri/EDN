# Eden + EDN FX

A digital garden inspired by Folktek's Resonant Garden: an instrument (**Eden**) and an effect (**EDN FX**),
for Windows and macOS (VST3, plus AU on Mac), built with JUCE. All DSP, UI and presets are original.

## Eden (instrument)

Four garden panels, played from MIDI:

| Panel | What it is |
|---|---|
| I Strings | plucked or bowed wires (physical model) |
| II Springs | metal springs and coils: inharmonic, with a "boing" chirp |
| III Plates | wood or brass bodies (Material) |
| IV Sample | your own sound, played across the keyboard. With **Excite** on it also physically rings panels I-III |

Play them with **Pluck**, **Strike**, **Bow** or **Wind**, through a contact-mic stage (gain with a peak light,
drive, body tone, body resonance, contact EQ).

## The three Alters (both plugins)

Two Alter 1 slots and one Alter 2, seven effects each, picked from a copper hexagon:

| Alter 1 | Alter 2 |
|---|---|
| Long Delay (near-endless looping) | Analog Delay |
| Granular Delay (notated intervals) | Infinite Reverb (capture + LP/HP) |
| Huge Plate | Choral Reverb |
| Shimmer | Palindrome (forward/backward repeats) |
| Dist + Filter | Time Stretch |
| Pitch Delay | Pitch Shift (semitones) |
| Stutter Glitch | Stretch Glitch |

Each Alter has Gain, Mix, X, Y, Filter and **Clock**: lowering Clock runs the effect's DSP slower, which stretches
times, bends held tails down in pitch and adds grit, like the hardware. Routing: Parallel, 2 + 1, or Series,
all inside the plugin. Freeze grabs a loop and holds it under the live sound. Sync locks times to the project tempo.

Turn on the **?** button for a plain-words tip on every control.

## EDN FX (effect)

The three Alters, routing, Freeze and the input stage, on any audio. Has a host bypass.

## Install

Download `EDN-Windows-VST3` from the latest successful Actions run, unzip it, and copy `Eden.vst3` and
`EDN FX.vst3` to `C:\Program Files\Common Files\VST3\` (close FL Studio first if you're replacing an older build).
In FL, Eden is under instruments and EDN FX under effects; both list the maker as "Eden".

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Eden_VST3 EdnFx_VST3
```

`-DEDN_BUILD_TESTS=ON` adds the headless test apps (`EdenTest`, `EdnFxTest`) and `EdnRender`, which writes the preview WAVs.

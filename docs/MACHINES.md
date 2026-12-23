# The machines: how each one holds and plays a sample

Code: `src/gr_machine.h`. A machine is three things: the way in (input filter, sample rate, word length), the way
it changes pitch, and the way out (a converter that holds each value, and for some a fixed output filter).

The sample is taken in again, off the audio thread, whenever the sample, Machine, Rate, Bits, Record Gain or Record Speed
change. Playback puts
every step of the converter's staircase into the output band-limited (`src/gr_blep.h`), so the images above half the
machine's rate are the ones an analog path would pass, without extra aliasing from the 44.1 kHz host rate.

| Machine | Held at | Bits | Pitch | Way in | Way out |
|---|---|---|---|---|---|
| Clean | the file's rate | 16 | 8-point interpolation | none | none |
| Mirage | 29,412 Hz | 8 | phase counter, nearest sample | 4-pole at 0.42 fs (a voice filter) | none (the voice filter is the only one) |
| EPS | 31,250 Hz | 13 | linear interpolation | steep, 0.45 fs (guess) | 3-pole and notch: -1.1 dB at 16 kHz, -4.6 at 20 |
| EPS-16+ | 29,762 Hz | 16 | linear interpolation | steep, 0.45 fs (guess) | 3-pole that lifts the top: +0.7 dB at 10 kHz, +2.9 at 20 |
| ASR-10 | 44,100 Hz, replayed at 29,762 Hz | 16 | linear interpolation | none | none |
| S612 | 32,000 Hz | 12 | variable clock | MF6 at 12.5 kHz | none (the voice filter) |
| S950 | 40,000 Hz | 12 | variable clock | MF6 at 16 kHz | none (the voice filter) |
| MPC60 | 40,000 Hz | 12 + pre-emphasis | nearest sample | 6-pole at 18 kHz, treble up to +20 dB | de-emphasis -18 dB, 6-pole at 18 kHz |
| MPC3000 | 44,100 Hz | 16 | 8-point interpolation | none | none |
| SP-1200 | 26,041.67 Hz | 12 | nearest sample, 7-bit step | preamp pole and 7-pole elliptic, 13.1 kHz | five poles: out 6 13.1, 5 11.6, 4 9.6, 3 7.9 kHz; out 1-2 the moving SSM2044 |
| TX16W | 33,333 Hz | 12 | variable clock on a 400 kHz grid | steep, 0.45 fs (guess) | none |
| FZ-1 | 36,000 Hz | 16 | linear interpolation in eighths | 6-pole at 14 kHz | one pole at 21.9 kHz |
| S-10 | 30,000 Hz | 12 | linear interpolation | steep, 13.7 kHz (guess) | 13.7 kHz 6-pole |
| SP-303 | 44,100 Hz | 16 | linear interpolation | none | none |

The three pitch methods sound different away from the root key:

- **variable clock**: the voice's own converter runs faster or slower. No interpolation error; the staircase's images
  move with the note. Low notes get darker and grittier together.
- **nearest sample** (drop-sample) at a fixed rate: the error is not harmonic to the note. This is the ring of the
  SP-1200 and the fizz of a Mirage played far from its root.
- **linear interpolation** at a fixed rate: duller, with a softer kind of aliasing.

## How it was recorded

- **Record Gain**: the level into the converter. Playback makes up for it (by the measured loudness), so the knob
  changes the grit, not the volume. The preamp bends from +6 dB over full scale and stops at +12 dB (a guess).
- **Record Speed**: the record-player trick. The sample goes in 1.35 (45 rpm), 2 or 2.34 (78 rpm) times too fast and is
  tuned down again: right pitch, less treble, a coarser staircase.
- At Record Gain 0 a sample is taken in as loud as it is, or just low enough not to clip.

## Loudness in front of the filter

Two machines set loudness digitally, before their filter, so a decaying note changes character as it fades:

- **Mirage**: the volume register of the ES5503. Nothing passes below about 22 of 255, then the level rises slightly
  faster than the register (measured on an Apple IIgs; MAME `es5503.cpp`).
- **SP-1200**: 32 levels from a PROM, about 1.3 dB apart near the top (IC88, as dumped by Lytrix/EMU-SP1200).

## Sourced facts

- **Mirage**: ES5503 "DOC", 8-bit samples (code 0 is the stop marker), a pure phase accumulator with no
  interpolation, frame rate 1 MHz / (oscillators + 2) = 29,412 Hz with 32 oscillators, sampling through a voice
  filter (MAME `es5503.cpp`, `enmirage.cpp`; Musician's Manual: default sample time 34 us).
- **EPS / EPS-16+ / ASR-10**: fixed frame rate (clock / (16 (voices + 1))), phase accumulator, two-point linear
  interpolation (MAME `es5506.cpp`). EPS 13-bit, 31.2 / 39 / 52 kHz at 20 / 16 / 12 voices; EPS-16+ 16-bit, 29.76 kHz
  at 20 voices; ASR-10 16-bit, samples at 29.76 or 44.1 kHz, 29,761.9 Hz playback at 31 voices (manuals, reviews).
- **EPS and EPS-16+ outputs**: three-pole filters on the schematics (the EPS adds a notch near 32 kHz). Their responses
  were calculated from the part values; Grit uses a fit to them, within 0.15 dB up to 20 kHz.
- **S612**: 12-bit, 4-32 kHz, an 8253 sample clock and a 12-bit DAC per voice, MF6 filters (MAME `x7000.cpp`;
  owner's manual: sampling response to 12.5 kHz).
- **S950**: 12-bit linear, per-voice 8254 sample clock (variable clock, no interpolation) and DAC, MF6 on the input,
  bandwidth 3-19 kHz, up to 48 kHz (MAME `s900.cpp`, manual).
- **MPC60**: "16-bit A/D and D/A converters; samples stored in special non-linear 12-bit format", 40 kHz, 18 kHz LC
  filters (manual, service manual). Roger Linn: "12-bit sampling, with quantization noise reduced by high frequency
  pre-emphasis during sampling, with matching de-emphasis on playback". The curves are calculated from the service
  manual's schematic: going in a zero at 2.4 kHz and a pole at 24 kHz (+20 dB), at the mix outputs a pole at 2.5 kHz
  and a zero at 19.5 kHz (-18 dB). (Up to 0.4.0 they came from the MPC3000's import routine: 3.07 kHz, 13.7 dB.) Playback
  reads the nearest sample (MAME; whether the hardware interpolates is not confirmed).
- **MPC3000**: 16-bit, 44.1 kHz, 8-point sinc interpolation (MAME `l7a1045_l6028_dsp_a.cpp`).
- **SP-1200**: 12-bit linear, 20 MHz / 768 = 26,041.67 Hz, a truncating converter whose offset
  the manual trims to 4.5 steps (so in effect it rounds; up to 0.4.0 it truncated here), drop-sample pitch with a step of
  (byte + 1) / 128 (so the semitones are a few cents off), an AD7541 DAC time-shared by eight sample/holds, a
  seven-pole elliptic input filter (-3 dB at 13.1 kHz), fixed five-pole output filters on outputs 3-6 at 7.9, 9.6,
  11.6 and 13.1 kHz (libmd12 netlists; Yeh / Nolting / Smith 2007; rossum-electro.com).
- **TX16W**: 12-bit, 16.7 / 33.3 / 50 kHz, a fixed 400 kHz output grid where pitch within an octave comes from
  varying how long each sample is held (Magnus Lidstrom, Cyclone FAQ).
- **FZ-1**: 16-bit, 36 kHz (also 18, 9), a 14 kHz input filter, a fixed 36 kHz output per voice with linear
  interpolation in 8 steps (service manual; MAME `fz_pcm.cpp`). After the DCF one pole per voice, 33k and 220 pF =
  21.9 kHz (schematic).
- **S-10**: RF5C36, fixed 30 kHz, 12-bit, interpolating, 13.7 kHz LC filters (S-220 service notes).
- **SP-303**: 44.1 / 22.05 / 11.025 kHz grades; 20-bit converters.

## Simplifications and guesses

- The input filters of the EPS, EPS-16+, TX16W and S-10 are not documented in what we found. They use the SP-1200's
  elliptic filter moved to their own corner: a guess that such samplers had a steep filter. The FZ-1's order is a guess
  too (its 14 kHz is documented). The Mirage samples through a voice filter; the corner used is a guess.
- The ASR-10 and TX16W output filters were not found and are left out.
- The S950's circuit is taken to be the S900's (the schematic we found is the S900's).
- Each machine is given one rate (its usual one). Turn Sample Rate down for the others: e.g. S950 at 19.2 kHz,
  SP-303 "Lo-Fi" at 11 kHz, FZ-1 at 18 or 9 kHz. Fully up (100) is the machine's own rate; below that the rate is
  own x 2^(-(100 - value) x 0.045): an octave every 22 steps, 1/22.6 of it at 0.
- **At a lowered rate the input filter is a guess, and a loose one on purpose**: one two-pole section at half the
  new rate, so that what lies above folds back into the sample. The exceptions are the S612 and S950, whose MF6 was
  clocked with the rate and follows it, and Clean, which keeps a steep filter.
- The MPC60's 18 kHz filter and the S-10's 13.7 kHz filter are sixth-order Butterworth; the real ones are LC filters
  of unknown order.
- SP-1200 outputs 1-2: the filter opens in about 10 ms on every note and closes with a time constant of 101 ms to
  1 kHz, 4.3 octaves in all (schematic values fitted to one measured machine, libmd12). Output Filter off gives the raw
  outputs 7-8.
- Not modelled: the Mirage's compander on the microphone input, the envelope update rates, the TX16W's floating-point
  DAC, the SP-303's data compression, the MPC60's non-linear 12-bit format, clock jitter (other than the TX16W grid),
  noise and hum.
- "All Engines" quantises and holds the oscillators at the machine's rate and word length; the machines never did
  that to a live signal.
- Samples are not level-matched to the converter: a quiet sample uses fewer of the bits, as on the hardware (raise
  Record Gain).

## Measured on the model

A sine at the root key, Output Filter and voice filter off, computer build. "False tones" are the strongest ones below
18 kHz that the machine itself would not make, relative to a 5 kHz sine.

| Machine | 14 kHz, 0.4.0 | 14 kHz, 0.5.0 | False tones, 0.4.0 | 0.5.0 |
|---|---|---|---|---|
| S950 | -6.3 dB | -2.4 dB | -41 dB | -66 dB |
| MPC60 | -9.5 dB | -1.6 dB | -33 dB | -66 dB |
| SP-303 | -5.3 dB | -1.5 dB | -66 dB | -66 dB |
| SP-1200 | (above its filter) | (above its filter) | -34 dB | -66 dB |
| FZ-1 | -9.5 dB | -5.2 dB | -34 dB | -66 dB |
| EPS | -10.1 dB | -2.6 dB | -27 dB | -62 dB |

-66 dB is the floor of this measurement. Between 18 and 22 kHz stronger ones remain when a note is transposed (up to
-20 dB on the EPS-16+ and ASR-10 a fifth up).

## Sources

See docs/FILTERS.md for the MAME, libmd12 and manual links. In addition:

- Roger Linn FAQ: https://www.rogerlinndesign.com/about/roger-faq
- MPC60 manual and service manual: https://archive.org/details/synthmanual_MPC60_V3.1_owners_manual ,
  https://archive.org/details/akai-mpc60-service-manual
- S612 owner's manual: https://archive.org/details/akai-s-612-owners-manual ; S950 manual:
  https://archive.org/details/manualzilla-id-7440972
- Cyclone FAQ (TX16W): https://soniccharge.com/forum/topic/431-cyclone-faq?page=all
- S-220 service notes: https://archive.org/stream/roland_S-220_SERVICE_NOTES/S-220_SERVICE_NOTES_djvu.txt
- https://www.rossum-electro.com/products/sp-1200/
- libmd12 (MIT): https://github.com/Mudb0y/libmd12
- EPS schematics: https://archive.org/details/sm_Ensoniq_EPS_Schematics ; EPS-16+: https://archive.org/details/eps-16plus-schematics
- Mirage DSK-8 schematics: https://archive.org/details/sm_ensoniq_mirage_dsk-8_schematics
- S900 service notes: https://archive.org/details/Akai_S900_service_notes
- FZ-1 schematics and service manual: http://www.buchty.net/casio/files/fz1-main.pdf ,
  http://www.buchty.net/casio/files/fz1-sm.pdf
- Vicanek, "Matched second order digital filters" (2016)

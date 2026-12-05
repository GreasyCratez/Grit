# The machines: how each one holds and plays a sample

Code: `src/gr_machine.h`. A machine is three things: the way in (input filter, sample rate, word length), the way
it changes pitch, and the way out (a converter that holds each value, and for some a fixed output filter).

The sample is taken in again, off the audio thread, whenever the sample, Machine, Rate or Bits change. Playback puts
every step of the converter's staircase into the output band-limited, so the images above half the machine's rate
are the ones an analog path would pass, without extra aliasing from the 44.1 kHz host rate.

| Machine | Held at | Bits | Pitch | Way in | Way out |
|---|---|---|---|---|---|
| Clean | the file's rate | 16 | 4-point interpolation | none | none |
| Mirage | 29,412 Hz | 8 | phase counter, nearest sample | 4-pole at 0.42 fs | none (the voice filter is the only one) |
| EPS | 31,250 Hz | 13 | linear interpolation | 6-pole at 0.45 fs | none |
| EPS-16+ | 29,762 Hz | 16 | linear interpolation | 6-pole at 0.45 fs | none |
| ASR-10 | 44,100 Hz, replayed at 29,762 Hz | 16 | linear interpolation | none | none |
| S612 | 32,000 Hz | 12 | variable clock | MF6 at 12.5 kHz | none (the voice filter) |
| S950 | 40,000 Hz | 12 | variable clock | MF6 at 16 kHz | none (the voice filter) |
| MPC60 | 40,000 Hz | 12 + pre-emphasis | nearest sample | 8-pole at 18 kHz | de-emphasis, 18 kHz 6-pole |
| MPC3000 | 44,100 Hz | 16 | 4-point interpolation | none | none |
| SP-1200 | 26,041.67 Hz | 12, truncating | nearest sample, 7-bit step | 8-pole at 13.1 kHz | output 6: five poles, 13.1 kHz |
| TX16W | 33,333 Hz | 12 | variable clock on a 400 kHz grid | 8-pole at 0.45 fs | none |
| FZ-1 | 36,000 Hz | 16 | linear interpolation in eighths | 6-pole at 14 kHz | none |
| S-10 | 30,000 Hz | 12 | linear interpolation | 6-pole at 13.7 kHz | 13.7 kHz 6-pole |
| SP-303 | 44,100 Hz | 16 | linear interpolation | none | none |

The three pitch methods sound different away from the root key:

- **variable clock**: the voice's own converter runs faster or slower. No interpolation error; the staircase's images
  move with the note. Low notes get darker and grittier together.
- **nearest sample** (drop-sample) at a fixed rate: the error is not harmonic to the note. This is the ring of the
  SP-1200 and the fizz of a Mirage played far from its root.
- **linear interpolation** at a fixed rate: duller, with a softer kind of aliasing.

## Sourced facts

- **Mirage**: ES5503 "DOC", 8-bit samples (code 0 is the stop marker), a pure phase accumulator with no
  interpolation, frame rate 1 MHz / (oscillators + 2) = 29,412 Hz with 32 oscillators, sampling through a voice
  filter (MAME `es5503.cpp`, `enmirage.cpp`; Musician's Manual: default sample time 34 us).
- **EPS / EPS-16+ / ASR-10**: fixed frame rate (clock / (16 (voices + 1))), phase accumulator, two-point linear
  interpolation (MAME `es5506.cpp`). EPS 13-bit, 31.2 / 39 / 52 kHz at 20 / 16 / 12 voices; EPS-16+ 16-bit, 29.76 kHz
  at 20 voices; ASR-10 16-bit, samples at 29.76 or 44.1 kHz, 29,761.9 Hz playback at 31 voices (manuals, reviews).
- **S612**: 12-bit, 4-32 kHz, an 8253 sample clock and a 12-bit DAC per voice, MF6 filters (MAME `x7000.cpp`;
  owner's manual: sampling response to 12.5 kHz).
- **S950**: 12-bit linear, per-voice 8254 sample clock (variable clock, no interpolation) and DAC, MF6 on the input,
  bandwidth 3-19 kHz, up to 48 kHz (MAME `s900.cpp`, manual).
- **MPC60**: "16-bit A/D and D/A converters; samples stored in special non-linear 12-bit format", 40 kHz, 18 kHz LC
  filters (manual, service manual). Roger Linn: "12-bit sampling, with quantization noise reduced by high frequency
  pre-emphasis during sampling, with matching de-emphasis on playback". The de-emphasis curve is the one in the
  MPC3000's routine for importing MPC60 samples (MAME `l4003.cpp`): a pole at 3.07 kHz and a 13.7 dB shelf. Playback
  reads the nearest sample (MAME; whether the hardware interpolates is not confirmed).
- **MPC3000**: 16-bit, 44.1 kHz, 8-point sinc interpolation (MAME `l7a1045_l6028_dsp_a.cpp`).
- **SP-1200**: 12-bit linear, 20 MHz / 768 = 26,041.67 Hz, a truncating converter, drop-sample pitch with a step of
  (byte + 1) / 128 (so the semitones are a few cents off), an AD7541 DAC time-shared by eight sample/holds, a
  seven-pole elliptic input filter (-3 dB at 13.1 kHz), fixed five-pole output filters on outputs 3-6 at 7.9, 9.6,
  11.6 and 13.1 kHz (libmd12 netlists; Yeh / Nolting / Smith 2007; rossum-electro.com).
- **TX16W**: 12-bit, 16.7 / 33.3 / 50 kHz, a fixed 400 kHz output grid where pitch within an octave comes from
  varying how long each sample is held (Magnus Lidstrom, Cyclone FAQ).
- **FZ-1**: 16-bit, 36 kHz (also 18, 9), a 14 kHz input filter, a fixed 36 kHz output per voice with linear
  interpolation in 8 steps (service manual; MAME `fz_pcm.cpp`). Only a 40 kHz filter after the DCF, so the top end
  is bright and grainy with the filter open.
- **S-10**: RF5C36, fixed 30 kHz, 12-bit, interpolating, 13.7 kHz LC filters (S-220 service notes).
- **SP-303**: 44.1 / 22.05 / 11.025 kHz grades; 20-bit converters.

## Simplifications and guesses

- Orders and exact corners of the input filters are Butterworth stand-ins (the SP-1200's is elliptic, the TX16W's
  Chebyshev).
- Each machine is given one rate (its usual one). Turn Sample Rate down for the others: e.g. S950 at 19.2 kHz,
  SP-303 "Lo-Fi" at 11 kHz, FZ-1 at 18 or 9 kHz. Fully up (100) is the machine's own rate; below that the rate is
  own x 2^(-(100 - value) x 0.045): an octave every 22 steps, 1/22.6 of it at 0.
- **At a lowered rate the input filter is a guess, and a loose one on purpose**: one two-pole section at half the
  new rate, on every machine that has a converter of its own, so that what lies above folds back into the sample.
  That is right in kind for the machines whose input filter was fixed or set by hand (Mirage, SP-1200) and too
  loose for the ones whose filter followed the rate (S950, S612: their MF6 tracked the bandwidth setting). The
  Clean machine keeps a steep filter (no aliasing, just less bandwidth).
- The MPC60's 18 kHz filter and the S-10's 13.7 kHz filter are sixth-order Butterworth; the real ones are LC filters
  of unknown order.
- The SP-1200 Machine uses output 6's filter (the least coloured of the filtered outputs). Output Filter off gives
  the raw outputs 7-8. The SSM2044 of outputs 1-2 is the "SP-1200" filter model.
- Not modelled: stepped analog gain envelopes (SP-1200: 32 steps), the Mirage's 8-bit volume register, the TX16W's
  floating-point DAC, the SP-303's data compression, the MPC60 converters' low-level nonlinearity, clock jitter
  (other than the TX16W grid).
- "All Engines" quantises and holds the oscillators at the machine's rate and word length; the machines never did
  that to a live signal.
- Samples are not level-matched to the converter: a quiet sample uses fewer of the bits, as on the hardware.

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

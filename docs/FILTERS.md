# The filter models: what each is, where the facts come from, what is a guess

Code: `src/gr_filters.h`. Every model has low-pass, band-pass and high-pass. Where the original only had a
low-pass, the other two come from the same structure (stage mixing on the ladders, the other outputs of the
state-variable sections), which is **not** something the hardware did.

Common to all: Cutoff 0-127 is 20 Hz to 20.5 kHz (ten octaves), clamped to each model's own range. Envelope amount
+-100 = +-10 octaves, Key Follow 100 = one octave per octave, Velocity pulls the cutoff down by up to 6 octaves at
the softest key, mod slots +-8 octaves.

## Mirage-style model: Curtis CEM3328

**Sourced**

- One CEM3328 per voice (Mirage DSK-8 schematic, sheet 2; MAME `enmirage.cpp`). It is also the only reconstruction
  filter after the ES5503's multiplexed DAC: open, the images pass.
- Four-pole low-pass: three gm cells with 0.033 uF and a fourth at 100x with ~330 pF, global resonance feedback
  through an on-chip VCA and **limiter** (CEM3328 datasheet, CES 1984).
- "Open loop design for enhanced sound richness ... smooth behavior when swept" (datasheet).
- Resonance compensation is set by one resistor on pin 4, from "the usual (and annoying) 12 dB drop to no change at
  all". The Mirage grounds pin 4: **no compensation**, the passband drops about 12 dB at full Q.
- Resonance control is "reverse audio taper"; oscillation starts at 3.2 V of 5 V. The panel's 0-40 stops "just below
  oscillation" (Musician's Manual). The firmware does use oscillation, at power-up, to tune each filter.
- Levels: 1 % THD at nominal output swing; self-oscillation swings about a third of that.
- A 620 ohm / 0.015 uF network at the chip's input: a pole near 16 kHz.
- Manual range "50 Hz to 15 kHz, 24 dB/octave"; from the DAC and resistor values about 20 Hz to 10.3 kHz in 0.42
  semitone steps (derived).

**How it is built here**

- A zero-delay-feedback four-stage ladder. Each stage is `dy/dt = wc (tanh(x) - tanh(y))`: a stage only bends while
  its output lags its input, so the distortion rises near the cutoff and is very low with the filter open. Measured
  on the model: 1.0 % THD for a full-level 200 Hz sine with the cutoff at 2 kHz, 0.28 % with it at 12 kHz, 0.09 % at
  -10 dB. This agrees with the datasheet's 1 % figure, and is probably the main cause of the smooth sound.
- Feedback `k = 3.85 (1 - (1 - r)^2)` (the reverse taper; 4 would oscillate), through a soft limiter.
- No passband make-up: -12 to -13.7 dB at full resonance.
- The 16 kHz input pole.

**Guesses**: the limiter's level (0.6 of full scale at the feedback point), the cap at 3.85, the drive scale
(0.31 of the tanh for full level). The cutoff is not stepped (the real S/H and its lag would smooth 0.42 semitone
steps anyway). The eight voices are tuned up to 20 cents off, as a stand-in for the spread between chips (the amount is a guess).

## SP-1200-style model: SSM2044

**Sourced**

- Outputs 1-2 of the SP-1200 pass through an SSM2044 each; outputs 3-6 have fixed five-pole filters, 7-8 none
  (libmd12 netlists after service-manual schematic SK103; Yeh / Nolting / Smith 2007).
- SSM2044: Rossum's "improved ladder" (US 4,404,529), four cascaded real poles, differential input pair that clips
  at about +-50 mV, the SP-1200 feeds it about +-15 mV. Q control by current, a pure sine once feedback exceeds
  12 dB; raising Q loses passband level (datasheet; SSI2144 datasheet: "same internal circuit").
- In the SP-1200 the Q pin goes to a test point (no resonance in use), and the cutoff is opened by a fixed pulse at
  each note and falls back with a time constant near 100 ms towards about 1 kHz. A 22.6 kHz pole follows the chip.

**How it is built here**: a ladder with a tanh in each of its four stages (each is a differential pair),
full level at 0.29 of the tanh, feedback 0 to 4.08 (oscillates at the top), no make-up, the 22.6 kHz pole.

**Different from the machine on purpose**: Resonance works, and the cutoff follows Grit's own envelope rather than
the fixed pulse. For the original movement set Cutoff near 40, Env Amount +60, Filter Attack 0, Decay about 45,
Sustain 0, or set SP-1200 Out to 1-2 on the MACHINE page, which is that pulse and nothing else. The fixed five-pole filter of output 6 is the SP-1200 Machine's output filter (see MACHINES.md).

## S950 / S612-style model: MF6CN-50

**Sourced**

- S900 / S950: nine MF6-50, one per voice plus one for the input (MAME `s900.cpp`). S612: six, one per voice, set by
  the front-panel FILTER knob through the CPU (MAME `x7000.cpp`).
- MF6: sixth-order switched-capacitor Butterworth low-pass, 36 dB/octave, clock / corner = 49.27 (typical at +-5 V),
  30 mV p-p clock feedthrough (National datasheet, 1994). No resonance.
- The clock is a counter off 4 MHz, so the corner is 4 MHz / (49.27 N) with whole N: 16.2 kHz at N = 5, then 13.5,
  11.6, 10.1, 9.0 kHz... (derived; the top value matches the 16.2-16.3 kHz measured by the Mz950 project).
- S950 panel: 0-99, about one octave per ten steps; the measured floor is 311 Hz.

**How it is built here**: three zero-delay state-variable sections with the Butterworth Qs (0.5176, 0.7071, 1.9319),
the corner quantised to 4 MHz / (49.27 N), N >= 4 (20.3 kHz, the S612's "20 kHz" playback bandwidth), a trace of the
clock (-50 dB) when it falls below 20 kHz, a soft input stage.

**Different on purpose**: the sweep goes below the S950's 311 Hz floor; Resonance (which the chip does not have)
raises the Q of the last section.

## MPC3000-style model

**Sourced**: "12 dB/octave dynamic resonant lowpass filter per voice" (service manual), panel Freq 0 ("about 70 Hz")
to 100; MAME's model of the L7A1045 DSP is a Chamberlin state-variable low-pass at 44.1 kHz with a 4-bit resonance
register (damping 1 - R/16, Q 1 to 16).

**Here**: one zero-delay state-variable section (stable up to the top, where a Chamberlin filter is not), Q in the
same 16 steps, 70 Hz to 20 kHz. The response differs from a Chamberlin filter only near half the sample rate.

## ASR / EPS-style model: DOC II / OTIS / OTTO chips

**Sourced**

- EPS, EPS-16+ and ASR-10 share the filter modes 3LP+1LP, 2LP+2LP, 3LP+1HP, 2LP+2HP; two cutoffs F1 and F2; **no
  resonance** (EPS Advanced Applications Guide, ASR-10 Musician's Manual).
- The arithmetic is MAME's `es5506.cpp` (BSD-3-Clause, Aaron Giles): four one-pole stages, 12-bit coefficients,
  truncating integer divides; a low-pass stage is `out = K (in - pole) / 4096 + pole`, a high-pass stage
  `out = in - prev_in + K pole / 8192 + pole / 2`. The high-pass corner cannot go above about a ninth of the
  sample rate.
- MAME runs the EPS on its ES5505 core; whether the EPS's older chip (ES5504) is identical is not confirmed.

**Here**: the same stages in integer arithmetic (18-bit signal), run at 44.1 kHz with `K = 1 - exp(-2 pi fc / fs)`.
Low Pass = 2LP+2LP, Band Pass = 2LP+2HP, High Pass = the two high-pass stages alone (the machines have no such
mode). **Resonance** has no meaning on the original; here it moves F2 against F1 (low-pass: F2 up to three octaves
above F1, a gentler slope; band-pass: narrows the band).

**Not modelled**: the machines' own frame rates for the filter (it runs at the host rate), the cutoff parameter's
exact 0-150 law (not documented).

## TX16W-style model

**Sourced**: the filter is real-time but weak: tables of pre-computed characteristics (low-pass, high-pass,
band-pass, peak, notch, slope types), one axis of a table moved by the envelope / LFO / velocity; measured depth
20-50 dB and a sweep of a few kHz, "a third to half the filters clicked or choked if dynamically varied" (Music
Technology review; Typhoon 2000 manual). Probably a symmetric FIR of 32 taps (16 when modulated) with 12-bit
coefficients (Yamaha patent US 4,841,828; the link to the TX16W is probable, not proven).

**Here**: a 32-tap windowed-sinc FIR with 12-bit coefficients, one of 100 tables per mode chosen by the cutoff and
swapped without smoothing (that is the stepping), eight "peak" levels on Resonance. 300 Hz to 14 kHz; at low cutoffs
a 32-tap filter cannot close far, which is the weakness the reviews describe.

**Guess**: everything about the tables themselves. This is a filter in the spirit of the description, not a copy of
Yamaha's tables.

## FZ-1-style model (also FZ-10M)

**Sourced**: four Fujitsu MB87186, each two DCF + DCA channels: a switched-capacitor filter, fc 20 Hz-20 kHz,
Q 0.71-10.9, resonance in 32 steps, 40 kHz filters before and after inside the chip (FZ-1 service manual; buchty.net
analysis).

**Here**: one zero-delay state-variable section, Q 0.71 to 10.9 in 32 steps, soft clipping before and after.

**Guess**: the order. The service manual does not state a slope; Q = 0.71 at minimum (Butterworth) suggests a
two-pole, 12 dB/octave section, which is what is built. The often-quoted "24 dB" is not supported by the manual.

## S-10-style model

**Sourced**: the S-10 has **no playback filter**. Its only filter is an offline, destructive "Digital Filter" in
Wave Modify: LP1/HP1 (mild), LP2/HP2 (sharp), 0.1-10 kHz, resonance 0-127 (owner's manual).

**Here**: that offline filter run live: two biquads (24 dB "sharp") for low-pass and high-pass, one for band-pass,
100 Hz-10 kHz, and the result written back to 12 bits as the machine would store it (so closing the filter does not
lower the noise floor). The orders and the Q range are guesses.

## SP-303-style model

**Sourced**: "Filter + Drive": cutoff, resonance, drive; a low-pass with an overdrive (owner's manual).

**Here**: a clean digital four-pole ladder with full passband make-up, behind an overdrive of up to +30 dB. The
slope and everything else are guesses.

## Sources

- CEM3328 datasheet: https://electricdruid.net/datasheets/CEM3328LowpassVCF.pdf
- Mirage schematics: https://archive.org/details/sm_ensoniq_mirage_dsk-8_schematics ; Musician's Manual:
  https://archive.org/details/ensoniq-mirage-musicians-manual
- MAME (BSD-3-Clause): https://github.com/mamedev/mame (`src/devices/sound/es5506.cpp`, `es5503.cpp`, `cem3328.cpp`,
  `va_vcf.cpp`, `l7a1045_l6028_dsp_a.cpp`, `l4003.cpp`; `src/mame/ensoniq/enmirage.cpp`; `src/mame/akai/s900.cpp`,
  `x7000.cpp`)
- SSM2044: https://bitsavers.mirrorservice.org/components/solidStateMusic/SSM2044.pdf ; SSI2144:
  https://www.soundsemiconductor.com/downloads/ssi2144datasheet.pdf
- libmd12 (MIT): https://github.com/Mudb0y/libmd12 ; Yeh, Nolting, Smith, ICMC 2007:
  https://ccrma.stanford.edu/~dtyeh/papers/yeh07_icmc_sp12.pdf
- MF6 datasheet: https://media.digikey.com/pdf/Data%20Sheets/National%20Semiconductor%20PDFs/MF6(Dec94).pdf ;
  Mz950 measurements: https://github.com/simozzer/Mz950
- ASR-10 manual: https://archive.org/details/manualzilla-id-7356606 ; EPS guide:
  https://archive.org/details/ensoniq-eps-advanced-applications-guide
- TX16W: https://www.muzines.co.uk/articles/yamaha-tx16w/2272 ; Typhoon manual:
  https://www.deepsonic.ch/deep/docs_manuals/yamaha_tx16w_typhoon_manual.pdf ; https://patents.google.com/patent/US4841828A/en
- FZ-1 service manual: http://www.buchty.net/casio/files/fz1-sm.pdf ; http://www.buchty.net/casio/dcf.html
- S-10 owner's manual: https://archive.org/stream/synthmanual-roland-s-10-owners-manual/rolands-10ownersmanual_djvu.txt
- Zavalishin, "The Art of VA Filter Design"

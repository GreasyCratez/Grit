# The discoloration chain

Order: machine output filter > Drive > Crusher > Verb > Lossy > Vinyl Sim > Width > Volume (with a soft limiter).
Code: `src/gr_fx.h`, `src/gr_lossy.h`.

## Drive

Tape (tanh), Tube (a biased tanh: even harmonics), Clip (a ceiling with a small knee: an overloaded converter input),
Fold (a sine wavefolder). Up to +30 dB into the shaper with the level made up, a DC blocker, Tone (a 700 Hz - 20 kHz
low-pass after it). At 0 it is out of the path. No oversampling: at high settings it aliases. This is intended.

## Crusher

Word length 1-16 bits and a sample-and-hold from 300 Hz up, with no filtering on either side, so it aliases the
blunt way. Jitter makes every hold up to 90 % longer or shorter. Mix blends it with the uncrushed signal.

The Machine is the authentic way to lower rate and bits (it filters on the way in like the hardware and band-limits
the staircase); the Crusher is the other kind.

## Lossy

In the style of the Goodhertz Lossy plugin and the Chase Bliss Lossy pedal. Their manuals describe the behaviour,
not the mathematics, and say the effect "is not based on any particular lossy codec". This stage implements that
behaviour with what MPEG-1 Layer III is known to do. No codec or plugin code is used.

**From the pedal's manual** (the controls and what they do): Loss, Speed ("slower speeds introduce spectral smearing
and leave space between packets"), Global, Verb, Freq and Filter (a band-pass; Filter at minimum = none), the Slope
switch (6 dB "tone-knob-like", 24 dB "mildly resonant", 96 dB "highly emphasized"), Packets (Loss / Clean / Repeat),
Mode (Standard / Inverse "plays everything stripped away in Standard mode" / Phase Jitter), Freeze (solid, and a
"slushy" state that keeps updating), a gate, auto gain, and reverb before the loss by default.

**How it works here**

- Overlapping frames (sine window, 50 % overlap), one complex FFT of left + i right. Speed picks the frame: 4096,
  2048, 1024, 512 or 256 samples.
- Standard: the lines are grouped in the 22 scalefactor bands of Layer III at 44.1 kHz; each band is masked by
  itself and, less, by its neighbours (more upwards than downwards); lines under the threshold are dropped and the
  rest quantised with the codec's 0.75 power law, the step and the threshold both growing with Loss; the top is cut
  from 19 kHz down to 4.75 kHz; part of the lost level is made up. Lines switching on and off from frame to frame
  are the "birdies" of a low bitrate.
- Inverse: one minus Standard's gain on every line.
- Phase Jitter: magnitudes kept, phases scattered, more for high lines than low ones.
- Packets: with a probability that grows with Loss, a frame (or a short run of frames) is silence (Loss) or the last
  good frame again with its phases nudged (Repeat).
- Freeze: the held spectrum with fresh phases every frame; Slushy lets 12 % of the input in each frame.
- Gate: a frame under the threshold is silence. Filter: Butterworth-shaped skirts of order 1, 4 or 16 either side of
  Freq, applied to the spectrum, the edges lifted a little on the two steeper slopes.
- Verb: a small four-line feedback delay network before the loss, so the codec chews the tail.

**Not there**: the pedal's hidden options (weighting, loss gain, limiter, spread, band-reject), stereo modes, a
smoothing of the threshold over time. One frame of latency while Global is up.

The mapping of Loss to the removed data is an estimate. The original can respond differently across the knob range.

## Vinyl Sim

In the style of the vinyl simulation effect on the SP-303. The original has three controls (compressor, noise,
wow/flutter). Grit has four: wow and flutter are separate.

**No measurements of the original are published.** Goodhertz, which makes a plugin based on it, calls the algorithm
"bizarre". The values below are the usual estimates from forum listening tests and one unverified open-source
attempt, not facts:

- Comp: a stereo-linked peak compressor, threshold 0 to -30 dB, 8:1 with a 6 dB knee, 1 ms attack, release 120 ms
  growing to 360 ms the harder it has been working (the pumping), up to +8 dB make-up into a soft clip; a +3 dB bump
  at 1.4 kHz and a 9 kHz roll-off.
- Noise: hiss (low-passed at 6 kHz, about -48 dB at half) and crackle (up to 25 clicks a second). It is there with
  no note playing.
- Wow: 0.56 Hz (33 1/3 rpm) with a slow random drift, up to +-1.2 % at full. Flutter: 7.3 and 11.9 Hz mixed, up to
  +-0.35 %.

## Sources

- Chase Bliss Lossy manual: https://www.chasebliss.com/s/Lossy_Manual_Pedal_Chase-Bliss_Goodhertz.pdf
- Goodhertz Lossy manual: https://goodhertz.com/lossy/manual/
- Layer III band edges and quantiser: LAME `libmp3lame/quantize_pvt.c`; the "birdies" artefact:
  https://www.audiolabs-erlangen.de/content/resources/aesCodingTutorial/birdies.html
- A. Butterfield, "Lossy Distortion as a Musical Effect" (thesis; Empy and MAIM are GPL and were read about, not used)
- SP-303 owner's manual; https://goodhertz.com/tonal/vinyl-sim

# Grit and Grit In: manual

Grit 0.6.0, Grit In 0.2.1.

## 1. What the plugins do

**Grit** is an instrument. It plays one sample through a model of a vintage sampler (the "Machine"). Four synthesis
engines play beside the sample: an oscillator, a wavetable oscillator, an additive oscillator and a resonator. Each
voice then goes through a filter model and an amp envelope. The sum of the voices goes through a chain of effects.

Signal flow:

```
sample (through the Machine) + oscillator + wavetable + additive + input
  -> Morph -> resonator -> voice filter -> amp envelope -> pan
  -> sum of voices -> machine output filter -> Drive -> Crusher -> Verb -> Lossy -> Vinyl Sim -> Width -> Volume
```

**Grit In** is an insert effect. An MPC instrument plugin gets no audio input. Grit In sends the audio of its track
to Grit. Grit can record that audio as a sample, play it through the voices, or send it into the effects chain.

General data:

- 8 voices, with Poly, Mono and Legato voice modes.
- Samples are mono. Grit sums a stereo file to mono. The maximum length is 23.8 s.
- 30 built-in programs, 16 built-in samples.
- 337 parameters. The parameter order does not change between versions; new parameters are added at the end.

## 2. Samples

### 2.1 Where samples come from

| Number | Source |
|---|---|
| 1 to 16 | The built-in samples. They are clean; the Machine adds the character. |
| 17 and up | Every WAV file in the folder `Grit Samples` at the top of the drive that holds the plugin. |
| | Recordings from the INPUT page (`Rec 001.wav`, `Rec 002.wav` ...). They are saved in `Grit Samples`. |

Built-in samples: 01 Dusty Keys, 02 Jazz Chord, 03 Warm Strings, 04 Choir Aah, 05 Brass Stab, 06 Upright Bass C2,
07 Kalimba, 08 Flute, 09 Glass Pad, 10 Organ, 11 Kick, 12 Snare, 13 Hat, 14 Drum Break 92, 15 Noise Texture,
16 Sub 808 C1. The pitched samples have their root at C3 unless the name gives another note.

A project stores the name of its sample, not its number. When you add files, the project still finds its sample.

### 2.2 File formats

- WAV only: 8, 16, 24 or 32 bit integer, or 32 bit float. Any sample rate. Mono or stereo.
- AIFF, MP3 and FLAC files are not shown.
- Grit uses the first 23.8 s of a longer file.

### 2.3 Edits

Grit never changes the file that you loaded. The first edit of a sample makes a copy, `<name> E1.wav`, in
`Grit Samples`, and selects it. Later edits change that copy. Grit edits recordings and earlier edit copies in place.
If no drive can be written, the edit stays in memory and the status line shows "(not saved)".

## 3. Pages and controls

Grit has six function keys: MAIN, SAMPLE, ENGINES, FILTER, MOD and GRIT. Each key has two to five pages. Each page
puts its knobs in columns of four. Each column is one Q-Link bank (bank 1 is the left column). Keys, menus and displays are
touch controls. They are parameters too, so you can automate them and use MIDI learn.

A grey key stays chosen and lights up yellow. A cream key acts once. A red tab marks a column that is on the Q-Links; a white
tab marks touch controls.

MAIN > MAIN has two menus, Machine and Filter. Touch the menu window and a list opens over the page. Touch a name to
select it. Touch CLOSE, or touch outside the list, to keep the current value. On their own pages, the machines, filter
models, wavetables, spectra and LFO shapes are keys.

In Program mode, the 16 Q-Links are the 16 knobs of MAIN > MAIN, in the same columns.

Units: "st" = semitones, "ct" = cents. A range of 0 to 100 with no unit is a relative amount.

### 3.1 MAIN > MAIN

Left side: the sample name, the waveform and the status line (machine, rate, word length, length), the keys for the
previous and next sample, the Machine and Filter menus and the filter mode keys (LP, BP, HP).

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 SAMPLE | Start | End | Sample Rate | Bits |
| 2 FILTER | Cutoff | Resonance | Env Amount | Drive (filter) |
| 3 GRIT | Drive | Crush Rate | Lossy Mix (Global) | Lossy Loss |
| 4 AMP | Attack | Release | Vinyl Wow | Volume |

The controls are described on their own pages below.

### 3.2 MAIN > SETUP

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 VOICES | Polyphony | Glide | Bend Range | Transpose |
| 2 TUNING / OUTPUT | Master Tune | Width | Volume | |

| Control | Range | Function |
|---|---|---|
| Polyphony | 1 to 8 | The maximum number of voices. |
| Glide | Off, 2 ms to 0.6 s | The time for the pitch to move to a new note. |
| Bend Range | 0 to 24 st | The pitch-bend range. |
| Transpose | -24 to +24 st | Moves all notes. |
| Master Tune | -100 to +100 ct | Fine tuning of the instrument. |
| Width | 0 to 200 % | Stereo width of the output. 0 % is mono, 100 % is unchanged. |
| Volume | 0 to 100 | Output level. Default 80. |
| Voice Mode (keys) | Poly, Mono, Legato | Mono starts the envelopes again on each key. Legato glides between held keys. |

### 3.3 SAMPLE > SAMPLE

Left side: the sample name, the waveform, the status line, the keys for the previous and next sample, and Rescan.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 REGION | Level | Start | End | Loop Start |
| 2 LOOP FADE / PITCH | Loop X-Fade | Root Key | Coarse | Fine |

| Control | Range | Function |
|---|---|---|
| Left / right arrow | key | Selects the previous or next sample. |
| Rescan | key | Reads the `Grit Samples` folder again. |
| Level | 0 to 100 | Level of the sample in the voice. |
| Start | 0.0 to 100.0 % | Where playback starts, in percent of the sample. |
| End | 0.0 to 100.0 % | Where playback stops. |
| Loop Start | 0.0 to 100.0 % | Where the loop starts. It counts from Start. |
| Loop X-Fade | 0 to 100 | Crossfade at the loop point. It makes the loop smoother. |
| Root Key | C-2 to G8 | The key that plays the sample at its own pitch. Default C3. |
| Coarse | -36 to +36 st | Pitch of the sample. |
| Fine | -100 to +100 ct | Fine pitch of the sample. |
| Loop (keys) | Off, Forward, Ping-Pong | The loop mode. The voice leaves the loop when the key comes up. |
| Reverse | Off, On | Plays the sample backwards. |
| One Shot | Off, On | Plays to the end, also after the key comes up. |
| Key Track | Off, On | Off: every key plays the sample at the root pitch. |

### 3.4 SAMPLE > EDIT

Left side: the waveform display (160 columns), the sample name, the length and selection, the status line and the edit keys.
In the display, the dark part is the selection (Start to End), the grey part is outside it, and the red line is the
loop start.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 SELECTION | Start | End | Loop Start | Zoom |
| 2 FADE / GAIN | Fade Length | Gain | | |

| Control | Range | Function |
|---|---|---|
| Zoom | 1x to 32x | Zooms the display around the marker that you moved last. |
| Fade Length | 1 to 100 % | Length of Fade In and Fade Out, in percent of the selection. |
| Gain | -24 to +24 dB | The gain that the Gain key uses. |
| Zero Snap | Off, On | On: cuts land on zero crossings. Default On. |
| Trim | key | Keeps the selection and removes the rest. |
| Cut | key | Removes the selection. |
| Silence | key | Sets the selection to silence. |
| Reverse | key | Reverses the selection. |
| Normalize | key | Sets the peak of the whole sample to full level. |
| Fade In / Fade Out | key | Fades the start or the end of the selection. |
| Gain | key | Changes the level of the selection by Gain. |
| Undo | key | Takes back the last edit. Press again to do it again. |

The parameters "Wave 001" to "Wave 160" draw the display. Grit writes them. Do not automate them.

### 3.5 SAMPLE > LOAD

A file browser for all drives. The page shows the current folder and seven lines. Folders are in brackets.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 BROWSE | Scroll | | | |

| Control | Function |
|---|---|
| Scroll | Moves through the list. |
| Up / Down | Moves one line. |
| Open / Load | Opens the folder or loads the WAV file on the middle line. |
| Back | Goes to the parent folder. |
| Touch a line | Moves to that line. Touch the middle line to open or load it. |
| Delete File | Erases the WAV file on the middle line. Press it twice: the first press asks, the second press deletes. |

Delete File:

- It only erases WAV files that are directly in `Grit Samples` on the drive that holds Grit. It never erases folders,
  built-in samples or files in other places.
- The question goes off after 6 seconds, or when you press another key or turn Scroll.
- You cannot take a deletion back. A project that uses the file shows "Missing:" and the name.
- If the file is playing, Grit goes back to the sample before it.

When the page shows Places or `Grit Samples`, a new recording or edit copy is put on the middle line.

Grit copies a loaded file into `Grit Samples` as mono, 16 bit, at most 23.8 s.

### 3.6 SAMPLE > MACHINE

The Machine sets how Grit holds and plays the sample: input filter, sample rate, word length, pitch method and
output filter. Grit takes the sample in again when you change the sample, Machine, Rate, Bits, Record Gain or Record Speed. This work is done
off the audio thread. [MACHINES.md](MACHINES.md) gives the data for each machine.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 MACHINE | Machine | Rate | Bits | Record Gain |
| 2 RECORDED AT | Record Speed | SP-1200 Out | | |

| Control | Range | Function |
|---|---|---|
| Machine | Clean, Mirage, EPS, EPS-16+, ASR-10, S612, S950, MPC60, MPC3000, SP-1200, TX16W, FZ-1, S-10, SP-303 | The sampler style. Default Mirage. |
| Rate | 0 to 100 | 100 is the machine's own rate (shown in brackets). Each 22 steps down is one octave lower, to about 1/22 of the rate at 0. A lower rate gives aliasing. |
| Bits | (own), 4 to 16 bit | The word length. The first value is the machine's own (shown in brackets). |
| Record Gain | -24 to 24 dB | The level into the converter. Up clips it, down uses fewer of its bits. The playback level is corrected, so the loudness stays about the same. Default 0. |
| Record Speed | Normal, 45 rpm, Double, 78 rpm | The sample is taken in 1.35, 2 or 2.34 times faster and played back slower by the same amount. The pitch stays; the treble goes and the grain gets coarser. |
| SP-1200 Out | Out 6, Out 5, Out 4, Out 3, Out 1-2 | SP-1200 only: the output jack. 6 is the brightest fixed filter, 3 the darkest. 1-2 is the filter that opens on every hit and closes again. |
| Sample / All Engines (keys) | | Sample: only the sample goes through the converter. All Engines: the oscillators go through it too. |
| Output Filter | Off, On | The fixed output filter of the SP-1200, MPC60, S-10, EPS, EPS-16+ and FZ-1 styles. Default On. |

### 3.7 SAMPLE > INPUT

This page uses the audio from Grit In.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 INPUT | Input Level | Threshold | | |

| Control | Range | Function |
|---|---|---|
| Input Level | 0 to 100 | Level of the Grit In audio as a source. |
| Threshold | At once, -60 to 0 dB | A recording starts when the input is above this level. "At once" starts at once. |
| Route (keys) | Voices, Direct | Voices: held keys open the input into the resonator, filter and envelopes. Direct: the input goes straight into the effects chain. |
| Record | key | Press to start, press again to stop. The recording becomes the sample. |

### 3.8 ENGINES > OSC+WAVE

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 OSCILLATOR | Level | Shape | Coarse | Fine |
| 2 SUB | Sub | | | |
| 3 WAVETABLE | Level | Position | Coarse | Fine |

| Control | Range | Function |
|---|---|---|
| Wave (keys) | Saw, Square, Triangle, Sine, Noise | The oscillator wave. |
| Osc Level | 0 to 100 | Oscillator level. |
| Osc Shape | 0 to 100 | Saw: adds a second, detuned saw. Square: pulse width. Triangle: folds the wave. Sine: feedback. Noise: lowers its clock. |
| Osc Coarse / Fine | -36 to +36 st / -100 to +100 ct | Oscillator pitch. |
| Sub | 0 to 100 | Sub-oscillator level. |
| Table (keys) | Classic, PWM, Vowels, Reso Sweep, Spectral, FM Bell, Organ, Sync, Fold, Lo-Bit, Sample Scan | The wavetable. Each table has 16 frames. Sample Scan makes a table from 16 places between Start and End of the sample, read at the Root Key's pitch. |
| Wave Level | 0 to 100 | Wavetable level. |
| Position | 0 to 100 | Moves through the 16 frames. |
| Wave Coarse / Fine | -36 to +36 st / -100 to +100 ct | Wavetable pitch. |

### 3.9 ENGINES > MORPH

Morph mixes the sample with a partner: the oscillator or the wavetable. Morph 0 is the sample, 100 is the partner.
Sample Level sets the level of the result. The partner's own Level on OSC+WAVE can stay at 0. The partner uses the
wave, shape and pitch from OSC+WAVE.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 MORPH | Morph | Sample Level | Osc Shape | Wave Position |
| 2 PARTNER | Osc Coarse | Osc Fine | Wave Coarse | Wave Fine |

| Control | Range | Function |
|---|---|---|
| Morph | 0 to 100 | From the sample to the partner. |
| Mode (keys) | Off, Mix, Splice, Spectral | Mix: a crossfade. Splice: each cycle of the partner is part its own wave and part the sample. Spectral: a new spectrum from both, with the partner's harmonics shaped by the sample. |
| With (keys) | Oscillator, Wavetable | The partner. |

Spectral mode delays the voice by 512 samples (11.6 ms). It uses the most CPU of all voice functions.

### 3.10 ENGINES > ADDITIVE

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 ADDITIVE - SPECTRUM | Level | Partials | Tilt | Odd / Even |
| 2 PARTIALS | Stretch | Partial Decay | Coarse | Fine |

| Control | Range | Function |
|---|---|---|
| Spectrum (keys) | Saw, Square, Organ, Bell, Vocal, Glass, Hollow, From Sample | The start spectrum. From Sample uses the harmonics of the loaded sample at its Root Key, a little after Start. |
| Level | 0 to 100 | Additive level. |
| Partials | 1 to 32 | The number of sine partials. Fewer partials use less CPU. |
| Tilt | -100 to +100 | Darker (down) or brighter (up). |
| Odd / Even | Even 100 to Both to Odd 100 | Moves to odd partials only or even partials only. |
| Stretch | -100 to +100 | Moves the partials off the harmonic series. Up for bells and bars, down for compressed tones. |
| Partial Decay | 0 to 100 | Upper partials decay first. |
| Coarse / Fine | -36 to +36 st / -100 to +100 ct | Additive pitch. |

### 3.11 ENGINES > RESONATOR

All sound in the voice (sample, oscillators, input) strikes a tuned body before the filter.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 RESONATOR | Mix | Tune | Structure | Brightness |
| 2 DECAY | Decay | | | |

| Control | Range | Function |
|---|---|---|
| Model (keys) | String, Modal | String: a plucked-string loop (Karplus-Strong). Modal: ten resonances. |
| Key Track | Off, On | Off: the body keeps one pitch (set by Tune). Default On. |
| Mix | 0 to 100 | 100: only the resonator is heard. |
| Tune | -36 to +36 st | Pitch of the body. |
| Structure | 0 to 100 | String: the pickup position. Modal: from a harmonic series (25) towards bars and bells. |
| Brightness | 0 to 100 | String: opens the string. Modal: lets the upper resonances ring longer. |
| Decay | 0 to 100 | How long the body rings. |

### 3.12 FILTER > FILTER

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 FILTER | Cutoff | Resonance | Env Amount | Drive |
| 2 FILTER ENVELOPE | Attack | Decay | Sustain | Release |
| 3 TRACKING | Key Follow | Velocity | | |

| Control | Range | Function |
|---|---|---|
| Type (keys) | Off, Mirage, SP-1200, S950 / S612, MPC3000, ASR / EPS, TX16W, FZ-1, S-10, SP-303 | The filter model. Default Mirage. [FILTERS.md](FILTERS.md) gives the data for each model. |
| Mode (keys) | Low Pass, Band Pass, High Pass | Each model has all three modes. |
| Cutoff | 0 to 127 (20 Hz to 20.5 kHz) | Cutoff frequency, limited to each model's own range. |
| Resonance | 0 to 100 | Resonance. On the ASR / EPS model it moves the second cutoff. |
| Env Amount | -100 to +100 | Filter envelope depth. 100 is 10 octaves. |
| Drive | 0 to 100 | Level into the filter. |
| Attack, Decay, Release | 1 ms to 20 s | Filter envelope times. |
| Sustain | 0 to 100 | Filter envelope sustain level. |
| Key Follow | 0 to 100 % | 100 %: the cutoff moves one octave for each octave on the keys. |
| Velocity | 0 to 100 | Soft keys close the cutoff, by up to 6 octaves. |

### 3.13 FILTER > AMP

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 AMP ENVELOPE | Attack | Decay | Sustain | Release |
| 2 LEVEL / STEREO | Velocity | Pan | Spread | Volume |

| Control | Range | Function |
|---|---|---|
| Attack, Decay, Release | 1 ms to 20 s | Amp envelope times. |
| Sustain | 0 to 100 | Amp envelope sustain level. |
| Velocity | 0 to 100 | How much key velocity changes the level. |
| Pan | L 50 to Centre to R 50 | Position of the voices. |
| Spread | 0 to 100 | Places the voices left and right of Pan. |
| Volume | 0 to 100 | Output level (the same control as on SETUP). |

A sample without a loop stops at its end. The voice is then free.

### 3.14 MOD > LFO+ENV

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 LFO 1 / LFO 2 | LFO 1 Rate | LFO 1 Fade | LFO 2 Rate | LFO 2 Fade |
| 2 MOD ENVELOPE | Attack | Decay | Sustain | Release |

| Control | Range | Function |
|---|---|---|
| LFO 1 / 2 Shape (keys) | Triangle, Saw Down, Saw Up, Square, S&H, Drift | LFO wave. |
| LFO 1 / 2 Rate | 0.02 to 58 Hz | LFO speed. |
| LFO 1 / 2 Fade | Off, 1 ms to 20 s | The time for the LFO to come in after the key. |
| LFO 1 / 2 Key Sync | Off, On | On: the LFO starts again with each key. Off: all voices share one LFO. |
| Mod Attack, Decay, Release | 1 ms to 20 s | Mod envelope times. |
| Mod Sustain | 0 to 100 | Mod envelope sustain level. |

The LFOs and the mod envelope do nothing until a mod slot uses them.

### 3.15 MOD > MODS 1-4 and MODS 5-8

Eight mod slots. Each column on the page is one slot: a source, a destination and an amount.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 SOURCE | Source 1 (5) | Source 2 (6) | Source 3 (7) | Source 4 (8) |
| 2 DESTINATION | Destination 1 (5) | Destination 2 (6) | Destination 3 (7) | Destination 4 (8) |
| 3 AMOUNT | Amount 1 (5) | Amount 2 (6) | Amount 3 (7) | Amount 4 (8) |

| Control | Range |
|---|---|
| Source | Off, LFO 1, LFO 2, LFO 1 x Wheel, Mod Env, Filter Env, Amp Env, Velocity, Key, Mod Wheel, Aftertouch, Pitch Bend, Random (one value for each note), Input Level (follows Grit In) |
| Destination | Off, Pitch, Sample Pitch, Sample Start, Sample Level, Osc Level, Osc Shape, Wave Level, Wave Position, Add Level, Add Tilt, Add Stretch, Input Level, Res Mix, Res Structure, Res Bright, Cutoff, Resonance, Filter Drive, Amp, Pan, LFO 1 Rate, LFO 2 Rate, Crush Rate, Lossy Loss, Drive, Morph |
| Amount | -100 to +100 |

- Pitch amounts are fine near zero: +12 is a vibrato, +50 is one octave.
- Cutoff: 100 is eight octaves.
- Crush Rate, Lossy Loss and Drive change the whole instrument. They follow the newest note.
- Default: slot 1 is LFO 1 x Wheel to Pitch, +12. The mod wheel gives vibrato.

### 3.16 GRIT > CRUSH

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 DRIVE | Drive | Tone | | |
| 2 CRUSHER | Bits | Rate | Jitter | Mix |

| Control | Range | Function |
|---|---|---|
| Type (keys) | Tape, Tube, Clip, Fold | Tape: soft and even. Tube: asymmetric, adds even harmonics. Clip: a hard limit. Fold: the wave folds over. |
| Drive | 0 to 100 | Up to +30 dB into the shaper, with the level made up. 0 removes the stage from the path. |
| Tone | 0 to 100 | A low-pass after the shaper, 700 Hz to 20 kHz. |
| Bits | 1 to 15 bit, Off | Word length. There is no filter, so it aliases. |
| Rate | 300 Hz to 42 kHz, Off | Sample-and-hold rate. |
| Jitter | 0 to 100 | Makes each hold up to 90 % longer or shorter. |
| Mix | 0 to 100 | Crushed signal against the dry signal. |

The Machine is the filtered way to lower rate and bits. The Crusher is the unfiltered way.

### 3.17 GRIT > LOSSY

A model of low-bitrate audio coding. [EFFECTS.md](EFFECTS.md) gives the method.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 LOSSY | Loss | Speed | Global | Verb |
| 2 FILTER / GATE / VERB | Freq | Filter | Gate | Verb Decay |

| Control | Range | Function |
|---|---|---|
| Loss | 0 to 100 | How much of the spectrum is removed. |
| Speed | 0 to 100 | Frame length: 93, 46, 23, 12 or 6 ms. Slow speeds smear the sound. |
| Global | 0 to 100 | How much of the lossy signal you hear. 0 removes the stage from the path. |
| Verb | 0 to 100 | A small reverb before the loss. |
| Freq | 80 Hz to 16 kHz | Centre of the band-pass filter. |
| Filter | 0 to 100 | Width of the band-pass. 0 is no filter. |
| Gate | Off, -95 to -20 dB | A frame below this level becomes silence. |
| Verb Decay | 0 to 100 | Reverb length. |
| Loss mode (keys) | Standard, Inverse, Phase Jitter | Inverse keeps what Standard removes. Phase Jitter keeps the levels and moves the phases. |
| Packets (keys) | Clean, Loss, Repeat | Dropouts (Loss) or repeated frames (Repeat). |
| Filter slope (keys) | 6 dB, 24 dB, 96 dB | 6 dB is like a tone control. 96 dB gives sharp edges. |
| Freeze (keys) | Off, Slushy, Solid | Holds the spectrum. Slushy lets in 12 % of the input on each frame. |

While Global is above 0, Lossy delays the output by one frame (6 ms to 93 ms, set by Speed; 23 ms at the default).

### 3.18 GRIT > VINYL

An effect in the style of the SP-303 vinyl simulation. No published measurements of the original exist. The values
are estimates.

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 VINYL SIM | Comp | Noise | Wow | Flutter |

| Control | Range | Function |
|---|---|---|
| Comp | 0 to 100 | A fast, heavy compressor that pumps. It adds a little presence and cuts the top. |
| Noise | 0 to 100 | Hiss and crackle. You hear it with no note playing. |
| Wow | 0 to 100 | Slow pitch drift at 33 1/3 rpm, up to +-1.2 %. |
| Flutter | 0 to 100 | Fast, small pitch drift, up to +-0.35 %. |

### 3.19 Grit In: GRIT IN

| Bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| 1 | Level | Thru | Send | |

| Control | Range | Function |
|---|---|---|
| Level | -24 to +24 dB | Level of the audio sent to Grit. |
| Thru | Off, On | On: the track sounds as usual. Off: the track is silent, and you hear it only through Grit. |
| Send | Off, On | Off: Grit In sends nothing and only passes the audio. |

One Grit In feeds every Grit in the project. If more than one Grit In runs, the last one that the MPC processes is
used. Grit In has two programs: "Send + Thru" and "Send only".

MPC Sample Knob FX mapping: knob 1 Level, knob 2 Thru, knob 3 Send. No Shift knobs.

## 4. MIDI

| Input | Function |
|---|---|
| Pitch bend | Pitch, range set by Bend Range. |
| Mod wheel | Vibrato through mod slot 1 (default). Also a mod source. |
| Sustain pedal | Holds the notes. |
| Aftertouch | A mod source. |
| CC 74, 71 | Cutoff, Resonance |
| CC 73, 75, 72 | Amp Attack, Amp Decay, Amp Release |
| CC 70 | Sample Start |
| CC 76, 77 | Machine Rate, Machine Bits |
| CC 78, 79 | Lossy Loss, Lossy Global |
| CC 80, 81 | Crush Rate, Crush Bits |
| CC 82, 83 | Drive, Wow |
| CC 84, 85, 86 | Res Mix, Wave Position, Morph |
| CC 5 | Glide |

The CC value 0 to 127 is scaled to the range of the parameter.

## 5. Programs

| # | Name | # | Name |
|---|---|---|---|
| 1 | Mirage Keys | 14 | Bad Connection |
| 2 | SP-1200 Chord | 15 | 8-Bit Wave |
| 3 | S950 Upright | 16 | Additive Bell |
| 4 | MPC60 Break | 17 | Resonator Pluck |
| 5 | ASR Strings | 18 | Modal Bars |
| 6 | FZ Choir | 19 | Scan Pad |
| 7 | TX Glass | 20 | Sub Bass |
| 8 | S-10 Kalimba | 21 | Crushed Drums |
| 9 | 303 Vinyl Keys | 22 | Live Input |
| 10 | EPS Brass | 23 | Init Grit |
| 11 | S612 Flute | 24 | Morph Choir |
| 12 | MPC3000 Sub | 25 | Splice Keys |
| 13 | Lossy Choir | 26 | Vowel Strings |
| 27 | SP 45 Break | 28 | SP Out 2 Bass |
| 29 | S950 78 Chord | 30 | Hot MPC60 Break |

Each program sets the Machine and filter model that its name gives, with a built-in sample.

## 6. Procedures

### 6.1 Use your own sample

1. Make a folder named `Grit Samples` at the top of an MPC drive.
2. Copy WAV files into it.
3. On SAMPLE > SAMPLE, press Rescan.
4. Press the right arrow until your file shows.

Or load a file from any folder:

1. Go to SAMPLE > LOAD.
2. Turn Scroll to find the folder. Touch the middle line to open it.
3. Turn Scroll to the WAV file. Press Open / Load.

### 6.2 Record audio into Grit

1. Put Grit In as an insert effect on the track you want to record. For an external source, use an audio track
   with input monitoring on.
2. Put Grit on a plugin track.
3. On Grit, go to SAMPLE > INPUT.
4. Set Threshold. Set it to "At once" to start at once.
5. Press Record.
6. Play the source.
7. Press Record again to stop.

The recording becomes the sample. Grit saves it as `Grit Samples/Rec 001.wav` (the number goes up).

### 6.3 Play live audio through the voices

1. Put Grit In on the source track, as in 6.2.
2. On Grit, go to SAMPLE > INPUT.
3. Turn Input Level up.
4. Select Voices. Hold keys to open the input into the resonator, filter and envelopes.
5. Select Direct to send the input straight into the effects chain.
6. On Grit In, set Thru to Off to hear the track only through Grit.

### 6.4 Edit a sample

1. Go to SAMPLE > EDIT.
2. Turn Start and End to set the selection.
3. Press an edit key (Trim, Cut, Silence, Reverse, Fade In, Fade Out, Gain).
4. Press Undo to take back the last edit.

### 6.5 Make a sample sound older

1. Go to SAMPLE > MACHINE.
2. Select a Machine.
3. Turn Rate down to lower the sample rate.
4. Turn Bits to set the word length.

### 6.6 Morph the sample into the oscillator

1. Go to ENGINES > MORPH.
2. Select a Mode: Mix, Splice or Spectral.
3. Select With: Oscillator or Wavetable.
4. Turn Morph.
5. To move Morph with each note, go to MOD > MODS 1-4. Set a slot to Mod Env (or Velocity) > Morph.

## 7. Limits

- Samples are mono. Stereo comes from Spread, Pan, the Lossy reverb and the vinyl noise.
- The file browser shows WAV files only.
- The audio from Grit In arrives one to two blocks late (3 to 6 ms at 128 frames).
- Grit draws its own two menus on MAIN. The MPC's own menu overlay shows empty rows for a third-party plugin (MPC OS 3.10.1.12).
  The parameter "Open List" tells which list shows. Do not automate it.
- Sample Rate changed in 0.3.0. Projects from 0.1 and 0.2 are converted on load (the same rate in Hz, at most the
  machine's own rate).
- On Windows, the computer build of Grit cannot read folders, so it plays no sample there. This does not apply to
  Linux or the MPC.

## 8. CPU

Measured on one core of a desktop PC (Ryzen 7 5800X3D):

| Load | CPU |
|---|---|
| 8 voices, sample and Mirage filter | 2.5 % |
| 8 voices, all engines, resonator and all effects | 6.2 % |

The MPC's processor is several times slower. The estimate is about 10 % of one core for a typical 8-voice program and
25 to 30 % with all functions on. This is not measured on an MPC. If a program uses too much CPU, decrease
Polyphony or Partials first. Spectral morph uses the most CPU in a voice.

## 9. Tests

`python tools/build_all.py` runs these checks on a computer:

- 591 DSP checks (`tests/dsp_test.cpp`): machine tuning and word length, false tones and treble of the converters, Record Gain and Speed, the SP-1200 outputs, filter slopes and peaks, stability at full
  resonance and drive, engine tuning, effects, voice stealing, loops, the input paths, all edit operations, Morph,
  Sample Rate, and 60 rounds of random settings.
- The SDK validator: 0 errors, 57 warnings, all intended: 56 are the pick-lists, which lie over the Q-Link
  frames when they open; one is the waveform's narrow columns, which are display only (a shield covers them).
- The SDK host simulator: Grit In 20 / 20. Grit 19 / 19 on Linux; on Windows one "silence" warning, because no
  sample can load there.

On Linux or WSL, `tools/check_linux.sh` adds the DSP checks under ASan/UBSan, an arm32 import check and 1210
end-to-end checks on the real plugin libraries.

The models come from datasheets, schematics and published measurements, not from recordings of the machines.
[MACHINES.md](MACHINES.md), [FILTERS.md](FILTERS.md) and [EFFECTS.md](EFFECTS.md) tell which values are sourced and
which are estimates.

## 10. Build

1. Clone Akai's MPC Plugin SDK.
2. Clone this repo into the SDK's `plugins/Grit` folder (or set `MPC_SDK` to the SDK's path).
3. Run `python tools/build_all.py` with a Python that has Pillow and numpy.

| Command | What it does |
|---|---|
| `python tools/build_all.py` | Parameters, programs, samples, DSP tests, both plugins (native, arm32, arm64), skin and previews, validation, host simulator, `dist/` zips |
| `python tools/build_all.py test` | Generated sources and DSP tests only |
| `python tools/build_all.py native` | The above and the native builds only |
| `tools/check_linux.sh` | Linux / WSL checks (after `build_all.py`) |
| `python tools/release.py` | Release zips and catalog files ([RELEASING.md](RELEASING.md)) |

`tools/spec.py` holds all parameters and pages. `gen_params.py` writes `src/gr_params.h`, `factory.py` writes
`src/gr_factory.h`, `make_content.py` writes `Content/Samples` (not kept in git) and `make_skin.py` writes `skins/`
and `docs/skin-preview/` over the panel pictures in `tools/chassis/`. To change the panel, edit `panel_geom.py`, run
`panel_paint.py` and bake it with Blender 5 (`blender -b -P tools/render_plates.py -- --all`). `tests/render_demo.cpp` plays every program into a WAV file. `tests/bench.cpp` measures the
voice. `tools/devshot.py` takes screenshots from the MPC; it needs the separate mpc-screen tool and the `MPC_HOST`
variable.

# Grit

Grit is a lo-fi sampler instrument for standalone Akai MPCs. Its companion effect, **Grit In**, sends a track's audio
to Grit.

![Grit, MAIN page](docs/screenshots/grit.png)

Grit plays one sample through a model of a vintage sampler's converter and filter. An oscillator, a wavetable
oscillator, an additive oscillator and a string / modal resonator play beside the sample. A chain of drive, crusher,
lossy (codec) and vinyl effects follows the voices.

| Part | What it does |
|---|---|
| Sample | 16 built-in samples, your WAV files, or a recording from Grit In. Mono, up to 23.8 s. |
| Machine | 14 sampler styles (Clean, Mirage-style, EPS-style, S950-style, MPC60-style, SP-1200-style and others). Each sets the sample rate, word length, pitch method and filters. |
| Engines | Oscillator with sub, wavetable (10 tables and Sample Scan), additive (up to 32 partials), resonator, Morph. |
| Filter | 9 filter models, each with low-pass, band-pass and high-pass. |
| Modulation | 2 LFOs, a mod envelope, 8 mod slots (13 sources, 26 destinations). |
| Grit | Drive, Crusher, Lossy, Vinyl Sim. |

Grit In is an insert effect with three controls: Level, Thru and Send.

Not affiliated with or endorsed by the makers of the original hardware.

## Requirements

- MPC OS 3.10.1 or later.
- On the MPC, set **Preferences > Enhancements (Beta) > Enable Enhancements** and **External Plugin Support** to on.
- Grit is an instrument. It does not run on the MPC Sample.
- Grit In is an effect. It runs on the MPC Sample as Knob FX (see below), but it has no use there without Grit.

## Install

### With the OpenMPC Plugin Manager

1. Install the [OpenMPC Plugin Manager](https://open-mpc.github.io/install.html) on the MPC.
2. Find Grit (id `grit`) and Grit In (id `grit-in`) in the catalog.
3. Select both, then press **Apply**. The MPC restarts once.

### By hand

1. Download `Grit-<version>-mpc-sdk.zip` and `Grit-In-<version>-mpc-sdk.zip` from the [Releases](../../releases) page.
2. Unzip them.
3. Copy `GreasyCratez - VST - Grit` and `GreasyCratez - VST - Grit In` into a folder named `VST2 Plugins` at the top
   of an MPC drive.
4. Restart the MPC.

Grit is in the plugin list as an instrument. Grit In is in the list of insert effects.

### Files that Grit writes

Grit keeps your samples, recordings and edits in a folder named `Grit Samples` at the top of the drive that holds
the plugin. Grit and Grit In share audio through a small file in `/dev/shm` (or `/tmp`).

## MPC Sample (Knob FX): Grit In only

1. Use MPC Sample firmware 1.4.0 or later.
2. Set **MIDI Config > Dev Enhancements (Beta) > Custom Plug-In Support** to on.
3. Install `GreasyCratez - VST - Grit In` on the microSD card in SD Card Access mode.

| Knob | Normal | With Shift |
|---|---|---|
| 1 | Level | (none) |
| 2 | Thru | (none) |
| 3 | Send | (none) |

Grit cannot run on the MPC Sample, so Grit In has nothing to send to there.

## Pages and Q-Links

Grit has 19 pages on six function keys. Each page puts its knobs in **columns of four**. Each column is one Q-Link
bank, from the left; the top Q-Link is the top knob. A red tab marks a Q-Link column, a white tab marks touch controls.
A grey key stays chosen and lights up yellow; a cream key acts once. [docs/MANUAL.md](docs/MANUAL.md) gives every
control.

| Page | Bank 1 | Bank 2 | Bank 3 | Bank 4 |
|---|---|---|---|---|
| MAIN > MAIN | Start, End, Sample Rate, Bits | Cutoff, Resonance, Env Amount, Drive (filter) | Drive, Crush Rate, Lossy Mix, Lossy Loss | Attack, Release, Vinyl Wow, Volume |
| MAIN > SETUP | Polyphony, Glide, Bend Range, Transpose | Master Tune, Width, Volume | | |
| SAMPLE > SAMPLE | Level, Start, End, Loop Start | Loop X-Fade, Root Key, Coarse, Fine | | |
| SAMPLE > EDIT | Start, End, Loop Start, Zoom | Fade Length, Gain | | |
| SAMPLE > LOAD | Scroll | | | |
| SAMPLE > MACHINE | Machine, Rate, Bits, Record Gain | Record Speed, SP-1200 Out | | |
| SAMPLE > INPUT | Input Level, Threshold | | | |
| ENGINES > OSC+WAVE | Osc Level, Shape, Coarse, Fine | Sub | Wave Level, Position, Coarse, Fine | |
| ENGINES > MORPH | Morph, Sample Level, Osc Shape, Wave Position | Osc Coarse, Osc Fine, Wave Coarse, Wave Fine | | |
| ENGINES > ADDITIVE | Level, Partials, Tilt, Odd / Even | Stretch, Partial Decay, Coarse, Fine | | |
| ENGINES > RESONATOR | Mix, Tune, Structure, Brightness | Decay | | |
| FILTER > FILTER | Cutoff, Resonance, Env Amount, Drive | Attack, Decay, Sustain, Release | Key Follow, Velocity | |
| FILTER > AMP | Attack, Decay, Sustain, Release | Velocity, Pan, Spread, Volume | | |
| MOD > LFO+ENV | LFO 1 Rate, LFO 1 Fade, LFO 2 Rate, LFO 2 Fade | Mod Attack, Decay, Sustain, Release | | |
| MOD > MODS 1-4 | Source 1-4 | Destination 1-4 | Amount 1-4 | |
| MOD > MODS 5-8 | Source 5-8 | Destination 5-8 | Amount 5-8 | |
| GRIT > CRUSH | Drive, Tone | Bits, Rate, Jitter, Mix | | |
| GRIT > LOSSY | Loss, Speed, Global, Verb | Freq, Filter, Gate, Verb Decay | | |
| GRIT > VINYL | Comp, Noise, Wow, Flutter | | | |

Grit In has one page, GRIT IN, with one bank: Level, Thru, Send.

In Program mode, the 16 Q-Links are the controls of MAIN > MAIN, in the same columns.

## Gallery

<img src="docs/skin-preview/Grit%20-%2003%20SAMPLE%20SAMPLE.png" width="400" alt="SAMPLE page"> <img src="docs/skin-preview/Grit%20-%2004%20SAMPLE%20EDIT.png" width="400" alt="EDIT page">
<img src="docs/skin-preview/Grit%20-%2006%20SAMPLE%20MACHINE.png" width="400" alt="MACHINE page"> <img src="docs/skin-preview/Grit%20-%2012%20FILTER%20FILTER.png" width="400" alt="FILTER page">
<img src="docs/skin-preview/Grit%20-%2018%20GRIT%20LOSSY.png" width="400" alt="LOSSY page"> <img src="docs/skin-preview/Grit%20In%20-%20GRIT%20IN.png" width="400" alt="Grit In page">

All pages are in [docs/skin-preview/](docs/skin-preview/).

## Tested on

From [tested.json](tested.json):

| Plugin | Version | Device | MPC OS | Date |
|---|---|---|---|---|
| Grit | 0.3.0 | MPC Key 61 | 3.10.1.12 | 2026-12-05 |
| Grit In | 0.2.0 | MPC Key 61 | 3.10.1.12 | 2026-12-05 |
| Grit | 0.3.2 | MPC Key 61 | 3.10.1.12 | 2026-12-14 |
| Grit | 0.3.3 | MPC Key 61 | 3.11.0.12 | 2026-12-17 |
| Grit In | 0.2.1 | MPC Key 61 | 3.11.0.12 | 2026-12-17 |
| Grit | 0.6.0 | MPC Key 61 | 3.11.0.12 | 2026-12-28 |

Grit 0.6.1 is tested on the MPC Key 61 (MPC OS 3.11). The engine has been measured on a computer, not compared with the original machines side by side. Grit In stays at 0.2.1. Not tested on a 64-bit MPC. CPU load on the MPC is not measured.

## Build from source

Clone [Akai's MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk), then clone this repo into its `plugins/Grit` folder.
Run `python tools/build_all.py` (needs Python with Pillow and numpy). [docs/MANUAL.md](docs/MANUAL.md) has the details.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT ([LICENSE](LICENSE)), for both plugins.

- The 16 built-in samples are synthesised by `tools/make_content.py`. They contain no recordings.
- The repo contains no samples, ROMs, firmware or code from any of the machines.
- The Ensoniq-style filter (`src/gr_filters.h`) uses the pole arithmetic of MAME's `es5506.cpp` (BSD-3-Clause,
  Aaron Giles). The CEM3328 values and the Mirage-style wiring come from the CEM3328 datasheet and the Mirage
  schematic, as worked out in MAME's `cem3328.cpp`, `va_vcf.cpp` and `enmirage.cpp` (BSD-3-Clause; tim lindner,
  m1macrophage, O. Galibert). No code is copied.
- SP-1200-style facts: the [libmd12](https://github.com/Mudb0y/libmd12) netlists (MIT) and Yeh / Nolting / Smith, "Physical and behavioral circuit
  modeling of the SP-12 sampler" (ICMC 2007). S950-style measurements: the Mz950 project (facts only; its AGPL code
  is not used).
- The modal resonator uses the method of Mutable Instruments Rings (MIT): a band-pass bank on a stretched partial
  series. It is written from the description, not ported.
- Lossy is written from the published behaviour of the Goodhertz / Chase Bliss Lossy and from the MPEG-1 Layer III
  scalefactor bands and quantiser. No codec or plugin source is used.
- The ladder filters use Zavalishin's zero-delay-feedback method ("The Art of VA Filter Design").
- Skin fonts: Barlow Semi Condensed, Titillium Web and Montserrat, SIL Open Font License
  ([tools/fonts/OFL.txt](tools/fonts/OFL.txt), [tools/fonts/OFL-TitilliumWeb.txt](tools/fonts/OFL-TitilliumWeb.txt),
  [tools/fonts/OFL-Montserrat.txt](tools/fonts/OFL-Montserrat.txt)).

Product names in this repo are trademarks of their owners. They only identify the style that a model follows.

## Your files without a touch screen

Put WAV files in `Content/Banks` inside the plugin folder. On SAMPLE > LOAD, turn **Bank** (the top knob of the second Q-Link
column; it is not drawn on the screen) to a file, and it loads at once. Added files? Turn the knob back to None and it looks again. Grit does not copy these
files and DELETE FILE leaves them alone. Updating the plugin replaces that folder, so keep a copy of your files.

## Changes

| Version | Changes |
|---|---|
| Grit 0.6.1 | A `Banks` folder inside the plugin folder, with a Bank knob on SAMPLE > LOAD, so your files load without a touch screen. Tested on the MPC Key 61 (MPC OS 3.11.0.12). |
| Grit 0.6.0 | (2026-12-28) DELETE FILE on SAMPLE > LOAD erases a recording, edit or loaded copy from `Grit Samples`. Press it twice: it asks first. A new recording or edit copy is shown on the LOAD page. Sound unchanged. 341 parameters. |
| Grit 0.5.0 | (2026-12-22) The sampler engine is rebuilt closer to the hardware. The converters no longer add false tones of their own (about 30 dB lower), and the S950, MPC60 and SP-303 styles get their treble back. New from schematics: the SP-1200's input filter, the MPC60's treble emphasis, the output filters of the EPS, EPS-16+ and FZ-1. New from measurements: the loudness curve of the Mirage's sound chip and the 32 loudness steps of the SP-1200. New controls on SAMPLE > MACHINE: Record Gain, Record Speed (sample a record fast, tune it down) and SP-1200 Out (outputs 6 to 3, and 1-2 with the filter that opens on each hit). Four new programs. Older projects open as before but will sound a little brighter and cleaner. 340 parameters. |
| Grit 0.4.0 | (2026-12-22) New screen design: a rendered panel in the colours of a 1984 sampling keyboard (charcoal, red stripe, green displays), the live waveform on the MAIN, SAMPLE, MACHINE and INPUT pages, and one touch key per machine, filter model, wavetable, spectrum and LFO shape. Q-Link banks are columns now; each bank has the same controls in the same order. Sound and parameters unchanged. |
| Grit 0.3.4 | (2026-12-21) Sounds mode tile and Track Edit icon added. Sound, parameters and Q-Links unchanged. |
| Grit 0.3.3, Grit In 0.2.1 | (2026-12-14) Six programs no longer lean left: ASR Strings, FZ Choir, EPS Brass, Scan Pad, Morph Choir and Vowel Strings were 2.4 to 5.9 dB louder on the left on a single note (with SPREAD on, the first voice always took the left side). Each got a measured PAN offset. Nothing else changed; the other programs measure centred. |
| Grit 0.3.2, Grit In 0.2.1 | (2026-12-12) Picking a preset in the MPC's PRESET menu now moves the knobs on the screen to the preset's values. Before, the sound changed but the knobs kept showing the old settings. Sound and parameters unchanged. |
| Grit 0.3.0 | Morph (Mix, Splice, Spectral) between the sample and the oscillator or wavetable. Pick-lists drawn by the skin. Sample Rate now goes down from the machine's own rate; older projects are converted on load. 337 parameters. |
| Grit 0.2.0 | Sample editor with waveform display, file browser for WAV files on all drives. 333 parameters. |
| Grit 0.1.0 | First version. 139 parameters. |
| Grit In 0.2.0 | The version that goes with Grit 0.3.0. |

# ST Sample

A drum sampler. Drop a kick, snare or any one-shot onto a pad, map the pad to a MIDI key (C1, D#2, whatever your
piano roll uses) and play it. Every pad holds up to **four samples** that you blend on an **XY pad**: layer a deep
kick with a punchy one and a click, then move the dot to find the mix. VST3 and AU instrument for macOS (Apple
Silicon + Intel), VST3 for Windows and Linux. Built on [st-shell](https://github.com/davidstokarski/st-shell).

![ST Sample](docs/screenshot.png)

**Download for macOS:** [ST-Sample-macOS.zip](https://github.com/davidstokarski/st-sample/releases/latest/download/ST-Sample-macOS.zip)
(see INSTALL.txt inside). The builds are ad-hoc signed. If macOS blocks them, run
`sudo find /Library/Audio/Plug-Ins ~/Library/Audio/Plug-Ins -name "ST Sample.*" -exec xattr -dr com.apple.quarantine {} +`.
It asks for your Mac password, which stays invisible while you type.

**Download for Windows:** [ST-Sample-Windows.zip](https://github.com/davidstokarski/st-sample/releases/latest/download/ST-Sample-Windows.zip)
On Windows (64-bit, VST3), extract the zip and run `Install.cmd`, or copy `ST Sample.vst3` to
`C:\Program Files\Common Files\VST3\`. The builds aren't code-signed yet: if Windows warns you, choose More info, then Run anyway.

**Download for Linux:** [ST-Sample-Linux.tar.gz](https://github.com/davidstokarski/st-sample/releases/latest/download/ST-Sample-Linux.tar.gz)
On Linux (64-bit Intel / AMD, VST3; Ubuntu 22.04, Debian 12, Fedora 36 or newer), extract the archive and run `./install.sh`,
or copy `ST Sample.vst3` to `~/.vst3/`.

## Features

- **16 pads**, each mapped to any MIDI note. Map with the note menu, by dragging or scrolling the note, with
  **Learn** (play a key on your controller), by clicking a key on the built-in keyboard while learning, or by
  dragging a pad from the list onto a key. Defaults follow the General MIDI drum map from C1.
- **Four layers per pad (A–D)** blended on an **XY pad**: equal-power weights, empty corners ignored, so a single
  sample plays at full level anywhere and layers cross-fade without a loudness dip.
- **Round robin**: switch a pad from **Blend** to **Round robin** and every hit plays the next layer on its own (A, B, C, D, then
  A again, empty ones left out), so repeated hits don't all sound the same. Load up to four takes of one drum. It starts over with
  A whenever the host starts to play, so a bounce sounds like the playback.
- Per layer: **Gain**, **Pitch** (±24 semitones), **Start** and **Length** (drag or scroll the handles on the waveform, or
  double-click one to type a time or a percentage; cuts fade so they never click), **phase invert**, **listen** (plays that
  layer on its own).
- Per pad: **Level** with **Pan** on its rim, **Velocity floor**, **One-shot / Gate** triggering, **choke groups**
  (closed hat chokes the open hat), mute, solo, rename, copy / paste.
- **Fine control** everywhere: Shift drags finely (knobs, notes, the handles on the waveform, the XY pad), a notch of the mouse
  wheel is 0.2 dB, or 0.5 % of the range, with Shift a quarter of it. Double-click types a value, Cmd-click (Ctrl-click on
  Windows and Linux) or Option-click (Alt-click) resets, right-click opens the menu, on the knobs as on the handles. The dot of
  the XY pad moves two ways, so there a double-click puts it back to the middle.
- **Load samples anywhere**: drop files on a pad, a waveform lane, a corner of the XY pad, a layer panel, a key, or the
  window; or click to browse. **‹ ›** on a sample (or the mouse wheel) steps through the files in its folder and plays
  each one, so auditioning a folder of snares is quick. WAV, AIFF, FLAC, MP3, Ogg (and M4A, CAF on the Mac).
- **19 built-in sounds** (kicks, snares, clap, rim, hats, toms, cymbals, shaker, cowbell), synthesised, plus three
  factory kits (ST Kit, Layer Lab, Boom Kit): it makes sound the moment you load it.
- Everything is part of the state: sessions, presets and A/B hold the kit (sample paths, names) and every setting;
  loading, clearing and pasting are undoable. A sample that isn't found keeps its slot and path (shown as missing).
- Sample-accurate MIDI, cubic interpolation, up to 64 voices with click-free stealing. Samples load on a background
  thread; the audio thread never allocates, locks or frees sample memory.

## Build

Expects `../st-shell` next to this repo (otherwise fetched from GitHub) and JUCE 9.0.5 in `../.st-deps/JUCE-9.0.5`
(otherwise fetched). Command Line Tools are enough.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Builds are copied to `~/Library/Audio/Plug-Ins/{VST3,Components}`. Validate the AU with `auval -v aumu Stsm StAu`.

Tests and UI snapshots:

```bash
cmake -S . -B build -DSTSAMPLE_BUILD_TESTS=ON && cmake --build build
./build/tests/StSamplePluginTests_artefacts/Release/StSamplePluginTests                     # engine, loading, state, stress
./build/tests/StSamplePluginTests_artefacts/Release/StSamplePluginTests --snapshot /tmp/snaps  # PNG renders of the UI
```

Release (universal build → zip with the .vst3 and .component): `scripts/release.sh` (see st-shell `docs/RELEASING.md`).

## Contributing

See the shared [contributor notes](https://github.com/davidstokarski/st-shell/blob/main/CONTRIBUTING.md) in ST Shell. All PRs to `main` need approval from @davidstokarski.

## License

Copyright © 2026 David Stokarski. ST Sample is free software under the
[GNU Affero General Public License, version 3](LICENSE) (`AGPL-3.0-only`), and so is every version published before the
license was added. Use it, change it and share it: whoever gets a copy from you, changed or not, gets the same
license and the source code. There is no warranty.

The license does not cover the names "ST Sample" and "Stokarski Studios" or the ST logo (its section 7e). Pass on unchanged
copies under them, but give a changed version a name and a logo of its own.

Built on [ST Shell](https://github.com/davidstokarski/st-shell) and [JUCE](https://juce.com) (both AGPL-3.0). All licenses of
parts by others:
[THIRD-PARTY-LICENSES.txt](https://github.com/davidstokarski/st-shell/blob/main/resources/licenses/THIRD-PARTY-LICENSES.txt).

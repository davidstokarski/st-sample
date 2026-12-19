# State fixtures

What the **released** ST Sample 0.1.1 saves, written by its own code (commit `2a4d4a5`, st-shell `7c03f80`). Never regenerate
them with new code: they stand for the sessions people already have. `../StateCompat.cpp` loads them
(`StSamplePluginTests --state-compat`, also part of the normal run).

| File | What |
|---|---|
| `<state>.state.gz` | the raw bytes of `getStateInformation` |
| `preset.stpreset.gz` | a user preset as saved by the header's Save button |
| `params.csv` | every parameter in order: ID, name, group, range, default, steps, choices, texts, texts typed back in |
| `values.csv` | every parameter's value after 0.1.1 loaded each state |
| `states.xml` | per state after loading: preset name, the `KIT` tree, pad names, notes and decoded layers, `uiState`; `EDITOR`: window size, selected pad, middle C and `uiState` once the old editor has been open; the factory presets |
| `renders.csv.gz` | the reference sound: hash, peak and RMS per 1024 samples and channel |
| `renders.f32.gz` | 8 x 256 samples of each render as floats (order: `renderSpecs()`, window, channel) |

| State | |
|---|---|
| `default`, `init`, `layer_lab`, `boom` | the factory kits; a new instance is `default` (ST Kit) |
| `sweep000`, `sweep037`, `sweep100` | every parameter at that percentage of its range |
| `dense` | every parameter away from its default, all 64 layers filled (silent: everything is muted) |
| `dense_audible`, `solo` | the same idea worth hearing: 8 voices, gates, chokes, inverts; then four soloed pads, one of them muted |
| `edited` | renamed pads (`&`, quotes, umlaut, kanji), changed and shared notes, cleared and replaced layers, an undone edit, a pasted pad, WAV / AIFF / FLAC files, a missing file, an unknown built-in sound, window at 125 % |
| `ab_a`, `ab_b` | saved while slot A / slot B is showing (a session only holds the slot that is showing) |
| `ui_small` | window at 60 %, last pad, middle C = C5, scrolled keyboard |
| `preset` | the session after saving the user preset |

The states expect their user files in `/tmp/st-sample-compat`; the test writes them (the same numbers every time) and leaves
them there. On Windows it puts the temp folder's path into the state first.

## Tolerances

Values: a millionth of the parameter's range. Sound: 1e-6 of full scale on optimised arm64 Mac builds, where today every block has
the same bits (the test prints how many). Elsewhere 1e-3, because the built-in sounds are synthesised and round differently: the
same code built for arm64 without fused multiply-add is up to 1.0e-4 off.

0.1.1 gives hosts "-5.36442e-07 st" as the text of an untouched pitch; those texts are left out of the comparison.

## A new release

Add its states next to these instead of replacing them. Writing them, with that release's source and its st-shell exported
(`git archive`) into folders of their own:

    cmake -S tests/fixtures/capture -B <dir> -G Ninja -DCMAKE_BUILD_TYPE=Release -DST_COPY_AFTER_BUILD=OFF \
          -DOLD_PLUGIN_DIR=<st-sample export> -DST_SHELL_DIR=<st-shell export> -DST_JUCE_DIR=<JUCE>
    cmake --build <dir> --target WriteFixtures
    HOME=<empty folder> CFFIXED_USER_HOME=<empty folder> <dir>/WriteFixtures_artefacts/Release/WriteFixtures <output folder>

The empty home keeps the preset it saves out of your own library.

# ST Sample — guide for agents

ST Sample is a drum sampler instrument (16 pads, 4 layers per pad, XY blend). It is built on the shared module in
`../st-shell` (https://github.com/davidstokarski/st-shell). Before changing anything, read the shell docs:

- `../st-shell/CLAUDE.md` — non-negotiables (design, real-time safety, native menus, verification)
- `../st-shell/docs/DESIGN.md`, `../st-shell/docs/ARCHITECTURE.md`, `../st-shell/docs/EXAMPLES.md`
- `../st-sat` is the reference plugin; `../st-dc` for the list sidebar, `../st-split` for glass panels.

Plugin-specific notes:

- Instrument: `st_add_plugin (... IS_SYNTH VST3_CATEGORIES Instrument Drum Sampler)` → AU type `aumu`
  (`auval -v aumu Stsm StAu`). No input bus; `isBusesLayoutSupported` accepts mono / stereo out.
- Parameters: `Source/Params.*` (IDs are permanent — never rename them). Per pad `p<n>_<suffix>`, per layer
  `p<n>_<a..d>_<suffix>`. `blendWeights` (XY → layer gains) and `velocityGain` live there and are shared by the
  engine and the UI. Note names: `notes::name / parse`, middle C octave is a UI preference (`uiState["middleC"]`).
- Kit: `Source/Kit.*`. The truth is `apvts.state`'s `KIT/PAD/LAYER` tree (source = absolute path or
  `factory:<name>`, pad `name`), so presets, A/B, sessions and undo carry it. `reconcile()` turns the tree into
  samples: decoding on the loader thread, install on the message thread, replaced samples kept in a graveyard and
  freed on the message thread once no voice holds them. Tests use `waitUntilLoaded()`.
- DSP: `Source/dsp/Engine.*` — voice pool, Hermite interpolation, start/length with fades at cut points, per-chunk
  gain ramps, choke groups, gate / one-shot, polyphony stealing. The audio thread only try-locks the sample table
  when a voice starts and copies `shared_ptr`s; it never frees sample memory. Offline-testable.
- Round robin (`p<n>_rr`, 0 = Blend, 1 = Round robin): `Engine::startVoice` picks one layer per hit, the next that holds a
  sample; listening to a single layer takes no turn; `followTransport` starts over when the host starts. The UI asks
  `getLayerWeights`, and `XYPad` shows four fields instead of the puck. New parameters go **behind all older ones, with a later
  version hint** (`createParameterLayout`): hosts save automation by order, `--state-compat` checks it.
- Built-in sounds: `Source/dsp/FactorySounds.cpp` (deterministic synthesis). Factory kits: `Source/FactoryKits.cpp`
  (presets with a `KIT` child; index 1 "ST Kit" is what a new instance loads, "Init" is the empty kit).
- UI: `Source/ui/PadList` (pads), `PadView` (selected pad: header, `WaveDisplay`, `XYPad`, Level / Velocity dials,
  `LayerPanel` x4; rebuilt per selection and cross-faded), `Keyboard` (MIDI map), `Footer`, `Style`. Components talk to
  the editor through `Services` (`ui/Common.h`).
- Look: the shell's silk style (`Theme::Style::silk`, set in `style::applyTheme`) on the graphite shared with ST EQ /
  ST Sat. One warm white accent for the selection, the pad's dials and the keys; the layer colours (A orange, B purple,
  C blue, D green, `layerColour`) only for things of that layer; red only for missing files. `Style` holds the fixed
  positions (`style::layout`), the backdrop (gradient, header strip and the glass of the four layer panels, rendered once
  per pixel scale) and `drawText` (text by baseline). Tabs are `st::paint::liftedTab`; their edge is 1 px inside the
  component. `PadDial` is the shell's dial knob with our own ring of 41 ticks (Pan) around Level. `WaveDisplay` (woven
  lanes, outlines from `ThreadWave`) and `XYPad` draw their own wells and panel edges inside their bounds.
  Needs st-shell 33257bd or newer (`st::StillPicture`).
- While drums play only lights, playheads and fading keys are drawn anew. The window is painted as one box around all of them, so
  what lies between is kept as pictures: `st::StillPicture` with a state that holds everything the picture depends on (pad list,
  keys, lanes, blend pad), `ui/StillComponent.h` for whole controls (dials, layer panels). Something new that moves goes through
  `Services::repaintMoved`, not `repaint`: on a Mac every further rectangle in a frame costs more than all of the drawing.
- Verify: `StSamplePluginTests` (engine, loading, undo, state, A/B, presets, block sizes, CPU, kept pictures: alone with
  `--pictures`), `StSamplePluginTests --load` (processor time while a groove plays the kit; options: `st_load.h` in the shell),
  `StSamplePluginTests --snapshot <dir>` (look at the PNGs), `auval -v aumu Stsm StAu`.
  Website videos: `StSamplePluginTests --usecases <dir> [scene ...]` (`tests/UseCases.cpp`, on the shell's
  `st_shell/testing/st_video.h`, a MIDI groove plays the kit): scenes layer-kick, tune-kit.
- Anything reusable belongs in st-shell, not here.

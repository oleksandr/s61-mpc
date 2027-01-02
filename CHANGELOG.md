# Changelog

The newest changes come first. Each heading links to its commit.

## January 2, 2027

### [Version 0.10.0](https://github.com/anthonytheinventor/s61-mpc/releases/tag/v0.10.0)

This release gives each keygroup its own insert effects, adds track and sequence tools, and wires the real MPC file-bridge that these and several earlier pages depend on.

### Real MPC file-bridge for Effects, Instruments, Browser, and Sound Settings

**Added**
- `lua/mpc_adapter.lua` now drives the real `mpc.*` calls behind `helper/effects.c` and `helper/instruments.c`'s file exchange: saving and loading a track's FX chain, browsing and loading instruments, samples, and presets, reading real pad and keygroup effect state, and stepping the Pad Mixer's Effects tab to a chosen keygroup. These pages called into the helper correctly before, but the helper had no way to reach the real MPC project without this bridge.
- A `dofile`-safe loader (`sandboxed_dofile`) replaces raw `dofile` for every file the helper hands to the script, so a file cannot run with the full Lua environment's privileges.
- The helper creates its exchange folder (`/tmp/s61fx`) at mode 0700, and refuses to use it if it already exists as a symlink, with the wrong owner, or writable by group or other.

### Keygroup insert effects

**Added**
- Each keygroup has an INSERTS page with its own four insert effects, their presets, on and off, and their settings, the same way a drum pad does. A Legacy keygroup's effects show in Track Edit. An Advanced keygroup's show in the Pad Mixer's Effects tab, one column per keygroup, and the MPC goes there and back by itself while an effect loads.

### Track, effect, and sequence tools

**Added**
- The list of tracks can duplicate the current track, copying its transpose, velocity, length, and color.
- A Sequence Tools menu (Shift + Clear on the Sequences page) names the sequence, copies it to a new one, adds it to the song, doubles or halves its length, inserts or deletes bars, copies bars, transposes the sequence or its notes, switches between the sequence's own tempo and the project's, opens the time signature window, and clears its notes or everything.
- An Arrange Tools menu (Shift + Clear on the Arrange page) works the same way: it inserts or deletes bars, copies bars, doubles or halves the length, transposes, switches the tempo, opens the time signature window, copies the arrangement to a new sequence, and clears it. The MPC shows its Next Sequence screen while a tool runs and returns to Arrange once it is done.
- A Project Tools menu (Shift + Clear outside the clip, arrange, sequence, and song pages, or Project in the clip or arrange tools) saves a new version, opens or starts a project through the existing Project Selector, opens the MPC's Audio Mixdown Export window, or opens Notes and automation.
- A Song Tools menu (Shift + Clear on the Song page) plays from the framed step, copies or removes it, names, exports, or clears the song, or turns it into one long sequence.
- "Look on the drives" opens a folder browser from the Project Selector, for a project kept outside the usual folders.

**Fixed**
- Interrupting a transpose leaves the sequence as it was.
- A tap sent to the MPC's own screen holds for two ticks before it releases, so the MPC registers it reliably.

## January 1, 2027

### Full-Parity Wave 1 & Wave 2 (MPC Live III & Complete C11 Pages)

**Added**
- Mandatory `mappings.script.AddCCToScript(0, cc)` registration for `CC 114/115/116` and 8×6 `clipMatrixAperture` configuration in `OnLoad()` (`kompleteKontrolS61Controls.lua`).
- MPC OS 3.11 C++ `userdata` compatibility helpers (`is_obj`, `is_callable`, `safe_field`) and `HandleTimer`-deferred project loading in `lua/mpc_adapter.lua`.
- Gen 2 MPC Live III `/synths` factory NVMe partition scanning (`/synths/Demos/Demos`, `/synths/Demos/Templates`, `/synths/Expansions`, `/synths/Synths`) across `instruments.c` and `library.c` (`find_plugins_in`), alongside `/nvme/MPC Documents`.
- 9-channel live stereo meters in `app_controller.c` (`APP_METER_CHANNEL_COUNT = 9`, `S_LEVEL + 0..8`) fed from 3-buffer `/dmabuf` capture via `levels_sink_t`.
- Full-parity C11 sound and arrange pages: `settings`, `matrix` (mod matrix), `letters` (on-screen keyboard), 7-row `tools` Project Selector (with Demos, Templates, Confirm New, and Memory Warning views) in `app_pages_sound.c`, and Step Sequencer (`steps`) plus piano roll slots in `app_pages_arrange.c`.
- ALSA key listener (`transport_alsa_poll_key_event`, `transport_alsa_try_subscribe_keys`) and `S61 Fixed Velocity` virtual MIDI port (`transport_alsa_set_fixed_velocity`) in `helper/transport_alsa.c`.

### Full-Parity New Architecture (Milestones 1–4)

**Added**
- `CC 114/115/116` XOR-checksummed MIDI CC downlink framing in `helper/transport_alsa.c` and `lua/transport_midi.lua` so Helper-to-MPC commands bypass MPC OS 3.11 dropping inbound SysEx to `HandleMIDISysex`.
- Full 28-message binary wire contract (`0x10..0x2E`) in `protocol/layouts.toml` generating `helper/protocol_layouts.h` and `lua/layouts.lua`, driving an 82 KB bundled Lua adapter (`kompleteKontrolS61Controls.lua`).
- `helper/app/app_backend.{h,c}` (with `test_app_backend.c`) bridging startup project scanning (`instruments.c` -> Project Selector on Select Project view) and `effects.c` actions into `app_controller_t`.
- Gen 2 (`/nvme`) and Gen 1 (`/media`) storage root support across `helper/effects.c`, `helper/instruments.c`, and `helper/library.c`.
- `luac -p` syntax checking in `make lint`, expanding verification to 17 strict C11 ASan/UBSan suites, 13 core modules in `make coverage` (92.1% line coverage), Lua 5.4 cross-checks, and 46 Python tests.

**Changed**
- Merged upstream `v0.9.3` (reduced MPC polling overhead, wide channel-strip meters, unplug idle throttling) and compiled `helper/screens.c` at `-O3`.

### Legacy TigerStyle Migration & Hardware Diagnostics (Phase 2, Tiers 1–3)

**Added**
- Framebuffer pixel-parser fuzz/totality PBT suite (`helper/test_fb_parsers_pbt.c`) testing `meters.c`, `wave.c`, `scale.c`, `window.c`, and `sequences.c` in both upright Gen 2 (`1280x800`) and rotated Gen 1 (`800x1280`) layouts under ASan/UBSan.
- File/JSON/XML/notes parser fuzz/totality PBT suite (`helper/test_file_parsers_pbt.c`, 8,500 cases).
- Typed `levels_sink_t` callback interface and `levels_get_stats()` capture diagnostics in `helper/levels.{h,c}`, wired into `helper/s61helper.c` alongside `s61helper --probe` one-shot hardware diagnostics.
- Injectable I/O ops and unit test suites for USB (`usb_io_ops_t`, `helper/test_usb.c` covering S61 `0x1620` & S49 `0x1610`), display bulk framing (`display_usb_ops_t`, `display_flush_once()`, `helper/test_display.c`), and explicit `screens_state_t` rendering (`helper/test_screens_pbt.c`, 27 pages × S61/S49 + fuzz determinism).
- Expanded `lua/mpc_adapter.lua` protocol parity for 8-track `STATE_MIXER`, 16 `STATE_QLINK`, `STATE_TIMELINE`, `STATE_SEQUENCE`, `PARAM_MONITOR` / `SEND_1..4`, and `SETUP_OPTION_SET` / `SETUP_OPTIONS_SYNC`.

**Fixed**
- Fixed slice over-read in `helper/library.c` (`unescape`) on truncated XML entities.
- Fixed untrusted track JSON assertion crash in `helper/notes.c` (`key < -1` rejected operationally).
- Fixed UBSan `length == 0` `memcmp`/`memcpy` and `page_clips` signed integer overflow in `helper/screens.c`.

### TigerStyle Core Hardening (Phase 1)

**Added**
- Single-source-of-truth binary payload layouts in `protocol/layouts.toml` generating `helper/protocol_layouts.h` and `lua/layouts.lua`, verified in CI by `tools/gen_protocol.py --check` and `tools/test_lua_protocol.py`.
- Validating page-state decoders (`helper/app/app_feed.{h,c}`) wiring `app_pages_sound`, `app_pages_arrange`, and `MSG_SETUP_OPTIONS_SYNC` into `app_controller_t`.
- Testable runtime & supervisor policy module (`helper/app/app_runtime.{h,c}`, `test_app_runtime`) with exponential backoff for transport/options errors, retryable boot-time ALSA init, and 256 KB bounded log rotation.
- `make coverage` (`tools/coverage.py`, gcov line/branch report + floor), zero-`malloc` ELF symbol gate in `tools/build.py`, and 70-line C function-length lint (`tools/check_c_style.py`).
- Four new property suites in `helper/test_properties.c` (daemon HID fuzz/knob wrap/drain liveness, controller semantics/idempotence, supervisor restart bounds, and options persistence round-trip; 35,100 total cases).

**Changed**
- Rebuilt `helper/test_sim.c` around the real `app_daemon` and `app_controller` using shared `protocol_layouts.h` wire layouts.
- Hardened `app_daemon_init` preconditions and ensured `app_daemon_step` flushes LEDs/screens even on transient transport errors.

### [Version 0.9.3](https://github.com/anthonytheinventor/s61-mpc/releases/tag/v0.9.3)

This release gives the MPC more time for its own screen and fixes the meters with wide channel strips.

### [Less work for the MPC](https://github.com/anthonytheinventor/s61-mpc/commit/30ac4b3)

**Changed**
- The S61 asks the MPC about a third fewer questions on drum tracks and less than half as many on plugin tracks. That leaves the MPC more time to draw its own screen.
- The script nearly stops while the S61 is unplugged, and catches up as soon as you plug it in again.
- The helper draws the S61's screens with about 40% less work.

## December 31, 2026

### [Meters with wide channel strips](https://github.com/anthonytheinventor/s61-mpc/commit/a0b34dc)

**Fixed**
- The meters on the S61 keep moving while the wide channel strips are open on the MPC's Main page, on all four tabs.
- The meter of the current track works while the MPC shows a single pad, a keygroup, or a return beside it.

### [Version 0.9.2](https://github.com/anthonytheinventor/s61-mpc/releases/tag/v0.9.2)

This release makes the MPC's screen smooth again and brings scale lights, the memory check, and the new job for **MIDI**.

### [Smooth screen on the MPC](https://github.com/anthonytheinventor/s61-mpc/commit/c2669d7)

**Fixed**
- The MPC draws its screen smoothly again while the S61 is connected. Version 0.9.1 slowed it down on drum tracks and some other tracks, and it stayed slow after you unplugged the keyboard.
- The S61 asks the MPC for less on every page, so the MPC has more time for its own screen.

### [Scale lights, memory check, and a new job for MIDI](https://github.com/anthonytheinventor/s61-mpc/commit/c7293e0)

**Added**
- The keys show the scale of your project in every Pad Perform layout, on plugin, keygroup, MIDI, and CV tracks. They follow while you change the root or the scale in Pad Perform.
- The S61 checks how much memory the samples of a project need before it opens one. If they may not fit, it asks first.

**Changed**
- **MIDI** opens the Sampler, and **Shift + MIDI** opens Sample Edit. MIDI Learn and List Edit are still in **Setup > Buttons**.

### [Version 0.9.1](https://github.com/anthonytheinventor/s61-mpc/releases/tag/v0.9.1)

This release brings the demo and template lists and the key lights that play along.

### [Demos and templates](https://github.com/anthonytheinventor/s61-mpc/commit/361d1fe)

**Added**
- The project list has a line for the demos and one for the templates that come with expansions. The right screen names the expansion.

**Changed**
- Your own projects come before the projects in expansions.

**Fixed**
- The project list finds your own projects on a card with thousands of folders, right after power-on.

## December 30, 2026

### [Key lights play along](https://github.com/anthonytheinventor/s61-mpc/commit/7aa2732)

**Added**
- The keys show the notes that the current track plays, from the arrangement and from clips. This works in every Pad Perform layout.
- On a drum track the keys show the pad colors dimly. A key lights up brightly when its pad plays, when you hit the pad, or when you press the key.

**Changed**
- **Key Mode** and **Keys show** work without the Chromatic layout. Chromatic adds the scale.
- **Keys show > Blue** follows the track too: your notes are violet, and the notes the track plays are green. Drum pads keep their colors.

### [Releases in Open MPC's format](https://github.com/anthonytheinventor/s61-mpc/commit/2c1e0c7)

**Added**
- Releases carry a zip for each MPC generation, with an installer for MPCs you reach over SSH.

**Changed**
- The folder is now called **Komplete-Kontrol-S61-MK2**.
- The helper needs GLIBC 2.35 instead of 2.38, to fit that format.

## December 29, 2026

### [Ready for a beta](https://github.com/anthonytheinventor/s61-mpc/commit/7e70be7e)

**Added**
- Setup and the helper's log show the version. This one is 0.9.0.
- The helper starts again by itself after a fault.
- The README and the manual tell how to copy the folder, how to update, and which projects helped.
- A form collects the details of a problem.

**Changed**
- The requirements name MPC OS 3.11.

**Fixed**
- The name of the instrument now always changes with the track on the Effects page and over plugin screens.
- The buttons above a copied MPC page, the knobs over a plugin screen, the encoder's frame on the Sequences page, and the name above a pad's effects always show the latest state.

### [New project](https://github.com/anthonytheinventor/s61-mpc/commit/07847600)

**Added**
- **Shift** + **Clear** has a line for a new project. It asks first, because this discards unsaved work.

**Changed**
- The Shift legend names the tools that **Shift** + **Clear** opens, without the word "Erase" in front.

### [The S49 MK2](https://github.com/anthonytheinventor/s61-mpc/commit/b44a1cf0)

**Added**
- The scripts support the Komplete Kontrol S49 MK2, with the same pages, buttons, knobs, and lights. The helper recognizes the model by itself.

**Changed**
- The MPC lists the keyboard as **Komplete Kontrol S49 / S61 MK2**.

### [The instrument's name](https://github.com/anthonytheinventor/s61-mpc/commit/02508d40)

**Added**
- On a plugin track, the Track page shows the name of the instrument above its preset. The name appears about a second after you first select the track.

### [Steady lists and pages](https://github.com/anthonytheinventor/s61-mpc/commit/353be3be)

**Fixed**
- The preset list on the Track page moves with the preset. It no longer goes blank while you scroll.
- The pages of a drum pad or keygroup keep their picture until the next pad is ready, waveform included.
- Ticks follow **Display Resolution** in the MPC's Preferences: 00 to 95, or 000 to 959.

### [One USB path for every MPC](https://github.com/anthonytheinventor/s61-mpc/commit/b639b7c8)

**Fixed**
- On Gen 2 MPCs, the helper now finds the S61 and takes over its buttons, lights, and screens.
- On an oscillator pad, **SEMI** stays on the same layer and counts every turn.

**Changed**
- The helper reads the S61 through the same USB files on every MPC. It keeps quick button presses while it's busy and rides out short USB errors.

### [Track pages first](https://github.com/anthonytheinventor/s61-mpc/commit/5fa249f)

**Changed**
- The knob pages have a new order: Track, Effects, Q-Links 1-8, Q-Links 9-16. The right screen names all four.
- The encoder selects tracks on the Q-Links pages. Push it to open the list of tracks.
- The Track page names what **Browser** and **Plug-in** open.
- **Track** returns to the Track page from the MPC's Main page.
- A drum kit opens on its sample page. The pages for layers 5-8 appear once one of those layers has a sound.
- **Plug-in** opens the effects on a track without an instrument.
- A new plugin or keygroup track opens its list by itself.

**Added**
- Hold **Quantize** and turn the encoder to set the swing.
- **F2-F5** pick the mode in the Q-Links window.

**Removed**
- The Perform page. Its knobs are on other pages.

**Fixed**
- Sequence tools stay with the sequence they started on when another one starts to play.
- Picking or queuing a sequence waits until the MPC has finished a tool.
- The notes page starts a new undo history after a change from elsewhere.
- A new sequence name appears once the MPC has drawn it.

## December 28, 2026

### [Q-Links in Screen mode](https://github.com/anthonytheinventor/s61-mpc/commit/f194b9c)

**Added**
- The S61 switches the MPC's Q-Links to Screen mode when a control needs it, such as the loop, the input of an audio track, or a plugin's settings.

**Fixed**
- The message about a new sequence fits on the screen.
- A sequence tool stops cleanly when the MPC interrupts it.

### [Samples, names, and the MPC's own pages](https://github.com/anthonytheinventor/s61-mpc/commit/6c990e2)

**Added**
- Load samples from any drive into drum pads and keygroups. Keygroups have their own SAMPLE page.
- Insert effects for drum pads, with their presets and settings.
- Names for tracks, returns, submixes, and outputs.
- The MPC's Browser, Sampler, Sample Edit, List Edit, and Looper on the S61's screens.
- A list of projects at power-on.
- The MPC's import question for projects from MPC 2.
- Any button or knob on the S61 wakes a dimmed MPC screen.

**Changed**
- The README has four pictures, and the full reference is in [docs](docs/controls.md).

### [Sequences, songs, and drum pads](https://github.com/anthonytheinventor/s61-mpc/commit/51d7357)

**Added**
- Sequences (**Instance**): pick, queue, name, copy, and edit sequences.
- Song (**Shift** + **Instance**): build a song from your sequences.
- Drum pad pages with waveforms, oscillators, layers, and envelopes, and a list of effects for each Drum FX slot.
- Duplicate and delete clips, and make a new row from the clips that play.
- Insert, delete, double, and halve bars on the Arrange page.
- A list of tracks with the state of each one.
- Undo says what it took back.

**Changed**
- **Scene** opens Arrange, and **Shift** + **Scene** opens the clips.
- **Pattern** opens the notes, and **Shift** + **Pattern** opens the Step Sequencer.

**Fixed**
- The sound pages stay open when the MPC takes long to save.

## December 27, 2026

### [Arrangement, notes, and plugin settings](https://github.com/anthonytheinventor/s61-mpc/commit/ba5aea3)

**Added**
- An Arrange page with the loop, punch points, song length, and playhead.
- A Notes page that edits notes and automation.
- Every setting of plugins, effects, drum pads, and keygroups, with envelopes and the mod matrix.
- A copy of the plugin's screen that you control from the S61.
- The master, outputs, returns, and submixes on the Mixer page, with their insert slots.
- Lists of drum kits, clip tools, and project tools.
- Blue key lights.

**Changed**
- **Fixed Vel** plays the S61's keys at full velocity.

**Fixed**
- A note keeps its modifiers when you move it.

### [Track types and Quantize](https://github.com/anthonytheinventor/s61-mpc/commit/4bd8ef6)

**Added**
- Change a track's type or remove a track on the Track page. Undo takes either one back.
- The encoder sets division, triplet, on/off, swing, and strength in the Quantize window.
- Names and types for add-on effects in the effects list.

**Changed**
- On the Track page, tilt the encoder left or right to move between the track, its type, and its preset or keygroup.
- The **+ Track** button lights up.

### [Instruments and keygroups](https://github.com/anthonytheinventor/s61-mpc/commit/0f0aaa3)

**Added**
- Push the encoder on the Track page to pick a synth, a DrumSynth, or your own VST instrument, with its presets.
- Pick keygroups from expansions, MPC Documents, and every drive. The track keeps its volume, pan, sends, monitor setting, color, and effects.

### [One rule for the encoder](https://github.com/anthonytheinventor/s61-mpc/commit/66d184a)

**Added**
- A white frame and white lights show that the encoder works the S61's screens. Red lights show that it works the MPC.
- Rest a finger on the encoder to see what turn, push, and tilt do.
- **Shift** gives the encoder to the MPC on every page.

### [Monitoring, one track, and effects](https://github.com/anthonytheinventor/s61-mpc/commit/05dc24b)

**Added**
- A Monitor row on the Mixer page.
- A Track page with the settings and the meter of the current track.
- An Effects page that loads the track's four effects, switches them on and off, and picks their presets.

## December 26, 2026

### [A deeper mixer](https://github.com/anthonytheinventor/s61-mpc/commit/495837f)

**Added**
- The knobs move volume, pan, or sends 1-4 on the Mixer page and in Clip Launch. Tilt the encoder up or down to pick the row.
- The encoder selects tracks on the Mixer page.
- Returns, outputs, and submixes follow the last tracks.
- **Shift** and an encoder push stop all clips in Clip Launch.

### [First version](https://github.com/anthonytheinventor/s61-mpc/commit/d289b3a)

- The S61's knobs, buttons, lights, encoder, and touch strip control a standalone MPC.
- Both of the S61's screens show what the MPC is doing.

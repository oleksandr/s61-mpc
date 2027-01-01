# Architecture

This document explains why we changed the S61/S49 MK2 `v0.9.3` architecture and what changed. It also shows how the system operates on Akai MPC Gen 1 (`armv7`) and Gen 2 (`aarch64`).

## Why We Changed the Architecture

The original controller script placed over 17,000 lines of UI state, layout logic, and protocol code inside Lua inside the MPC audio host process. That design created four operational problems:

1. Heavy Lua execution ran inside the real-time MPC audio host.
2. The Lua UI state machine could not run in automated host tests without an MPC.
3. Unbounded allocations and global state in C helpers created crash and memory risks on embedded hardware.
4. Developers duplicated protocol message layouts by hand across Lua and C.

Live ABI probing on MPC Live III (`/usr/bin/MPC`) also showed that MPC hides Lua C-API symbols (`lua_pushstring`, `lua_tolstring`, `luaL_setfuncs`). A native `luaopen_*` C module cannot link into MPC directly.

## What Changed

We moved the controller state machine, LED engine, options storage, and protocol codec into a zero-`malloc` C11 daemon (`s61helper` / `s61helper64`). We reduced the Lua script to a thin adapter.

| Component | Before | After |
| --- | --- | --- |
| Lua controller script | 17,500+ lines of UI state and rendering logic | Thin 90 KB Lua bundle (`lua/*.lua`) |
| State machine and pages | Lua inside MPC process | Native C11 (`helper/app/*.c`) in a separate process |
| Wire protocol | Ad-hoc MIDI CC and file exchange | Shared 28-message `protocol/layouts.toml` (`0x10..0x2E`) generating C and Lua |
| Transport framing | One-way SysEx and raw Note/CC | MPC to Helper 7-bit SysEx (`F0 7D S61 ... F7`), and Helper to MPC `CC 114/115/116` with XOR checksum |
| Memory model | Dynamic libc heap allocations | Static bounded buffers (zero-`malloc` ELF gate) |
| Hardware I/O | Direct globals (`usb.c`, `display.c`, `levels.c`) | Injectable interfaces (`usb_io_ops_t`, `display_usb_ops_t`, `levels_sink_t`) |
| Verification | Manual hardware tests plus 6 legacy tests | 17 ASan/UBSan C suites, 92.1% core line coverage across 13 modules, Lua 5.4 and 46 Python tests |

## How the System Works

```text
+-----------------------------------+       ALSA Sequencer (SysEx v1)       +------------------------------------+
| Akai MPC Host Process             | <-----------------------------------> | s61helper / s61helper64 (C11)      |
|                                   |         port: "S61 Controls"          |                                    |
|  kompleteKontrolS61.lua           |                                       |  transport_alsa.c (dlopen ALSA)    |
|    -> loads libs61launch*.so      |                                       |  protocol.c (7-bit SysEx codec)    |
|                                   |                                       |  app_daemon.c + app_runtime.c      |
|  kompleteKontrolS61Controls.lua   |                                       |  app_controller.c + app_feed.c     |
|    -> polls mpc.* state deltas    |                                       |  app_lights.c + app_options.c      |
|    -> executes mpc.* commands     |                                       |  app_backend.c -> instruments/fx   |
+-----------------------------------+                                       |  screens.c -> display.c -> USB EP3 |
                                                                            |  usb.c <-> S49/S61 HID (/dev/bus)  |
                                                                            +------------------------------------+
```

### 1. Startup and Process Isolation

1. MPC loads `kompleteKontrolS61.lua` when you connect an S49 MK2 or S61 MK2.
2. The script loads `libs61launch.so` (Gen 1 `arm32`) or `libs61launch64.so` (Gen 2 `aarch64`) with `package.loadlib`.
3. The library constructor marks the helper executable, removes `LD_PRELOAD`, and starts `s61helper` or `s61helper64` with `--detach`.
4. The helper acquires `/tmp/s61helper.lock`, starts a supervisor process, and isolates all crashes from the MPC audio process.

### 2. Transport and Shared Protocol

1. `helper/transport_alsa.c` loads `libasound.so.2` at runtime with `dlopen` and opens the `S61 Controls` sequencer port.
2. `transport_alsa.c` also runs an ALSA key listener and exposes the `S61 Fixed Velocity` virtual MIDI port.
3. `protocol/layouts.toml` defines 28 binary payloads (`0x10..0x2E`) once. `tools/gen_protocol.py` generates `helper/protocol_layouts.h` and `lua/layouts.lua`.
4. `lua/mpc_adapter.lua` polls `mpc.*` state deltas and sends 7-bit SysEx frames (`F0 7D S61 ... F7`) to the helper.
5. `lua/mpc_adapter.lua` guards C++ `userdata` objects on MPC OS 3.11 with `is_obj`, `is_callable`, and `safe_field`.
6. `lua/mpc_adapter.lua` defers project loading to `HandleTimer` so MPC OS 3.11 completes popup teardown safely.
7. `helper/transport_alsa.c` sends commands back to MPC with 7-bit CC framing (`CC 114` start, `CC 115` data, `CC 116` XOR checksum).
8. `kompleteKontrolS61Controls.lua` registers `CC 114/115/116` through `mappings.script.AddCCToScript(0, cc)` in `OnLoad()` so MPC OS 3.11 delivers inbound frames.
9. `app_controller.c` and `app_feed.c` check every payload before changing state. `lua/transport_midi.lua` reassembles `CC 114/115/116` frames and runs `mpc.*` commands.

### 3. Native C11 Pages and Hardware I/O

1. `app_controller.c` implements Track, Mixer (with 9-channel live stereo meters), Q-Links, Clips (8x6 `clipMatrixAperture`), and Setup.
2. `app_pages_sound.c` implements Effects, dual-pane Browser, 7-row `tools` Project Selector, `settings`, `matrix`, and `letters`.
3. `app_pages_arrange.c` implements Arrange, Notes, Sequences, Song, and the Step Sequencer (`steps`).
4. `helper/usb.c` opens the keyboard through `/dev/bus/usb` on Gen 1 and Gen 2 MPCs (Gen 2 has no `/dev/hidraw`).
5. `usb.c` identifies S61 MK2 (`0x1620`, 61 keys) and S49 MK2 (`0x1610`, 49 keys) from USB product IDs.
6. `app_lights.c` tracks dirty button, encoder, touch-strip, and key-light states and flushes only changed HID reports.
7. `screens.c` (compiled at `-O3`) draws `screens_state_t` slots to RGB565 frames. `display.c` sends changed rectangles to USB endpoint `0x03`.
8. `levels.c` reads 3-buffer `/dmabuf` frames through `levels_sink_t` for live metering and exposes counters through `levels_get_stats()`.
9. `effects.c`, `instruments.c`, and `library.c` scan Gen 1 (`/media`) and Gen 2 (`/nvme/MPC Documents`, `/synths`) storage paths.
10. On Gen 2 MPC Live III, scanners index `/synths/Demos/Demos`, `/synths/Demos/Templates`, `/synths/Expansions`, and `/synths/Synths`.
11. `app_backend.c` connects startup project scanning (`instruments.c`) and `effects.c` actions to `app_controller.c`.

## Safety and Testability Rules

The refactored core follows TigerStyle engineering rules:

- Every C function is at most 70 lines (`make lint` checks all 13 core C files and runs `luac -p`).
- Every production binary passes the zero-`malloc` ELF symbol gate and `GLIBC <= 2.31` check (`make verify`).
- All external I/O boundaries (`transport_t`, `usb_io_ops_t`, `display_usb_ops_t`, `levels_sink_t`, `app_runtime_ops_t`) accept test doubles on the host.
- Running `s61helper64 --probe` (or `s61helper --probe`) prints a one-shot diagnostic report for architecture, USB model, ALSA port, and framebuffer status without taking over the keyboard.

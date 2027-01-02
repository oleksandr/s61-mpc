# How it works, building, and troubleshooting

For a concise overview of why we moved the state machine from Lua to native C11 and how the components connect, see [docs/architecture.md](architecture.md).

## How it works

The S61 talks over USB in several ways. Its MIDI port carries the keys, wheels, and pedals. Its HID interface carries the buttons, knobs, encoder, touch strip, and lights, and a bulk interface carries the screens. MPC controller scripts reach only the MIDI port, so a small helper program bridges that gap.

The S49 MK2 works the same way. `kompleteKontrolS61.ini` lists the port names of both keyboards, and the helper tells them apart by their USB product number: `0x1620` for the S61, `0x1610` for the S49. The table `models` in `helper/usb.c` holds the number of keys and the names.

### Core & Legacy Components

| Part | Role |
| --- | --- |
| `kompleteKontrolS61.ini` / `.lua` | Controller script for the S61's MIDI port. Handles the knob pages and starts the helper on load. |
| `kompleteKontrolS61Controls.ini` / `.lua` | Controller script for the helper's port. Handles the buttons, lights, encoder, touch strip, and options, and tells the helper what the screens show. |
| `helper/s61helper.c` | Reads the S61's HID reports and sends them as MIDI on an ALSA port named **S61 Controls**. Sets the lights from the messages the scripts send back. |
| `helper/usb.c` | Opens the S61 through the USB device files in `/dev/bus/usb`, the same way on every MPC. |
| `helper/screens.c` | Draws the pages (compiled at `-O3`). `screens.h` lists every text they use. |
| `helper/display.c` | Sends the pages to the S61's screens, only the parts that changed. |
| `helper/meters.c`, `levels.c` | Read the levels from the meters the MPC draws on its own display. |
| `helper/wave.c` | Reads the waveform of a sample from the MPC's display. |
| `helper/sequences.c` | Reads the names, bars, and steps on the MPC's Next Sequence and Song screens. |
| `helper/notes.c` | Reads the notes and automation of a clip or the arrangement. |
| `helper/window.c` | Copies the MPC's windows and plugin screens to the S61. |
| `helper/effects.c` | Reads and changes the files that the MPC saves a track's effects to, and lists effects, presets, and racks. |
| `helper/instruments.c` | Lists instruments, their presets, and keygroups. |
| `helper/library.c` | Finds plugins and their presets on the MPC's drives. The two lists share it. |
| `helper/s61launch.c` | A tiny shared library that starts the helper as a separate process. |

### Modular Native Architecture (TigerStyle Refactor)

To minimize Lua overhead inside the MPC audio host and make all UI/protocol logic unit-testable without hardware, the codebase includes a modular, zero-`malloc` C11 architecture with an encapsulated transport boundary:

| Module | Role |
| --- | --- |
| `lua/protocol.lua`, `lua/transport_midi.lua`, `lua/mpc_adapter.lua` | Thin Lua 5.4 bridge (`90 KB` bundled as `kompleteKontrolS61Controls.lua`) using 7-bit SysEx uplink (`F0 7D S61 ... F7`), `CC 114/115/116` XOR-checksum downlink registered via `mappings.script.AddCCToScript(0, cc)` in `OnLoad()`, MPC OS 3.11 C++ `userdata` guards (`is_obj`, `is_callable`, `safe_field`), `HandleTimer`-deferred project loading, and 8×6 `clipMatrixAperture`; bundled by `tools/bundle_lua.py`. |
| `helper/s61_assert.h` | Always-on `s61_assert()` invariants (never stripped by `NDEBUG`) and compile-time `S61_STATIC_ASSERT`. |
| `helper/protocol.h` / `.c` | Shared v1 binary message IDs and 7-bit MIDI SysEx codec (byte-for-byte matched with `lua/protocol.lua`). |
| `helper/transport.h` | Transport-agnostic message-framed interface (`init`, `close`, `poll_fd`, `recv`, `send`). |
| `helper/transport_alsa.c` | Hardened ALSA Sequencer backend with multi-chunk SysEx uplink reassembly, `CC 114/115/116` XOR-checksum downlink framing, ALSA key listener, `S61 Fixed Velocity` virtual MIDI port, and runtime `dlopen("libasound.so.2")` (zero link-time ALSA `.so` dependency). |
| `helper/transport_mem.c` | Static bounded in-memory ring-buffer backend for host simulation and property-based testing. |
| `helper/app/app_options.h` / `.c` | Setup tabs/options model, atomic `options.txt` persistence, and binary sync codec. |
| `helper/app/app_lights.h` / `.c` | Dirty-checked button, encoder ring, touch-strip, and S49/S61 key-light engine. |
| `protocol/layouts.toml`, `tools/gen_protocol.py` | Single source of truth for all 28 message payload layouts (`0x10..0x2E`); generates `helper/protocol_layouts.h` and `lua/layouts.lua`. |
| `helper/app/app_feed.h` / `.c` | Validating decoders wiring sound/arrange page state messages (`0x20..0x27`) into `app_controller_t`. |
| `helper/app/app_controller.h` / `.c` | Core Track, Mixer (with 9-channel live stereo meters from 3-buffer `/dmabuf` capture), Q-Links, Clips (8×6 `clipMatrixAperture`), Setup, Sound, and Arrange state machine with decoupled slot rendering. |
| `helper/app/app_pages_sound.h` / `.c` | Effects slots, dual-pane browser (`fxlist`/`plugins`/`keygroups`/`kits`), 7-row `tools` Project Selector (with Demos, Templates, Confirm New, and Memory Warning views), 8-knob Sound page, `settings`, `matrix`, and `letters`. |
| `helper/app/app_pages_arrange.h` / `.c` | Arrange timeline, Notes piano roll, Sequences, Song steps, and Step Sequencer (`steps`). |
| `helper/app/app_backend.h` / `.c` | Bridges startup project scanning (`instruments.c` across Gen 1 `/media` and Gen 2 `/nvme/MPC Documents` + `/synths/{Demos/Demos,Demos/Templates,Expansions,Synths}`) and `effects.c` / `library.c` actions into `app_controller_t`. |
| `helper/app/app_daemon.h` / `.c` | Transport-agnostic daemon runtime tying HID `0x01`/`0x02` parsing, bounded receive draining, slot rendering, and LED flushing together. |
| `helper/app/app_runtime.h` / `.c` | Testable USB/event-loop runtime, exponential backoff, and supervisor restart policy used by `s61helper.c`. |

The helper comes in two builds: `libs61launch.so` and `s61helper` for 32-bit MPCs, and `libs61launch64.so` and `s61helper64` for 64-bit MPCs. The MPC loads whichever matches it.

The helper takes over the controls in the keyboard's memory only, and gives them back when it stops. It never writes the keyboard's settings or firmware.

## Building the helper

### Recommended: `mise` + `make` + `zig cc`

Install the project toolchain with [mise](https://mise.jdx.dev) (using [mise.toml](../mise.toml)):

```sh
mise trust && mise install
```

Works the same on Linux and macOS: ALSA and the Linux `usbdevfs` headers the C sources need are vendored (`third_party/alsa-include`) or reused from zig's own bundled sysroot, never a host system path, so nothing extra needs installing for `make build`/`make test`/`make verify`. `make coverage` is the one exception: it needs real GNU gcov for its `--json-format` output, which macOS's own `gcc`/`gcov` (clang aliases) don't support, so run `brew install gcc` first there.

Build both MPC generations (Gen 1 `arm-linux-gnueabihf.2.31` / `cortex_a17` and Gen 2 `aarch64-linux-gnu.2.31` / `cortex_a55`) and verify ELF/GLIBC compliance with zero files copied from an MPC:

```sh
mise exec -- make build
mise exec -- make verify
```

`tools/build.py` cross-compiles both targets with zero files copied from an MPC (compiling `screens.c` at `-O3`, loading ALSA dynamically via `dlopen("libasound.so.2")` inside `transport_alsa.c`), applies `-fvisibility=hidden` + `--gc-sections` + `tools/exports.map` to `libs61launch*.so`, enforces the zero-`malloc` ELF symbol gate, and verifies version sync and `GLIBC <= 2.31`. You can also pass `TOOLCHAIN=gcc` if you prefer GNU cross-compilers.

## Testing

Run static lint checks across Python tools (`ruff check` + `ruff format --check`), C function lengths (`<= 70` lines across the 13 core C files), shell scripts (`shellcheck`), and Lua syntax (`luac -p`):

```sh
mise exec -- make lint
```

Run the full TigerStyle test suite (17 strict C11 `-Wall -Wextra -Werror -Wpedantic -Wshadow -fsanitize=address,undefined` binaries including `test_app_backend`, the 10,000-tick real-daemon deterministic simulator `test_sim`, 35,100-case core PBT suite `test_properties`, framebuffer parser fuzz suite `test_fb_parsers_pbt`, file/JSON/XML/notes fuzz suite `test_file_parsers_pbt`, S61/S49 USB suite `test_usb`, display framing suite `test_display`, and 27-page screen renderer PBT suite `test_screens_pbt`, plus layout sync check, live Lua 5.4 cross-checks, Lua bundle verification, and 46 Python unit tests):

```sh
mise exec -- make test
```

Measure gcov line and branch coverage across the 13 TigerStyle C core modules (`protocol`, `transport_mem`, `usb`, `display`, and `helper/app/*` including `app_backend`, currently 92.1% line coverage and enforcing the minimum line-coverage floor):

```sh
mise exec -- make coverage
```

## Remote Deployment & ABI Probe

Discover standalone MPCs on the local network, probe Lua C-ABI symbol exports, or deploy over SSH (preserving `options.txt` and `samples.txt`):

```sh
make discover
make probe-abi HOST=<mpc-address>
make deploy-dry HOST=<mpc-address>
make deploy HOST=<mpc-address>
```

## Fonts, Manual, and Releases

- **Embedded screen fonts**: `helper/make_fonts.py` writes `helper/font_data.h` from Titillium Web TTF files.
- **User manual (HTML & PDF)**: `make manual` (uses `uv run --with pillow` and headless Chrome/Chromium/Edge; `make manual-html` skips PDF generation).
- **Release zips**: `tools/make_release.py` packs a zip for each MPC generation from the last commit in [Open MPC's format for controller scripts with a helper](https://github.com/open-mpc/mpc-vst-plugins/blob/main/docs/ADDINS.md):

```sh
python3 tools/make_release.py dist --packager ../mpc-vst-plugins
```

## Troubleshooting

**Script errors.** Watch the MPC's log over SSH while you reload the scripts:

```sh
ssh root@<mpc-address> journalctl -f
```

**Helper problems.** The helper logs to `/tmp/s61helper.log` on the MPC. A healthy log shows the sequencer port opening, the version, the USB device the helper reads, **controls taken over**, and the time the first picture took. After a fault, a second process starts the helper again. You can also run `./s61helper64 --probe` (or `./s61helper --probe` on Gen 1) over SSH for a one-shot diagnostic report of binary arch, detected S49/S61 USB model, ALSA sequencer port, and framebuffer capture stats without taking over the keyboard.

**The version.** `helper/version.h` and `BUNDLE_VERSION` in `kompleteKontrolS61Controls.lua` hold the same number. `make verify` compares them, and the Setup page tells when a running helper has another version than the scripts.

**The scripts stop loading after an MPC crash.** The MPC turns enhancements off when it restarts from a crash. Turn on **Enable Enhancements** and **Unverified Controller Scripts** again.

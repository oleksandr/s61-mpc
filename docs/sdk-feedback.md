# Feedback for inMusic/Akai: undocumented MPC SDK behavior used by s61-mpc

s61-mpc drives a standalone MPC from a Native Instruments Komplete Kontrol S61/S49 MK2 - every
screen, knob, button, the touch strip, and the key lights - using a controller script built
against the public [inMusic MPC SDK](https://github.com/inmusic-software/mpc-sdk) (MPC 3.11,
scripting interface 1.0). Getting full parity with the hardware required relying on nine behaviors
the SDK documents differently, doesn't mention, or explicitly says isn't available. This lists them
for inMusic/Akai to confirm, correct, or formally adopt.

Every claim below was checked against the current text of `docs/api-reference.md`,
`docs/lua-environment.md`, `docs/controller-scripting-guide.md`, and `docs/script-lifecycle.md` in
`inmusic-software/mpc-sdk`, not against memory of older MPC versions.

## How the pieces fit together

```
Komplete Kontrol S61/S49 MK2
   |  raw /dev/bus/usb, vendor HID parsed from scratch          <-- no SDK coverage (2.2)
   v
s61helper(64)  (native C11 process; not part of the MPC SDK)
   |  started by package.loadlib(path, "*")'s ELF constructor   <-- contradicts sandbox docs (1.1)
   |  side effect, not any documented process API
   v
MPC host process
   +-- Sandboxed Lua interpreter (kompleteKontrolS61.lua, kompleteKontrolS61Controls.lua)
   |     base/string/table/math/package/debug only; docs also say no coroutine (but see 1.2)
   |     <-> s61helper over a virtual ALSA port "S61 Controls":                <-- documented
   |         SysEx up, CC 114/115/116 (XOR checksum) down                          pieces, used
   |                                                                               as process IPC
   |                                                                               (4.1)
   +-- MPC engine + framebuffer (mpc.* objects, C++ userdata; on-screen pixels, audio levels)
         <-> s61helper via mmap of memfd:fakedrm/dmabuf (levels) and pixel-diff  <-- no SDK
             screen reads (state with no mpc.* getter)                              coverage (2.1, 2.3)
```

## 1. The sandbox can be escaped with a documented function

### 1.1 `package.loadlib(path, "*")` runs native code and spawns a process - contradicts the docs

`controller-scripting-guide.md` says the script "runs in a sandboxed Lua environment with only the
`base`, `string`, `table`, `math`, `package` and `debug` standard libraries available" and that
without `io`/`os` "scripts cannot read files or query the system clock directly." That holds for
Lua-level calls, but `kompleteKontrolS61.lua:85` calls `package.loadlib(library_path, "*")` to
dlopen a same-folder `.so`. Passing `"*"` (standard Lua, not MPC-specific) makes Lua link the
library without calling any symbol - but the dynamic loader still runs the library's ELF
constructor, and that constructor (`helper/s61launch.c`) strips `LD_PRELOAD` and calls
`posix_spawn` to start a separate, detached native process that does unrestricted file, USB, and
process I/O.

This works because MPC hides the Lua C-API symbols a normal `luaopen_*` module would need
(confirmed by ABI probing `/usr/bin/MPC`; see `docs/architecture.md`), so a conventional native Lua
module can't link. `package.loadlib(..., "*")` needs no Lua C-API call at all, only the OS's own
dynamic linker, so it sidesteps that block entirely.

**Ask:** is loading a native library this way an accepted extension point for controller scripts,
or an oversight in the "sandboxed ... with only these libraries" guarantee? If it's not meant to be
possible, the sandbox claim in `controller-scripting-guide.md` and `lua-environment.md` should say
so explicitly - `package` is currently listed as simply "yes, see Modules" with no mention of
`loadlib` at all.

### 1.2 `coroutine` is usable, though the table says it isn't - contradicts the docs

`lua-environment.md`'s standard-library table lists `coroutine | no`. `lua/mpc_adapter.lua:1312-1338`
(`sandboxed_dofile_run`) calls `coroutine.create` and `coroutine.resume` directly from the
controller script, to run a step-count/memory-bounded `loadfile` sandbox. (This exists because the
native helper above drops plain-data files into a world-writable `/tmp/s61fx`, and a bare `dofile`
on a planted file would run with the script's full privileges.) It works on real MPC 3.11 hardware.

**Ask:** which is correct, the table or the runtime behavior? If `coroutine` is genuinely present,
is its absence from the table just stale, or is it present unintentionally and liable to be
removed?

## 2. Interfaces the SDK doesn't describe at all

### 2.1 Live multi-channel audio levels via `mmap` of an internal device node

`helper/levels.c:416` identifies a usable fd by checking whether its `/proc/self/fd/N` link target
contains the substring `"dmabuf"` or `"memfd:fakedrm"`, then `mmap`s it read-only (`levels.c:468`)
to pull 9 channels of live stereo metering (master + 8 tracks) at low latency. Nothing in the SDK
mentions a level-metering interface, internal or otherwise - the whole path was found by probing
MPC's open file descriptors on-device.

**Ask:** is there a supported way to read live channel levels (for VU meters on third-party
hardware) that doesn't depend on an internal graphics-buffer naming convention that could change in
any update?

### 2.2 No SDK feature covers a third-party controller's own screens, strip, or lights

The controller-scripting feature routes MIDI to MPC's controls and reads MPC's state back into the
device's own lights, but has no concept of the device having a screen. MPC's other two screen
features don't cover this either: Screen Sharing moves MPC's own screen out to a viewer app, and
Controller Mode remote screen moves a screen from a computer into MPC hardware. Neither is "draw
custom pixels on a third-party keyboard's own built-in displays." s61-mpc's helper claims the
keyboard by opening `/dev/bus/usb/<bus>/<dev>` directly (`usb.c:244`, identifying the S61 MK2 / S49
MK2 by USB product ID), parses its vendor HID protocol from scratch, and pushes RGB565 frames to
bulk endpoint `0x03` (`display.c`) - entirely outside anything MPC's process or SDK arbitrates.

**Ask:** would the SDK ever formalize "a controller script's companion process owns a secondary
display surface on the controller itself," and is a helper directly claiming the USB device (rather
than going through MPC) supported, or something MPC's own driver might start contending for in a
future release?

### 2.3 Several on-screen values have setters but no getters at all

Confirmed directly against `api-reference.md`:

- `mpc.sequencer.recorderProperties` has `SetPunchInStartBBP` / `SetPunchInEndBBP` /
  `EnablePunchIn` - no getters (`mpc_adapter.lua:2960-2980`).
- `mpc.currentSequence` has only `GetBPM` / `SetBPM` / `SetCurrentSequence` / `events` - no
  `Index`, `Name`, `BarCount`, `Used`, or `Active` (`mpc_adapter.lua:2982-3026`).
- `mpc.song` has `PushStep` / `InsertStep` / `DeleteStep` / `ModifySequence` / `ModifyRepeats` /
  `Clear` - no way to read back the step list (`mpc_adapter.lua:2399-2467`).
- `mpc.clipMatrix` has `SetRowColour` - no row-name getter or setter at all
  (`mpc_adapter.lua:3310-3316`).

The only way s61-mpc recovers this state today is an external, reverse-engineered pixel comparison
of MPC's own rendered screen (run by the native helper, fed back to the script as plain Lua data
files) - string-matched name rasters, parsed digit text, cursor-position counting.

**Ask:** add read accessors matching the existing writers above, and a row-name setter/getter for
`clipMatrix`, so scripts don't need a framebuffer reader to stay in sync with state the script
itself may have just set.

### 2.4 Popup button sets and confirmation flow aren't enumerated

`api-reference.md` lists every mode/popup name for `RequestModeChange`, and
`mpc.ui.popups.GetButtons()` / `PushButton(name)` exist - but nothing documents which buttons a
given popup actually offers, or that some popups (the two "Clear" actions in Sequence Edit, for
example) raise a second confirmation popup named `"MPC Question"` that needs a second `PushButton`
call. `mpc_adapter.lua:1965-1988,2008-2055` resorts to calling `GetButtons()` at runtime and
matching a button by case-insensitive keyword (`"do it"`, `"clear event"`, ...), falling back to
"the first button" if no keyword matches.

**Ask:** publish, even informally, each popup's button set and whether it raises a confirmation
dialog - keyword-matching button labels is fragile across locales and MPC versions.

## 3. Documented behavior that doesn't hold up on standalone MPC OS 3.11

### 3.1 Inbound SysEx to `HandleMIDISysex` is unreliable beyond the documented caveat

`script-lifecycle.md` already documents one SysEx delivery caveat (bytes
`0x27`/`0x5C`/`0x0A`/`0x0D` can corrupt or drop a message because incoming SysEx arrives as Lua
source text). s61-mpc found the helper-to-script direction undeliverable in practice on standalone
MPC OS 3.11 beyond that - per the project's own changelog, "Helper-to-MPC commands bypass MPC OS
3.11 dropping inbound SysEx to `HandleMIDISysex`" - and abandoned SysEx for that direction
entirely. Instead, `helper/transport_alsa.c` and `lua/transport_midi.lua:128-188` reimplement
framing over three plain CC numbers (114 start / 115 data / 116 end, each data byte 7-bit, start
value the message type, end value an XOR checksum of every data byte) - ordinary `HandleMIDICC`
traffic, which is reliable.

**Ask:** is inbound SysEx delivery to `HandleMIDISysex` known to drop messages on standalone beyond
the documented byte-escaping issue, and is a CC-framed protocol like this the recommended
workaround, or is there a planned fix that would make it unnecessary?

### 3.2 `mpc.*` objects throw on ordinary field access; calls are safe only from specific callbacks

`api-reference.md` documents `mpc.*` as plain property objects. In practice on MPC OS 3.11
standalone they are C++-bound `userdata` that can error on a field read that would be harmless on a
Lua table, which is why essentially every access in `kompleteKontrolS61.lua` and
`mpc_adapter.lua` goes through `is_obj` / `is_callable` / `safe_field` wrappers built entirely
around `pcall`. Separately, `mpc.project.New` / `Load` (and the FX preset Load path) must be called
from `HandleTimer`, never from `HandleMIDICC`, "so MPC OS 3.11 completes popup teardown safely"
(`docs/architecture.md`, `mpc_adapter.lua:1541-1547`) - calling it from the CC handler that
actually carries the command is unsafe.

**Ask:** document which `mpc.*` calls are safe only from `HandleTimer` versus any callback, and
whether C++ userdata field access throwing on MPC OS 3.11 standalone is expected. If so, the
guarded-access pattern above is worth adding to the scripting guide as the recommended idiom,
rather than something every script author has to discover independently.

## 4. A documented mechanism stretched past what it was built for

### 4.1 The controller-script transport carries a process, not a MIDI device

The one link in the diagram above built from fully documented pieces: the native helper creates
its own ALSA sequencer port, names it `"S61 Controls"` (`helper/transport_alsa.c`), and that name
is simply what the script's `.ini` lists as its `input`/`output` device - the same mechanism a real
external MIDI controller would use. The "third-party MIDI controller" feature ends up carrying an
IPC channel to a natively-spawned process on the same machine, not MIDI to or from actual
controller hardware.

**Ask:** is this a reasonable use of the interface, or could future port enumeration/matching rules
assume the named port always corresponds to real hardware in a way that would break it?

## Summary

| # | Behavior | Class |
| --- | --- | --- |
| 1.1 | `package.loadlib("*")` -> native exec | contradicts docs |
| 1.2 | `coroutine` usable despite "no" in table | contradicts docs |
| 2.1 | `dmabuf`/`memfd:fakedrm` mmap for levels | no coverage |
| 2.2 | Raw USB claim of the controller's own screens/strip/lights | no coverage |
| 2.3 | Setters with no matching getters (`recorderProperties`, `currentSequence`, `song`, clip row name) | no coverage |
| 2.4 | Popup button sets / confirmation flow unenumerated | no coverage |
| 3.1 | Inbound SysEx unreliable beyond documented caveat | undocumented failure |
| 3.2 | userdata field-access errors; `Load`/`New` timer-only | undocumented constraint |
| 4.1 | Virtual ALSA port used as process IPC, not MIDI hardware | stretched use |

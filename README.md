<h1 align="center">S61 and S49 MK2 for MPC</h1>

<p align="center">
Run a standalone Akai MPC from a Native Instruments Komplete Kontrol S61 MK2 or S49 MK2:<br>
both color screens, every knob and button, the 4-D encoder, the touch strip, and the key lights.
</p>

<p align="center">
<a href="manual/S61-MK2-for-MPC-Manual.pdf"><b>Read the user manual (PDF)</b></a>
</p>

<p align="center">
<img src="docs/s61-clips.png" width="830" alt="The S61's two screens on the clip page: eight colored tracks with their clips, the Verse row playing, and a volume knob under each track. F1 to F8 sit above the screens, eight knobs below, and the 4-D encoder to the right.">
</p>

## What it does

The keys, wheels, and pedals already play MPC tracks over USB. This project adds the rest of the keyboard. The S61 MK2 and S49 MK2 have the same controls, screens, and pages. The S49 has 49 keys.

### Play and record clips

**F1–F8** launch the clips of the row in the white frame. The encoder picks a row, and a push launches all of it. Pick an empty slot, press **Rec** and **Play**, and you record a new clip. The knobs under the screens set each track's volume, pan, or sends.

### Mix

<img src="docs/s61-mix.png" width="830" alt="Two pages. Mixer: eight channel strips with mute, solo, record arm, pan, a fader, and a live level meter. Track: the current track with its preset list, volume, pan, monitor, and four sends on the knobs.">

**Mixer** opens eight channel strips with live meters. Tilt the encoder up or down to move the knobs from volume to pan, monitor, or a send. Returns, submixes, and outputs follow the last tracks. The **Track** page puts every mixer setting of one track on the eight knobs.

### Pick and shape sounds

<img src="docs/s61-sounds.png" width="830" alt="Three pages. Instruments: a list of synths on the left and the presets of the marked one on the right. Plugin settings: a synth's envelope page with eight settings on the knobs. Drum pad: the waveform of a sample with start, end, and loop markers above the knobs that move them.">

**Browser** lists instruments, keygroups, and kits for the current track, with their presets. **Plug-in** opens every setting of a plugin, an effect, a drum pad, or a keygroup, eight knobs at a time. Drum pads and keygroups show their waveforms and envelopes, and the mod matrix has its own page.

### Arrange and edit

<img src="docs/s61-song.png" width="830" alt="Two pages. Arrange: sixteen bars with one colored lane for each track, the loop over bars 5 to 8, and the playhead. Notes: a piano roll with chords and a melody, one note marked in white, and its pitch, place, length, and velocity on the knobs.">

**Scene** opens the arrangement. The knobs set the loop, the punch points, the song length, and the tempo. **Pattern** opens a piano roll: turn the encoder from note to note and change pitch, place, length, and velocity with the knobs. **Instance** opens your sequences, and **Shift** + **Instance** the song.

### And more

- **Knobs** drive all 16 Q-Links. They turn endlessly, and **Shift** makes small steps.
- **Four effects** for each track, with lists of effects, presets, and racks.
- **The touch strip** rolls drums, works as a fader, and moves through the sequence.
- **The key lights** play along: every note of the current track lights its key, from the arrangement and from clips.
- **The button lights** follow the MPC.
- **The MPC's Browser, Sampler, Sample Edit, List Edit, and Looper** appear on the keyboard's screens while they are open.
- **Projects:** press **Shift** + **Clear** to start a new project, open a saved one, or save a numbered version. At power-on, the screens list your newest projects.

## What you need

- An Akai MPC running MPC OS 3.11 in standalone mode.
- A Komplete Kontrol S61 MK2 or S49 MK2 and a USB cable to the MPC.
- A USB drive, an SD card, or a computer on the same network, to copy a folder onto the MPC.

## Install

1. Download the zip for your MPC from [Releases](https://github.com/anthonytheinventor/s61-mpc/releases) and unpack it:
   - **Gen 1** (One, One+, Live, Live II, X, Key 37, Key 61): `Komplete-Kontrol-S61-MK2-<version>-mpc-armv7.zip`
   - **Gen 2** (Live III, One G2, Key 37 G2): `Komplete-Kontrol-S61-MK2-<version>-mpc-aarch64.zip`
2. Inside is the folder **Komplete-Kontrol-S61-MK2**, for either keyboard. Copy it to `MPC Documents/Devices` on the MPC's internal storage in one of the ways below. If `Devices` doesn't exist yet, create it.
3. On the MPC, open **Preferences > Enhancements**. Turn on **Enable Enhancements**, then **Unverified Controller Scripts**. If both are on already, turn **Unverified Controller Scripts** off and on again, so the MPC finds the new folder.
4. Connect the keyboard by USB.

The MPC shows **Komplete Kontrol connected** with **helper started**, and both screens on the keyboard light up.

### Copy the folder

**With a USB drive or SD card:** put the folder on the drive or card and plug it into the MPC. In the MPC's Browser, copy the folder to **MPC Documents/Devices** on the **User** drive, the MPC's internal storage.

**Over the network:**

1. In **Preferences > Enhancements** on the MPC, turn on **Network SMB File Share** and set a password.
2. On a computer on the same network, open `\\<mpc-address>` in Windows File Explorer, or `smb://<mpc-address>` from **Go > Connect to Server** in the macOS Finder. Sign in as `mpc` with that password.
3. Open the share for the internal storage and copy the folder into `MPC Documents/Devices`.

**With `make deploy` (recommended over LAN/SSH):** from this repository, auto-detect your MPC's architecture (Gen 1 `arm32` or Gen 2 `arm64`), preserve `options.txt` and `samples.txt`, and restart the MPC app in one command:

```sh
make discover
make deploy-dry HOST=<mpc-address>
make deploy HOST=<mpc-address>
```

**With `install.sh` directly on the MPC:** copy the folder to the MPC over SSH and run `install.sh` (auto-detects Gen 1 vs Gen 2 and preserves `options.txt` and `samples.txt`):

```sh
scp -r . root@<mpc-address>:/tmp/s61-mpc/
ssh -t root@<mpc-address> sh /tmp/s61-mpc/install.sh --restart
```

### Update

1. Save your project.
2. Run `make deploy HOST=<mpc-address>` (or `sh install.sh --restart` on the MPC). Both preserve `options.txt` and `samples.txt`.
3. If updating manually via USB/SD/SMB, delete every file in the folder except `options.txt` and `samples.txt`, copy the new files in, and switch the MPC off and on.

The MPC loads only one copy of each script. If you have an older copy in a folder with another name, move `options.txt` and `samples.txt` to the new folder and delete the old one.

Press **Setup** to see the version at the top right.

### Uninstall

Delete the folder, then switch the MPC off and on—or run `sh uninstall.sh --restart` in the folder over SSH (add `--keep-options` to retain `options.txt` and `samples.txt`).

## First steps

1. Switch on the MPC. The keyboard lists your newest projects: turn the encoder and push it to open one, or pick **Empty project**.
2. Press **F1–F8** to select a track, and **Page** left or right to change what the knobs do.
3. Press **Browser** and pick a sound for the track.
4. Press **Shift** + **Scene** for the clip page. With the MPC's Clip Workflow on, press **F1–F8** on an empty slot, then **Rec** and **Play**.
5. Press **Mixer** and set the levels.

Three things help on every page:

| Do this | And the screens show |
| --- | --- |
| Hold **Shift** for half a second | What each button does with Shift |
| Rest a finger on the encoder | What turn, push, and tilt do here |
| Press **Setup** | Options for buttons, knobs, touch strip, lights, and screens |

The encoder has two jobs. A white frame on the screens and white lights around the encoder mean it works the page on the keyboard. Red lights mean it is the MPC's data wheel and cursor keys.

## Reference

- [User manual (PDF)](manual/S61-MK2-for-MPC-Manual.pdf): a guided first song, a chapter for each page, and a quick reference of every button.
- [Controls](docs/controls.md): every page, button, knob, and option.
- [Architecture](docs/architecture.md): why we moved the state machine to native C11 and how the system works.
- [How it works, building, and troubleshooting](docs/development.md)
- [Changelog](CHANGELOG.md): what changed and when.

## Build & Development

`helper/out` holds prebuilt `v0.10.0` zero-`malloc` C11 helper binaries (`s61helper` for Gen 1 `armv7` and `s61helper64` for Gen 2 `aarch64`, with `screens.c` at `-O3`, 7-bit SysEx uplink + `CC 114/115/116` downlink framing, 3-buffer `/dmabuf` live metering, Gen 2 `/synths` scanning, ALSA key listener, and the `S61 Fixed Velocity` virtual port).

The repository includes a [mise.toml](mise.toml) toolchain config (`zig`, `lua 5.4`, `ruff`, `uv`) and a root [Makefile](Makefile) for building, testing, bundling, and deploying:

```sh
mise trust && mise install   # install Zig, Lua 5.4, Ruff, and uv
make help                    # list all developer targets
mise exec -- make lint       # check C style (<=70 lines), Python (ruff), shell, and Lua (luac -p)
mise exec -- make test       # run 17 C (ASan/UBSan + PBT + sim), Lua 5.4, and 46 Python tests
mise exec -- make coverage   # measure gcov line/branch coverage across the 13 core modules
mise exec -- make build      # cross-compile Gen 1 (arm32) + Gen 2 (arm64) with Zig
mise exec -- make verify     # check version sync, zero-malloc ELF gate, and GLIBC <= 2.31
mise exec -- make bundle-lua # bundle modular lua/*.lua and verify under Lua 5.4
make discover                # find standalone MPCs on the local network
make probe-abi HOST=<ip>     # probe MPC Lua C-ABI symbol exports over SSH
make deploy HOST=<ip>        # deploy over SSH (preserves options.txt & samples.txt)
make manual                  # rebuild HTML and PDF user manual
```

For full architecture, transport, and troubleshooting details, see [docs/development.md](docs/development.md).

## Thanks

These projects documented how the keyboards talk over USB:

- [CompleteControl](https://github.com/mickeyl/CompleteControl) by mickeyl
- [SynthesiaKontrol](https://github.com/ojacques/SynthesiaKontrol) by ojacques
- [KompleteSynthesia](https://github.com/tillt/KompleteSynthesia) by tillt
- [Encdr](https://github.com/RufusIbiza/Encdr) by RufusIbiza

## License

MIT. See [LICENSE](LICENSE). The screens use Titillium Web under the [SIL Open Font License](helper/fonts/OFL-TitilliumWeb.txt).

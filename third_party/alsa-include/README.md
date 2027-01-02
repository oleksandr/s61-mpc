# Vendored ALSA headers

`transport_alsa.c` needs `<alsa/asoundlib.h>` to compile, for the sequencer
types and macros it uses (`snd_seq_t`, `snd_seq_event_t`, `snd_seq_ev_set_*`,
`SND_SEQ_*`). It never links against ALSA: every `snd_*` call goes through
`dlopen("libasound.so.2")` + `dlsym`, resolved at runtime on the MPC. So the
header is a compile-time-only dependency, but its struct layouts and macro
values must still match the real ABI exactly, since the code fills real
`snd_seq_event_t` structs that get handed to the real `libasound.so.2` on
the keyboard.

ALSA is Linux-only: Homebrew's `alsa-lib` formula requires Linux and won't
install on macOS, so there is no system path to point at there. These files
remove that host-OS dependency for every platform by vendoring the real
headers into the repo, rather than requiring `/usr/include/alsa` to exist.

## Provenance

Unmodified files, copied verbatim from
[alsa-project/alsa-lib](https://github.com/alsa-project/alsa-lib), tag
`v1.2.4` (the ALSA release paired with the glibc 2.31-era distros this
project already targets):

- `alsa/global.h`, `alsa/input.h`, `alsa/output.h`, `alsa/error.h`,
  `alsa/conf.h`, `alsa/timer.h`, `alsa/seq_event.h`, `alsa/seq.h`,
  `alsa/seqmid.h`
- `COPYING` (LGPL-2.1, alsa-lib's license)

`alsa/asoundlib.h` is not vendored verbatim: the real one is generated at
alsa-lib's build time by concatenating every subsystem header (PCM,
control, mixer, hwdep, rawmidi, timer, sequencer). This copy only pulls in
the sequencer subset `transport_alsa.c` actually uses, assembled from the
same license header and include guard as upstream
(`include/asoundlib-head.h` / `include/asoundlib-tail.h`).

## Updating

Only needed if `transport_alsa.c` starts using a type or macro this subset
doesn't define (the compiler error will name it). Add the missing header
from the same alsa-lib tag, verbatim, and list it above.

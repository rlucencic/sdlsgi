# sdlsgi: Silicon Graphics' IRIS Indigo with SDL 3

The SGI workstation emulator (the IRIS Indigo R3000, IP12, first) on the
shared desktop runtime `../sdlemu` (its CLAUDE.md: the runtime, the Pi, the
console, the matrix). **The machine is esp32sgi's** (`../esp32sgi`: its
components, CLAUDE.md, TODO.md, plan and hardware reference): the user's
order (2026-12-04) puts the Tab5 first. This repo is the SDL glue
(`src/main.c`, `src/settings.c`) and its own `TODO.md`.

## Build and run

```sh
PKG_CONFIG_PATH=~/.local/sdl3/lib/pkgconfig cmake -S . -B build -G Ninja && cmake --build build
build/sdlsgi --help
```

SDL 3 in `~/.local/sdl3` on the Linux PC (`LD_LIBRARY_PATH` to its `lib`
to run); headless: `SDL_VIDEO_DRIVER=offscreen`, a scratch data folder
(`-d`) and settings (`XDG_CONFIG_HOME`), the console on its own port (`-p`).
The Pi: `../sdlemu/tools/pi.sh sdlsgi build` (it syncs esp32sgi too).
The boot PROM goes in `~/sdlemu/sgi/roms/` (`ip12prom.bin` or MAME's
names; either byte order). Settings section `sgi`: Model, Memory (16-96
MB). The NVRAM: `<data>/sgi/ip12-nvram.bin`. The window is a terminal on
serial port 1 (the PROM's console); the console's `T <text>` types into it
(`\n` Return), `Y` shows its output. The PROM's menu comes ~31 s after the
start (its diagnostics, real time). Needs esp32emu's `z8530`, `term`,
`scsi` and `diskspace`. The SCSI drives (esp32sgi's `sgi_storage.c`): images in
`~/sdlemu/sgi` for Disk 1 (SCSI ID 1), Disk 2 (2), the CD-ROM (4, 512-byte
blocks) and the floppy (3); `F 0 +` makes a blank 1.05 GB disk in Disk 1,
`F 2 <path>` inserts IRIX's CD; IRIX's install: esp32sgi's
`docs/irix-install.md`. The web page shows each drive's free space (its
EFS or FAT) and, while IRIX runs from Disk 1, its Free RAM.

## Working with the user

- Expects changes built and checked (here, then the Pi), then a short
  report of what was verified and what wasn't.
- Commits in logical increments on `main`, pushed to
  `github.com/rlucencic/sdlsgi` (public since 2026-12-05) when the user asks.

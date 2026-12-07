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
MB). The NVRAM: `<data>/sgi/ip12-nvram.bin`. Settings section `sgi` also
`gfx` (the Graphics row: 0 none, 1 LG1, the default): with LG1 the window
shows its 1024 x 768 picture and the keyboard and mouse are the Indigo's
(the PROM's console and IRIX's on graphics: esp32sgi's CLAUDE.md); without,
a terminal on serial port 1. The console's `T <text>` types into what's
shown (`\n` Return), `Y` shows port 1's output, `V` shows the other view,
`K <code> 0|1` and `M <dx> <dy> <buttons>` press SGI keys and move the
mouse. IRIX with its graphics software: esp32sgi's docs/irix-install.md
(the image irix53-indigo-st11200n-lg1.img boots to xdm and the desktop). The PROM's menu comes ~31 s after the
start (its diagnostics, real time). Needs esp32emu's `z8530`, `term`,
`scsi`, `diskspace`, `usernet` and `dsp56k`. The Network row (`net`: 0 off, 1 on,
the default; 2026-12-07): the Ethernet on esp32emu's usernet, a NAT in
user mode (192.0.2.0/24: the gateway 192.0.2.2 is this computer's
127.0.0.1 and the way out, DNS at 192.0.2.3, the default route announced
by RIP for IRIX's routed); this computer's 127.0.0.1:2323 goes to IRIX's
telnet, or the ports `SDLSGI_FORWARDS=<port>:<IRIX's port>[,...]` lists.
IRIX keeps its Ethernet down with its factory 192.0.2.1: set IRIS to
another address in its /etc/hosts (192.0.2.15) and restart its network
(esp32sgi's docs/irix-install.md). The web page's Network row: IRIX's
address as seen, the connections, the frames. Sound (2026-12-07): the
DSP56001's (esp32sgi's ip12.c behind HPC1.5's DSP interface: the PROM's
start-up chime, IRIX's audio: `sfplay`) through `ip12_audio_render()`,
48000 stereo frames a second, a frame's share at a time, with the
keyboard's beeper (`sgikbd_sound()`: its beeps and clicks) added. An IRIX
installed without the DSP makes /dev/hdsp at its first boot with it
(chkdev) and loads the DSP from the next. The SCSI drives (esp32sgi's `sgi_storage.c`): images in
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

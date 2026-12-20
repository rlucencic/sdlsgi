<h1 align="center">sdlsgi</h1>

<p align="center">
  <b>Silicon Graphics' IRIS Indigo in an SDL 3 window on Linux, macOS or Windows</b> (under way).<br>
  The machine is <a href="../esp32sgi">esp32sgi</a>'s (the M5Stack Tab5's project, built here too).
</p>

## Status

The IRIS Indigo R3000 runs IRIX 5.3 from its SCSI disk: the boot PROM, LG1 graphics with the
Indigo Magic desktop, the keyboard and mouse, the CD-ROM and floppy, and the Ethernet behind a NAT
of the computer's own (no privileges needed: IRIX reaches this computer at 192.0.2.2 and the
internet beyond, and `telnet localhost 2323` reaches IRIX). Sound: the keyboard's beeps and clicks;
IRIX's own audio (its DSP56001) not yet ([esp32sgi's TODO.md](../esp32sgi/TODO.md)).

### Experimental Indigo R4000 (IP20)

Place the 512 KB big-endian IP20 PROM in `~/sdlemu/sgi/roms/ip20prom.bin`.
Choose Indigo R4000, 32 MB and the serial terminal. With 4.0.5D Rev A
and a SCSI disk at ID 1, press Return after diagnostics, then 5 and
`hinv`. The IP20 has its own `ip20-nvram.bin`.

The monitor passes power-on diagnostics (keyboard/mouse and SCSI) and
reports IP20, R4000 50 MHz (`cpufreq=50`, 100 MHz internal), 32 MB and
8 KB primary caches. Booting an IP12 IRIX disk stops at sash (an IP20
IRIX kernel/install is needed). The 4.0.5G Rev B PROM also hit a TLB
exception with no disk. Use the R3000 model for IRIX.

## Building

The [sdlemu](https://github.com/rlucencic/sdlemu), [esp32emu](https://github.com/rlucencic/esp32emu)
and esp32sgi repositories cloned beside this one, SDL 3.4 or newer, CMake and Ninja (on Windows
sdlemu's `tools\win_build.ps1 -Machines sgi`, with Visual Studio's C compiler):

```sh
cmake -S . -B build -G Ninja && cmake --build build
build/sdlsgi --help
```

The boot PROM (SGI's, not included: a 256 KB dump of the Indigo's EPROM) goes in
`~/sdlemu/sgi/roms/`.

## Licence

MIT (the code here). The firmware and operating systems it runs have their own owners.

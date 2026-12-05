<h1 align="center">sdlsgi</h1>

<p align="center">
  <b>Silicon Graphics' IRIS Indigo in an SDL 3 window on Linux or macOS</b> (under way).<br>
  The machine is <a href="../esp32sgi">esp32sgi</a>'s (the M5Stack Tab5's project, built here too).
</p>

## Status

The IRIS Indigo R3000's boot PROM runs: its diagnostics, its menu and its command monitor on serial
port 1, shown in the window as a terminal the keyboard types into. No graphics, disks, network or
keyboard of its own yet ([esp32sgi's TODO.md](../esp32sgi/TODO.md)).

## Building

The [sdlemu](https://github.com/rlucencic/sdlemu), [esp32emu](https://github.com/rlucencic/esp32emu)
and esp32sgi repositories cloned beside this one, SDL 3, libpng, CMake and Ninja:

```sh
cmake -S . -B build -G Ninja && cmake --build build
build/sdlsgi --help
```

The boot PROM (SGI's, not included: a 256 KB dump of the Indigo's EPROM) goes in
`~/sdlemu/sgi/roms/`.

## Licence

MIT (the code here). The firmware and operating systems it runs have their own owners.

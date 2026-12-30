# sdlsgi to-do

The machine's roadmap is esp32sgi's ([../esp32sgi/TODO.md](../esp32sgi/TODO.md)). The SDL side:

- Done 2026-12-04: the project on sdlemu, settings (section `sgi`: Model, Memory 16-96 MB), the
  boot PROM from `~/sdlemu/sgi/roms` (by name or size and text, either byte order, named by
  MAME's dumps' CRC-32s), status rows. Checked headless on the Linux PC; built on the Pi 5.
- Done 2026-12-05: esp32sgi's IP12 runs (its components and CPU, esp32emu's z8530 and term through
  `sdlemu_add_cores`): the PROM on serial port 1 as a terminal in the window, the keyboard typing
  into it, the console's `T` and `Y`, the NVRAM in `<data>/sgi/ip12-nvram.bin`, memory in the
  Indigo's banks (`ip12_memory_banks()`). Checked headless on the Linux PC: the PROM to `hinv`
  ("32 Mbytes", "IP12 33 MHz, with FPU") over the console.
- Done 2026-12-07: the Network row (esp32emu's usernet). On the Pi 5 (aarch64, built with
  `pi.sh`, run headless, the console through an SSH tunnel): IRIX 5.3 from the serial-console
  image at 100% of real time, ec0 up as 192.0.2.15, ping 192.0.2.2 in 6-24 ms, the default route
  from RIP, `telnet example.com 80` HTTP 200, a telnet from the PC into IRIX through the forward
  (root's shell in 0.6 s). The LG1 desktop on the Pi 5 (2026-12-07, the image
  irix53-indigo-st11200n-lg1.img, headless, the console's `T` and `M`): xdm, the `demos` login, the
  desktop and buttonfly's flight at 100% of real time (the emulation's core up to ~70% busy);
  electropaint full screen first held 78-80% with the core full, LG1's per-pixel path half its
  time: since esp32sgi's fast spans (lg1.c `fast_span()`) 100% at 60 fps, ~72% of a core.
- Done 2026-12-07: sound from the DSP56001 (esp32sgi's ip12.c, `ip12_audio_render()`: 48000
  stereo frames a second, the keyboard's beeper added). Checked headless on the Linux PC: the
  PROM's chime with SDL's queue never dry (the dummy audio driver), 100% of real time, 5% of a
  core; what the speaker hears not checked by ear (sgi_host's SGI_WAV recordings were: the chime's
  notes, sfplay's samples bit for bit, esp32sgi's docs/hardware.md). On the Pi 5 (headless, SDL's
  dummy audio driver, the LG1 image's copy): IRIX made /dev/hdsp at the first boot and started the
  DSP at the second; the idle desktop 100% of real time at 14% of a core (2% with the DSP held in
  reset: the DSP's ~12%), electropaint full screen 100% at 60 pictures a second, 79-81% of a core
  (72% before the DSP). SDL's queue ran dry now and then at the idle desktop (~once in 25 s; never in
  70 s of electropaint): confirmed 2026-12-20 on Pi 5 with PipeWire (`63 ms queued, rate -0.002%, ran dry 0 times` over 32 s) — the earlier ~25 s dry count was the dummy audio driver's timing.
- Done 2026-12-20: the debugger hook (sdlemu's emudbg) for MIPS (`mips_dbg.c`: 32-bit addresses,
  PC/nPC/SR/Cause/EPC/HI/LO/zero-ra/clocks, disassembly, breakpoints, delay-slot-aware `next`/`out`,
  kseg0/kseg1 RAM peek/poke; checked live against the Indigo PROM over TCP, and `smoke.py sgi` passed on Pi 5).
- In sdlemu's build matrix and smoke test since 2026-12-05 (`ci_build.sh --run sgi`);
  built by sdlemu's macOS job since then, and its smoke test passed on the
  Mac (2026-12-19: the PROM's picture the Pi's).
- Windows: built with Visual Studio's compiler (x64 and ARM64) and started without ROMs by
  sdlemu's build check since 2026-12-18; not yet run there by hand.

## Roadmap (2026-12-30)

- [x] Bring up SGI Indy (IP22, R4000/R4400, Newport XL24 graphics). (Done 2026-12-30: implemented `SGI_INDY` IP24/IP22 chipset (`ip22.c` — R4600 MIPS III + R4000 paired-page TLB, MC rev 5 + VDMA, HPC3 SCSI0/1/ENET/93CS56/DS1286/HAL2, IOC2 Z85230/8042/INT3/8254) and Newport XL24 (`newport.c` — REX3 2D/24-bit RGB + DCB VC2/CMAP/XMAP9) gated on `MIPS_III`, wired into `sdlsgi` + `docs/indy.md`; installed `ip24prom.bin` (`SGI Version 5.3 Rev B10 R4X00/R5000 IP24 Feb 12, 1996`, CRC `0x5E7F7E3A`) on local Mac, `robert-pi5`, and `roberts-mac-mini`; verified real IP24 PROM boots through 32 MB RAM sizing, VDMA clear, and power-on diagnostics to `[Press any key to continue.]`, plus `smoke.py sgi ip20` passes.)
- [x] Add `ip20prom.bin` smoke coverage on `robert-pi5`. (Done 2026-12-30: copied `ip20prom.bin` to `robert-pi5:~/sdlemu/sgi/roms/` and verified `smoke.py ip20` passes in 19.5 s.)

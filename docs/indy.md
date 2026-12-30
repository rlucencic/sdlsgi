# SGI Indy (IP24 / IP22)

`sdlsgi` supports the **SGI Indy (`IP24`)** alongside the IRIS Indigo R3000 (`IP12`) and Indigo R4000 (`IP20`).

## Hardware

- **CPU:** MIPS R4600 / R4400 (MIPS III 64-bit, 100 MHz, 16 KB primary I/D caches, 32-byte lines)
- **Memory Controller (`MC`, `0x1FA00000`):** 4 DRAM banks mapped at `0x08000000..0x17FFFFFF` (16–128 MB), low 512 KB vector alias at `0x00000000`, 10 MHz RPSS free-running counter, Guiness/Indy `SYSID`
- **Peripheral Controller (`HPC3`, `0x1FB80000`):**
  - SCSI0 DMA + WD33C93B (`0x1FBC4000`)
  - Ethernet DMA + Seeq 8003 (`0x1FBD4000`)
  - 93CS56 serial EEPROM (`0x1FBA0008`, persisted to `<data>/sgi/ip24-nvram.bin`)
  - HAL2 audio register bank (`0x1FBD8000`)
  - DS1286 RTC & NVRAM (`0x1FBE0000`)
- **I/O Controller (`IOC2`, `0x1FBD9800`):**
  - Z85230 ESCC serial ports 1 & 2 (`0x1FBD9830`)
  - 8042 PS/2 keyboard & mouse controller (`0x1FBD9840`)
  - INT3 interrupt controller (`0x1FBD9880`) + 8254 PIT (`0x1FBD98B0`)
- **Graphics (`Newport XL24`, `0x1F0F0000`):**
  - REX3 raster engine (`DRAW` spans/blocks/lines/PIO, `SCR2SCR` blits, `XYWIN`, `SMASK` clipping, `WRMASK`, 8-bit CI and 24-bit RGB888)
  - DCB bus: `VC2` (32x32 2bpp hardware cursor & timing), `CMAP0/1` (8192-entry 24-bit LUT), `XMAP9` (32 mode descriptors)
  - `1280 x 1024` @ 60 Hz output (or `1024 x 768` serial terminal when `Graphics = None`)

## Boot PROM

Place a 512 KB SGI Indy (`IP24`) or Indigo2 (`IP22`) PROM dump in `~/sdlemu/sgi/roms/` (either big-endian or 16-bit byte-swapped MAME format):

- `ip24prom.bin` (or `ip24prom.070-9101-011.bin`, e.g. MAME `indy_4610.zip`)
- `ip22prom.bin` (or `ip22prom.070-1367-012.bin`)

`sdlsgi` also auto-detects any 512 KB file in `~/sdlemu/sgi/roms/` containing `SGI-IP24` or `SGI-IP22`.

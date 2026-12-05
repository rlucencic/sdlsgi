# sdlsgi to-do

The machine's roadmap is esp32sgi's ([../esp32sgi/TODO.md](../esp32sgi/TODO.md)). The SDL side:

- Done 2026-12-04: the project on sdlemu, settings (section `sgi`: Model, Memory 16-96 MB), the
  boot PROM from `~/sdlemu/sgi/roms` (by name or size and text, either byte order, named by
  MAME's dumps' CRC-32s), status rows. Checked headless on the Linux PC; built on the Pi 5.
- In sdlemu's build matrix and smoke test since 2026-12-05 (`ci_build.sh --run sgi`). Left: a Mac build.
- Windows: sdlemu builds on Linux and macOS only (WSL 2 meanwhile).

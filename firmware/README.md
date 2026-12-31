# RetroPedal — Daisy Seed Firmware

Runs the exact same C11 DSP engine ([src/dsp/pedal_engine.c](../src/dsp/pedal_engine.c)) that powers `RetroPedal.clap` on an **Electrosmith Daisy Seed** (STM32H750, 48 kHz stereo, 64-sample DMA blocks).

Hardware wiring matches [docs/hardware/daisy-pedal-schematic.md](../docs/hardware/daisy-pedal-schematic.md) pin-for-pin.

## Build & Flash (macOS / Linux)

1. Install the ARM toolchain and `dfu-util`:
   ```bash
   brew install --cask gcc-arm-embedded
   brew install dfu-util
   ```
2. Clone and build `libDaisy` next to this repo (or point `LIBDAISY_DIR` at your checkout):
   ```bash
   git clone --recursive https://github.com/electro-smith/libDaisy.git ../libDaisy
   make -C ../libDaisy -j
   ```
3. Build and flash `RetroPedal`:
   ```bash
   cd firmware
   make -j
   # Put Daisy Seed in DFU mode (hold BOOT, press RESET, release BOOT):
   make program-dfu
   ```
   *(If the binary exceeds 128 KB internal flash, uncomment `APP_TYPE = BOOT_QSPI` in `Makefile`, flash the Daisy Bootloader once via `make program-boot`, then run `make program-dfu`.)*

## Live CPU Profiling
Connect USB-C and open a serial monitor (`screen /dev/cu.usbmodem* 115200`). Once per second, firmware logs:
```text
CPU: 34.2% (peak 41.8%) | Order: Char>Move>Diff>Text | Pad: 0dB
```
Use this on a bare Daisy Seed (or breadboard) to verify headroom with all 4 slots active before ordering PCBs. Note that `rs_pedal_prepare(..., oversampling=false)` is the default on Daisy Seed for lower CPU load; flip to `true` in `src/main.cpp` if your profiler shows >30% headroom to spare.

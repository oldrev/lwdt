# LWDT Component

This component bundles the lightweight JSON5 device tree generator and the `drvfx` driver framework for ESP-IDF.

## What is included

- `lwdt2h.py`: JSON5-to-header generator.

A reference such as `{ $ref: "soc.clock0", args: [3] }` accepts an optional
array of unsigned 32-bit integers. The target can declare `ref_arg_count: 1`
to require one argument. Omitted `args` count as zero. Both header generation
and `--check` validate explicit references against the merged tree. For a
reference stored in a list such as `clocks`, the generated macros include
`_P_clocks_IDX_0_PHANDLE`, `_P_clocks_IDX_0_ARGS_LEN`, and
`_P_clocks_IDX_0_ARGS_IDX_0`.

The target can declare `ref_arg_names: ["channel", "flags"]` to name the
positional arguments and require two values. That adds aliases such as
`_P_clocks_IDX_0_ARGS_channel` and `_P_clocks_IDX_0_ARGS_flags`. Names
must be unique C identifiers. `LEN`, `EXISTS` and the `IDX_` prefix are
reserved. If the target also declares `ref_arg_count`, the two counts must match.
- `include/lwdt/`: public helper macros.
- `include/drvfx/`: driver framework headers.
- `drivers/` and `kernel/`: framework implementation and bus/peripheral drivers.
- `dt/`: base JSON5 fragments consumed by application board files.

## Implemented drivers

- I2C master bus: ESP-IDF I2C implementation exposed through `drvfx_i2c_*`.
- SPI master bus: ESP-IDF SPI implementation exposed through `drvfx_spi_*`.
- RTC: ESP-IDF software RTC, DS1302, and PCF8563 implementations exposed through `rtc_*`.
- Display: SSD1306 over I²C, exposed through `display_*`.
- LED strips: WS2812 over SPI, RMT, or GPIO, exposed through `led_strip_*`.

## Initialization priorities

`drvfx` uses Zephyr-style initialization levels and 0-99 priorities. Bus
controllers should use `PRE_KERNEL_2` with `DRVFX_INIT_PRE_KERNEL_2_BUS_PRIORITY`.
Normal external devices should use `POST_KERNEL` with
`DRVFX_INIT_POST_KERNEL_DEVICE_PRIORITY`, and should declare dependencies with the
`*_WITH_DEPS` macros when they require another device.

## Build flow

`components/lwdt/CMakeLists.txt` exposes a `lwdt_generate` target. It invokes `lwdt2h.py` and writes `lwdt_generated.h` into the consuming component's build directory.

ESP-IDF applications must set `LWDT_BOARD_ID`. The component resolves it to `PROJECT_DIR/boards/<vendor>/<model>/board.lwdt` and generates headers from that file.

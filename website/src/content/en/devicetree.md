# JSON5 Device Tree Format

Install the JSON5 parser into the build Python environment with `python -m pip install json5`. Use a top-level `include: ["soc/esp32/esp32c3.lwdt"]` to load shared fragments. The generator searches relative to the file containing the include, then under `--basedir`. Includes are merged in order, followed by local fields and overlays. Objects merge recursively. Arrays and scalars are replaced.

## Base Board Example

```json5
{
    board: {
        label: "board",
        led_gpio: 8,
        led_active_low: 1,
        led_name: "ESP32-C3 SuperMini",
    },

    soc: {
        i2c0: {
            status: "okay",
            sda_gpio: 4,
            scl_gpio: 5,
            clock_frequency: 400000,
        },

        rtc0: {
            label: "rtc0",
            compatible: "nxp,pcf8563",
            status: "okay",
            bus: { $ref: "soc.i2c0" },
            reg: [0x51],
            timeout_ms: 1000,
        },
    },
}
```

## Common Properties

| Property | Type | Description |
| --- | --- | --- |
| `label` | string | Global node identifier used by `k_device_get_binding()`. |
| `compatible` | string | Driver matching string, e.g. `"esp32,i2c"`. |
| `status` | string | `"okay"` creates an instance; `"disabled"` skips it. Missing status means enabled. |
| `bus` | object / string | Phandle-style bus reference, e.g. `"i2c0"`. |
| `reg` | int array | Device or register address array. |

## Node References and Named Arguments

In a `$ref` object, `"soc.clock0"` resolves from the tree root to `/soc/clock0`. References can also use labels or absolute slash paths.

```json5
{
    soc: {
        clock0: {
            ref_arg_names: ["channel", "flags"],
        },
    },
    sensor: {
        label: "sensor",
        clocks: [{ $ref: "soc.clock0", args: [3, 0x10] }],
    },
}
```

Arguments are optional unsigned 32-bit integers in positional order. The target can declare `ref_arg_names` to name the arguments and set their count. A target can also specify only `ref_arg_count`. If both are present, their counts must match. Names must be unique C identifiers. The names `LEN` and `EXISTS` and the prefix `IDX_` are reserved.

For this example, the generated header includes `LWDT_NODELABEL_sensor_P_clocks_IDX_0_ARGS_channel` and `LWDT_NODELABEL_sensor_P_clocks_IDX_0_ARGS_flags`. The corresponding `_ARGS_IDX_0` and `_ARGS_IDX_1` macros remain available.

Header generation and `--check` both validate explicit references after includes and overlays are merged. Missing targets and invalid argument values or counts fail the command. Omitting `args` supplies zero arguments.

## Reading Properties from C

```c
#include <lwdt/lwdt.h>
#include "lwdt_generated.h"

#define BOARD_NODE LWDT_NODELABEL(board)
#define LED_GPIO LWDT_PROP(BOARD_NODE, led_gpio)
#define LED_ACTIVE_LOW LWDT_PROP(BOARD_NODE, led_active_low)
```

Generated macros can be used in preprocessor expressions, static config structs, and driver instance declarations.
The generator emits a `_FOREACH(fn)` macro for array properties. It calls `fn` with each element in order. Use `--quiet` (or `-q`) to suppress success messages.

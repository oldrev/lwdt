# JSON5 设备树格式

在构建所用的 Python 环境里运行 `python -m pip install json5`。用顶层 `include: ["soc/esp32/esp32c3.lwdt"]` 加载共享片段。路径先相对于声明它的文件查找，再查 `--basedir`。构建先按顺序合并 include，再合并本地字段和 overlay。对象递归合并，数组和标量整值替换。

## 基础板型示例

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

## 常用属性

| 属性 | 类型 | 说明 |
| --- | --- | --- |
| `label` | string | 节点运行期名称，用于 `k_device_get_binding()`。 |
| `compatible` | string | 驱动匹配字符串，例如 `"esp32,i2c"`。 |
| `status` | string | `"okay"` 表示生成实例；`"disabled"` 表示跳过。缺省视为启用。 |
| `bus` | object / string | phandle 式总线引用，例如 `"i2c0"`。 |
| `reg` | int array | 设备地址或寄存器地址数组。 |

## 节点引用与命名参数

在 `$ref` 对象里，`"soc.clock0"` 从树根解析到 `/soc/clock0`。也可以用标签或斜杠开头的绝对路径引用节点。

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

可选的 `args` 按顺序填写 32 位无符号整数。目标节点可用 `ref_arg_names` 声明参数名和个数，也可以只用 `ref_arg_count` 声明个数。两者同时存在时，个数必须一致。参数名必须是互不重复的 C 标识符。`LEN`、`EXISTS` 和 `IDX_` 前缀为保留名称。

此例会生成 `LWDT_NODELABEL_sensor_P_clocks_IDX_0_ARGS_channel` 和 `LWDT_NODELABEL_sensor_P_clocks_IDX_0_ARGS_flags`。对应的 `_ARGS_IDX_0` 和 `_ARGS_IDX_1` 宏仍可使用。

生成头文件和执行 `--check` 都会在合并 include 和 overlay 后校验显式引用。目标不存在、参数值无效或个数不符时会报错。省略 `args` 视为零个参数。

## 从 C 读取属性

```c
#include <lwdt/lwdt.h>
#include "lwdt_generated.h"

#define BOARD_NODE LWDT_NODELABEL(board)
#define LED_GPIO LWDT_PROP(BOARD_NODE, led_gpio)
#define LED_ACTIVE_LOW LWDT_PROP(BOARD_NODE, led_active_low)
```

生成的宏可用于预处理器表达式、静态配置结构体和驱动实例定义。
生成器为数组属性提供 `_FOREACH(fn)` 宏，依次将每个元素传给 `fn`。通过 `--quiet`（或 `-q`）可隐藏成功提示。

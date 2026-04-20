# XT60 Tools 项目规划

## 1. 项目概述

本项目开发一个基于 XT60 接口的智能电源控制设备，支持 USB 键盘/鼠标无线控制后级电路的通断，并提供电压、电流、功率监测及多种保护功能。

### 1.1 硬件平台

| 组件 | 型号 | 规格 |
|------|------|------|
| MCU | CH32V203C8T6 | RV32IMAC, 144MHz, 64KB Flash, 20KB SRAM |
| 显示屏 | ST7789V | 1.14寸 IPS, 135x240 像素 |
| 输入电压 | 3S锂电池 | 11.1V ~ 12.6V |
| 电源芯片 | LMR16006 (DCDC) + RT9013 (LDO) | 输出 5V / 3.3V |

### 1.2 引脚分配

| 功能 | 引脚 | 说明 |
|------|------|------|
| USB | PB6/PB7 | USBFS_DM/DP |
| 电压采集 | PA1 | ADC_IN1 |
| 电流采集 | PA2 | ADC_IN2 |
| 输出控制 | PA3 | GPO, 控制 NMOS Gate |
| SPI 显示 | PA4-PA7, PB1 | RST/SCL/RS/SDA/CS |

---

## 2. 功能模块划分

### 2.1 底层驱动层 (Driver)

| 模块 | 文件 | 功能描述 |
|------|------|----------|
| GPIO | `drv_gpio.c/h` | 引脚配置、输出控制 |
| ADC | `drv_adc.c/h` | 电压/电流采集 |
| SPI | `drv_spi.c/h` | SPI 通信 |
| USB HID | `drv_usb_hid.c/h` | USB Host 模式，支持键盘/鼠标 |
| Flash | `drv_flash.c/h` | 内部 Flash 读写（配置存储） |
| Timer | `drv_timer.c/h` | 定时器、延时函数 |

### 2.2 硬件抽象层 (HAL)

| 模块 | 文件 | 功能描述 |
|------|------|----------|
| LCD | `hal_lcd.c/h` | ST7789V 显示驱动 |
| Keyboard | `hal_keyboard.c/h` | USB 键盘事件处理 |
| Mouse | `hal_mouse.c/h` | USB 鼠标事件处理 |
| Power | `hal_power.c/h` | 电压/电流/功率计算 |
| Switch | `hal_switch.c/h` | 输出开关控制 |

### 2.3 应用层 (App)

| 模块 | 文件 | 功能描述 |
|------|------|----------|
| UI | `app_ui.c/h` | 界面显示逻辑 |
| CMD | `app_cmd.c/h` | 命令行解析与执行 |
| Protection | `app_protection.c/h` | 欠压/过流/过功率保护 |
| Config | `app_config.c/h` | 配置管理与存储 |

### 2.4 主程序

| 模块 | 文件 | 功能描述 |
|------|------|----------|
| Main | `main.c` | 系统初始化、主循环 |

---

## 3. 开发任务清单

### 阶段一：底层驱动开发

- [ ] **T1.1** 系统时钟配置 (HSE 8MHz -> 144MHz)
- [ ] **T1.2** GPIO 驱动实现
- [ ] **T1.3** SPI 驱动实现
- [ ] **T1.4** ADC 驱动实现 (双通道采集)
- [ ] **T1.5** 定时器驱动实现
- [ ] **T1.6** Flash 读写驱动实现
- [ ] **T1.7** USB HID Host 驱动实现

### 阶段二：硬件抽象层开发

- [ ] **T2.1** ST7789V LCD 驱动实现
- [ ] **T2.2** 字体与图形库实现
- [ ] **T2.3** USB 键盘事件解析
- [ ] **T2.4** USB 鼠标事件解析
- [ ] **T2.5** 电压/电流/功率采集与计算
- [ ] **T2.6** 输出开关控制逻辑

### 阶段三：应用层开发

- [ ] **T3.1** UI 主界面实现
  - 电压显示 (U/V, 2位小数) | 消耗电量 / 记录最小电压
  - 电流显示 (I/A, 2位小数) | 运行时间 / 记录最大电流
  - 功率显示 (P/W, 2位小数) | - / 记录最大功率
  - 命令行显示
  - 记录模式切换显示
- [ ] **T3.2** UI 状态反馈实现
  - 用户开启: 绿色闪烁 1s
  - 用户关断: 红色闪烁 1s
  - 异常错误: 黄色闪烁 1s
- [ ] **T3.3** 输入控制功能
  - 默认输入: ArrowUp/PageUP/leftButton(上电), ArrowDown/PageDOWN/rightButton(下电), Tab/中键(切换)
  - 不提供运行时按键重绑定命令
- [ ] **T3.4** 命令行系统实现
  - 命令解析器
  - Ctrl+C 取消支持
- [ ] **T3.5** 欠压保护 (UV)
  - 默认开启, 阈值 11.5V, 检测时间 200ms
  - 命令: `set_UV`, `set_UV_DT`
- [ ] **T3.6** 过流保护 (OC)
  - 默认关闭, 阈值 10A, 检测时间 200ms
  - 命令: `set_OC`, `set_OC_DT`
- [ ] **T3.7** 过功率保护 (OP)
  - 默认关闭, 阈值 120W, 检测时间 200ms
  - 命令: `set_OP`, `set_OP_DT`
- [ ] **T3.8** 记录功能实现
  - 记录最小电压值
  - 记录最大电流值
  - 记录最大功率值
  - 命令: `record on/off`
- [ ] **T3.9** 配置存储与恢复
  - Flash 存储配置参数
  - 上电读取配置
  - `reset` 命令恢复默认
- [ ] **T3.10** 异常处理
  - USB 设备拔出时退出当前命令

### 阶段四：集成测试

- [ ] **T4.1** 各模块单元测试
- [ ] **T4.2** 系统集成测试
- [ ] **T4.3** 保护功能验证
- [ ] **T4.4** USB 兼容性测试

---

## 4. 数据结构定义

### 4.1 配置结构体

```c
typedef struct {
    // 欠压保护
    uint8_t  uv_enable;
    float    uv_threshold;    // 单位: V
    uint16_t uv_detect_time;  // 单位: ms

    // 过流保护
    uint8_t  oc_enable;
    float    oc_threshold;    // 单位: A
    uint16_t oc_detect_time;  // 单位: ms

    // 过功率保护
    uint8_t  op_enable;
    uint16_t op_threshold;    // 单位: W
    uint16_t op_detect_time;  // 单位: ms

    // 记录功能
    uint8_t record_enable;

    uint32_t crc;             // 校验值
} config_t;
```

### 4.2 默认配置值

```c
#define DEFAULT_UV_ENABLE    1
#define DEFAULT_UV_THRESHOLD 11.5f
#define DEFAULT_UV_DT        200

#define DEFAULT_OC_ENABLE    0
#define DEFAULT_OC_THRESHOLD 10.0f
#define DEFAULT_OC_DT        200

#define DEFAULT_OP_ENABLE    0
#define DEFAULT_OP_THRESHOLD 120
#define DEFAULT_OP_DT        200

#define DEFAULT_RECORD_ENABLE 0
```

---

## 5. 命令列表

| 命令 | 参数 | 功能 |
|------|------|------|
| `set_UV` | `<voltage:float>` | 设置欠压阈值 |
| `set_UV` | `on/off` | 开启/关闭欠压保护 |
| `set_UV_DT` | `<ms:int>` | 设置欠压检测持续时间 |
| `set_OC` | `<current:float>` | 设置过流阈值 |
| `set_OC` | `on/off` | 开启/关闭过流保护 |
| `set_OC_DT` | `<ms:int>` | 设置过流检测持续时间 |
| `set_OP` | `<power:int>` | 设置过功率阈值 |
| `set_OP` | `on/off` | 开启/关闭过功率保护 |
| `set_OP_DT` | `<ms:int>` | 设置过功率检测持续时间 |
| `record` | `on/off` | 开启/关闭记录功能 |
| `reset` | - | 重置所有配置为默认值 |

---

## 6. 目录结构

```
XT60_tools/
├── docs/                   # 文档
│   ├── project.md          # 项目介绍
│   ├── UI.md               # UI 设计
│   ├── cmd.md              # 命令说明
│   ├── data.md             # 默认数据
│   ├── test.md             # 测试用例
│   └── AIGC_project.md     # 项目规划 (本文件)
├── hardware/               # 硬件文档
│   ├── hardware.md         # 硬件规格
│   └── pinout.md           # 引脚定义
├── firmware/               # 固件源码
│   ├── driver/             # 底层驱动
│   ├── hal/                # 硬件抽象层
│   ├── app/                # 应用层
│   └── main.c              # 主程序
└── datasheet/              # 芯片手册
```

---

## 7. 依赖与工具

- **编译工具链**: RISC-V GCC
- **调试工具**: WCH-Link (SWD)
- **SDK**: CH32V203 官方 SDK
- **构建系统**: Makefile / CMake

---

## 8. 注意事项

1. **默认输入映射**: 键盘和鼠标动作固定，不提供运行时重绑定
2. **鼠标按键**: 固定映射为左键上电、右键下电、中键切换
3. **保护触发**: 欠压采用固定检测窗口，过流/过功率采用超限越大则越快关断的动态检测窗口
4. **USB 拔出**: 需立即退出当前命令执行

---

*文档生成日期: 2026-01-05*

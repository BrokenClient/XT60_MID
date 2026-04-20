# XT60 Tools

[中文 README](./README.md)

XT60 Tools is an XT60 power control project based on `CH32V203C8T6` and `RT-Thread`. It is used to switch downstream DC loads on and off, and provides voltage, current, and power display, along with undervoltage, overcurrent, overpower protection, and runtime recording features.

The repository currently includes:

- Firmware project
- Browser-based UI simulator
- Hardware and protocol documentation
- Draft public-facing product documents

## Features

- Control output switching directly with a USB keyboard or USB mouse
- Display real-time voltage, current, power, and runtime status on screen
- Support undervoltage, overcurrent, and overpower protection
- Record minimum voltage, maximum current, and maximum power
- Support key binding, screen rotation, and persistent configuration
- Provide a front-end simulator for interaction verification

## Typical Use Cases

- Output power control for battery-powered devices
- Load power management on test fixtures or lab benches
- Scenarios where operators need to control the load from a distance
- Development and debugging workflows that need power, protection, and runtime visibility

## Repository Layout

```text
XT60_tools/
├── embed/          Firmware project based on RT-Thread and CH32V203
│   ├── User/       Application code: ADC, USB, display, protocol, shell, app logic
│   ├── drivers/    Board-level drivers
│   ├── Peripheral/ MCU peripheral library
│   ├── Core/       Core system files
│   ├── Startup/    Startup files
│   ├── rtthread/   RT-Thread source tree
│   └── obj/        Build outputs and generated files
├── simulate/       Browser UI simulator
├── hardware/       Hardware notes and pin mapping
├── docs/           Project docs, UI/command docs, public materials
├── datasheet/      Reference materials
└── README_EN.md
```

## Hardware Overview

- MCU: `CH32V203C8T6`
- Display: `1.14"` IPS LCD, `172 x 320`, driven by `ST7789V`
- Input: XT60 male connector
- Output: XT60 female connector
- Control interface: USB 2.0 for keyboard or mouse

A typical input source is a 3S Li-ion battery pack. The MCU controls the output switching stage to connect or disconnect the downstream load.

## Quick Start

### 1. Build the Firmware

The firmware build directory is `embed/obj/`, and the project expects the `riscv-none-embed-*` toolchain.

```bash
make -C embed/obj all
```

Common output artifacts are generated under `embed/obj/`, including:

- `.elf`
- `.hex`
- `.lst`

To clean the build output:

```bash
make -C embed/obj clean
```

### 2. Run the UI Simulator

Start a local static file server:

```bash
python3 -m http.server 8000 --directory simulate
```

Then open:

```text
http://localhost:8000
```

The simulator entry point is [`simulate/index.html`](./simulate/index.html).

### 3. Use MounRiver Studio

If you use the MounRiver Studio / Eclipse workflow, import the project from `embed/.project` and build the `obj` configuration.

## Default Interaction

Default keyboard bindings:

- `ArrowUP`: power on
- `ArrowDown`: power off
- `tab`: toggle output state

Default mouse actions:

- Left button: power on
- Right button: power off
- Middle button: toggle output state

The device also supports more advanced configuration through shell commands, including protection thresholds, recording control, key binding, and screen rotation.

## Common Commands

```text
power on
power off
power tog

set-uv <voltage>
set-oc <current>
set-op <power>

record on
record off
record tog
record clear

rotate
reset
```

Notes:

- `set-uv`, `set-oc`, and `set-op` accept either a threshold value or `on/off/tog`
- Protection trips only after the out-of-range condition remains valid for the full detection window
- `reset` restores defaults and turns the output off

## Validation

There is no automated unit test suite in the repository yet. Recommended validation steps:

- Ensure the firmware builds successfully and expected artifacts are generated
- Verify output switching and protection behavior on real hardware
- Check the simulator UI layout and interaction feedback

Key scenarios:

- `set-uv`
- `set-oc`
- `set-op`
- `record on/off`
- `power on/off/tog`

## Documentation Index

### Public Documents

- [Product Brochure](./docs/public/product_brochure.md)
- [User Manual](./docs/public/user_manual.md)

### Internal Documents

- [Project Overview](./docs/project.md)
- [Command Reference](./docs/cmd.md)
- [UI Notes](./docs/UI.md)
- [Default Data Notes](./docs/data.md)
- [Test Notes](./docs/test.md)

### Hardware Documents

- [Hardware Overview](./hardware/hardware.md)
- [Pin Mapping](./hardware/pinout.md)

## Development Notes

- Main application code lives under `embed/User/` and `embed/drivers/`
- Avoid broad changes in `embed/rtthread/`, `embed/Peripheral/`, `embed/Core/`, and `embed/Startup/` unless necessary
- `embed/obj/` contains generated content and may be overwritten by regeneration
- Some documents contain the marker `<!-- 此文件禁止AI写入 -->`; updates to those files must follow project policy

## Version History

- `V0.1.0 26/01/05`: template project
- `V0.2.0 26/01/08`: ADD UI simulate

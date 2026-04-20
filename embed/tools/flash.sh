#!/usr/bin/env bash
###
 # @author: BC
 # @date: 26/03/15
 # @lastEditTime: 26/03/15
 # @description:
 # @note:
 # @version: 0.1.0
###
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
DEFAULT_IMAGE="${REPO_ROOT}/obj/CH32V203-RT-Thread.hex"
IMAGE_PATH="${1:-${DEFAULT_IMAGE}}"

OPENOCD_BIN="/usr/share/MRS2/MRS-linux-x64/resources/app/resources/linux/components/WCH/OpenOCD/OpenOCD/bin/openocd"
OPENOCD_CFG="/usr/share/MRS2/MRS-linux-x64/resources/app/resources/linux/components/WCH/OpenOCD/OpenOCD/bin/wch-riscv.cfg"

if [[ ! -x "${OPENOCD_BIN}" ]]; then
    echo "error: openocd not found: ${OPENOCD_BIN}" >&2
    exit 1
fi

if [[ ! -f "${OPENOCD_CFG}" ]]; then
    echo "error: openocd cfg not found: ${OPENOCD_CFG}" >&2
    exit 1
fi

if [[ ! -f "${IMAGE_PATH}" ]]; then
    echo "error: image not found: ${IMAGE_PATH}" >&2
    echo "hint: build first with 'bash tools/build.sh'" >&2
    exit 1
fi

echo "flash target: ${IMAGE_PATH}"
echo "download cfg: MCU=CH32V20x, addr=0x08000000, verify=yes, reset=yes"

"${OPENOCD_BIN}" \
    -f "${OPENOCD_CFG}" \
    -c "program ${IMAGE_PATH} verify reset exit"

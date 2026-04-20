#!/usr/bin/env bash
###
 # @author: BC
 # @date: 25/11/25
 # @lastEditTime: 26/03/14
 # @description: 
 # @note: 
 # @version: 0.1.0
### 
set -euo pipefail

# Build helper: cd to obj, add MRS RISC-V toolchain to PATH, run make -j12 all.
# Keeps env local to this script; doesn't pollute caller's shell.

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
OBJ_DIR="${REPO_ROOT}/obj"

TOOLCHAIN_BIN="/usr/share/MRS2/MRS-linux-x64/resources/app/resources/linux/components/WCH/Toolchain/RISC-V Embedded GCC15/bin"

export PATH="${PATH}:${TOOLCHAIN_BIN}"

cd "${OBJ_DIR}"
make -j12 all
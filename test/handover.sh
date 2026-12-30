#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# handover.sh <program to write>: builds handover.c, see there
set -euo pipefail; H=$(cd "$(dirname "$0")" && pwd); [ $# = 1 ] || { sed -n 4p "$0"; exit 2; }
arm=(); [ "$(uname -m)" != arm64 ] || arm=(-march=armv8-a+crc)
clang -O2 -Wall -Wextra -Wno-unused-function ${arm[@]+"${arm[@]}"} -o "$1" "$H/handover.c" "$H"/../{stage,settings,boot,board,machine,bare}.c

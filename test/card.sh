#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# card.sh: the SD card (card.cpp, SDHost.hpp) with a made-up card and controller (SDModel.hpp)
. "$(dirname "$0")/common.sh"; xcrun clang++ -std=c++20 -O2 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/t" "$H/card-test.cpp"; "$T/t" | grep -v '^ALL RIGHT$' || bad=1; bad=$((bad + PIPESTATUS[0])); end

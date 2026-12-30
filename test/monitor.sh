#!/bin/bash
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
# monitor.sh: a monitor that still waits for a scrambled signal is told that this one is plain (monitor.cpp), with a made-up board and made-up monitors
. "$(dirname "$0")/common.sh"; xcrun clang++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -I "$H/.." -o "$T/monitor-test" "$H/monitor-test.cpp"
is "who is told, who is left alone, and how long it takes at most" "$("$T/monitor-test" 2>&1 | head -12)" fine; end

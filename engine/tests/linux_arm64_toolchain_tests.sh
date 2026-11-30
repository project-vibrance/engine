#!/usr/bin/env bash
# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/../../scripts/linux-arm64-toolchain.sh"

temporary=$(mktemp -d)
trap 'rm -rf -- "$temporary"' EXIT
unset CMAKE_TOOLCHAIN_FILE
export VIBRANCE_ARM64_TOOLCHAIN_ROOT="$temporary/kit"
export VIBRANCE_ARM64_TOOLCHAIN_ARCHIVE="$temporary/kit.tar.gz"

mkdir -p "$temporary/archive/kit"
touch "$temporary/archive/kit/toolchain.cmake"
tar -czf "$VIBRANCE_ARM64_TOOLCHAIN_ARCHIVE" -C "$temporary/archive" kit

build="$temporary/build"
mkdir -p "$build/CMakeFiles/test"
printf 'CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/c++\n' > "$build/CMakeCache.txt"
printf 'set(CMAKE_SYSTEM_PROCESSOR "x86_64")\n' > "$build/CMakeFiles/test/CMakeSystem.cmake"

vibrance_select_arm64_toolchain x86_64 "$build"
test "${#linux_cross_args[@]}" -eq 0
test ! -e "$VIBRANCE_ARM64_TOOLCHAIN_ROOT"

vibrance_select_arm64_toolchain aarch64 "$build"
test "${linux_cross_args[0]}" = "-DCMAKE_TOOLCHAIN_FILE=$VIBRANCE_ARM64_TOOLCHAIN_ROOT/toolchain.cmake"
test ! -e "$build"
test -f "$build".previous.*/CMakeCache.txt
test -r "$VIBRANCE_ARM64_TOOLCHAIN_ROOT/toolchain.cmake"

mkdir -p "$build/CMakeFiles/test"
printf 'CMAKE_TOOLCHAIN_FILE:FILEPATH=%s/toolchain.cmake\n' "$VIBRANCE_ARM64_TOOLCHAIN_ROOT" > "$build/CMakeCache.txt"
printf 'set(CMAKE_SYSTEM_PROCESSOR "aarch64")\n' > "$build/CMakeFiles/test/CMakeSystem.cmake"
vibrance_select_arm64_toolchain aarch64 "$build"
test "${#linux_cross_args[@]}" -eq 0
test -f "$build/CMakeCache.txt"

sdk="$temporary/SDK with spaces"
mkdir -p "$sdk"
vibrance_select_arm64_toolchain aarch64 "$temporary/consumer" "$sdk"
test "${linux_cross_args[2]}" = "-DVIBRANCE_ARM64_ENGINE_SDK=$sdk"

export CMAKE_TOOLCHAIN_FILE="$temporary/custom-toolchain.cmake"
vibrance_select_arm64_toolchain aarch64 "$temporary/custom"
test "${#linux_cross_args[@]}" -eq 0
test "$CMAKE_TOOLCHAIN_FILE" = "$temporary/custom-toolchain.cmake"

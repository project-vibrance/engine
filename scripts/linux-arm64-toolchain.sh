# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

vibrance_unpack_arm64_toolchain() (
  set -e
  local kit=$1 archive=$2 temporary
  mkdir -p -- "$(dirname -- "$kit")"
  temporary=$(mktemp -d "${kit}.unpack.XXXXXX")
  trap 'rm -rf -- "$temporary"' EXIT
  tar -xzf "$archive" -C "$temporary" --strip-components=1
  if [[ ! -r "$temporary/toolchain.cmake" ]]; then
    printf 'The ARM64 archive is missing toolchain.cmake.\n' >&2
    exit 1
  fi
  mv -nT -- "$temporary" "$kit"
  if [[ ! -r "$kit/toolchain.cmake" ]]; then
    printf 'Could not install the ARM64 toolchain at %s.\n' "$kit" >&2
    exit 1
  fi
)

vibrance_select_arm64_toolchain() {
  linux_cross_args=()
  local target=$1 build_directory=$2 sdk=${3:-}
  if [[ "$target" != aarch64 || "$(uname -m)" != x86_64 ]]; then
    return 0
  fi

  local cache="$build_directory/CMakeCache.txt"
  local cached_toolchain= cached_base= cached_sdk= system= processor= reset=0
  if [[ -f "$cache" ]]; then
    cached_toolchain=$(sed -n 's/^CMAKE_TOOLCHAIN_FILE:[^=]*=//p' "$cache")
    cached_base=$(sed -n 's/^VIBRANCE_ARM64_BASE_TOOLCHAIN:[^=]*=//p' "$cache")
    cached_sdk=$(sed -n 's/^VIBRANCE_ARM64_ENGINE_SDK:[^=]*=//p' "$cache")
    for system in "$build_directory"/CMakeFiles/*/CMakeSystem.cmake; do
      if [[ -f "$system" ]]; then
        processor=$(sed -n 's/^set(CMAKE_SYSTEM_PROCESSOR "\([^"]*\)")$/\1/p' "$system")
      fi
    done
    if [[ -n "$processor" && "$processor" != aarch64 && "$processor" != arm64 ]]; then
      reset=1
    elif [[ -n "$cached_toolchain" &&
            ( ! -r "$cached_toolchain" ||
              ( -L "${cached_toolchain%/*}/work" && ! -d "${cached_toolchain%/*}/work/sysroot" ) ) ]]; then
      reset=1
    elif [[ -n "$cached_base" && ! -r "$cached_base" ]]; then
      reset=1
    elif [[ -n "$cached_sdk" && -n "$sdk" && ! "$cached_sdk" -ef "$sdk" ]]; then
      reset=1
    elif [[ -n "$cached_toolchain" || -n "$processor" ]]; then
      return 0
    fi
  fi

  if [[ -z "${CMAKE_TOOLCHAIN_FILE:-}" ]]; then
    local kit=${VIBRANCE_ARM64_TOOLCHAIN_ROOT:-"$HOME/dev/vibrance-arm64"}
    local archive=${VIBRANCE_ARM64_TOOLCHAIN_ARCHIVE:-"$HOME/vibrance-arm64.tar.gz"}
    if [[ ! -e "$kit" && -f "$archive" ]]; then
      printf 'Unpacking the ARM64 toolchain into %s\n' "$kit"
      vibrance_unpack_arm64_toolchain "$kit" "$archive"
    fi
    if [[ ! -r "$kit/toolchain.cmake" ]]; then
      printf 'Set CMAKE_TOOLCHAIN_FILE or provide an ARM64 toolchain at %s.\n' "$kit" >&2
      return 0
    fi

    kit=$(cd -- "$kit" && pwd)
    if [[ -n "$sdk" ]]; then
      sdk=$(cd -- "$sdk" && pwd)
      local wrapper="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/linux-arm64-sdk.cmake"
      linux_cross_args=(
        "-DCMAKE_TOOLCHAIN_FILE=$wrapper"
        "-DVIBRANCE_ARM64_BASE_TOOLCHAIN=$kit/toolchain.cmake"
        "-DVIBRANCE_ARM64_ENGINE_SDK=$sdk"
      )
    else
      linux_cross_args=("-DCMAKE_TOOLCHAIN_FILE=$kit/toolchain.cmake")
    fi
  fi

  if (( reset )); then
    local backup
    backup=$(mktemp -d "${build_directory}.previous.XXXXXX")
    mv -T -- "$build_directory" "$backup"
    printf 'Saved the previous build tree at %s\n' "$backup"
  fi
}

#!/usr/bin/env bash
# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

set -euo pipefail
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
if [[ "${1:-}" == clean ]]; then
  clean_dirs=("${SCRIPT_DIR}/build" "${SCRIPT_DIR}/install")
  if (( $# == 2 )) && [[ "$2" == --dist ]]; then
    clean_dirs+=("${SCRIPT_DIR}/dist")
  elif (( $# != 1 )); then
    echo "Usage: $0 clean [--dist]" >&2
    exit 2
  fi
  rm -rf -- "${clean_dirs[@]}"
  exit 0
fi

source "${SCRIPT_DIR}/scripts/build-logging.sh"
vibrance_logged_build engine "${BASH_SOURCE[0]}" "$@"

set -x

cd "${SCRIPT_DIR}"



KWIN_GLASS=auto
PACKAGE_SDK=0
BUILD_ARGS=()
for argument in "$@"; do
  case "${argument}" in
    package) PACKAGE_SDK=1 ;;
    --kwin-glass) KWIN_GLASS=build ;;
    --install-kwin-glass) KWIN_GLASS=install ;;
    --no-kwin-glass) KWIN_GLASS=off ;;
    *) BUILD_ARGS+=("${argument}") ;;
  esac
done
set -- ${BUILD_ARGS[@]+"${BUILD_ARGS[@]}"}

case "${1:-Debug}" in
  Debug|debug) BUILD_TYPE=Debug ;;
  Release|release) BUILD_TYPE=Release ;;
  *) echo "Expected Debug or Release as the first argument." >&2; exit 1 ;;
esac
if (( $# > 3 )); then
  echo "Usage: $0 [Debug|Release] [SDK install prefix|platform] [platform] [package] [--kwin-glass|--install-kwin-glass|--no-kwin-glass]" >&2
  exit 1
fi

PLATFORM=$(uname -s)
if [[ "${PLATFORM}" != Linux && "${KWIN_GLASS}" =~ ^(build|install)$ ]]; then
  echo "The KWin Liquid Glass build options require Linux." >&2
  exit 1
fi
ARCH=native
INSTALL_DIR="${SCRIPT_DIR}/install"
DEFAULT_INSTALL_DIR=1

if [[ $# -ge 2 ]] && [[ "${2}" =~ ^(native|silicon|intel|all)$ ]]; then
  ARCH="${2}"
elif [[ $# -ge 2 ]]; then
  INSTALL_DIR="${2:-${INSTALL_DIR}}"
  if [[ -n "${2}" ]]; then DEFAULT_INSTALL_DIR=0; fi
  if [[ $# -ge 3 ]]; then
    ARCH="${3}"
  fi
fi

if [[ "${INSTALL_DIR}" != /* ]]; then
  INSTALL_DIR="${SCRIPT_DIR}/${INSTALL_DIR}"
fi
if [[ "${PLATFORM}" == Darwin ]]; then
  MACOS_SDK=${SDKROOT:-$(xcrun --sdk macosx --show-sdk-path)}
  if [[ "${ARCH}" == native ]]; then
    case "$(uname -m)" in
      arm64) ARCH=silicon ;;
      x86_64) ARCH=intel ;;
      *) echo "Unsupported macOS host architecture." >&2; exit 1 ;;
    esac
  fi
  case "${ARCH}" in
    silicon|intel) ARCHITECTURES=("${ARCH}") ;;
    all) ARCHITECTURES=(silicon intel) ;;
    *) echo "Expected native, silicon, intel, or all as the platform." >&2; exit 1 ;;
  esac
elif [[ "${PLATFORM}" == Linux ]]; then
  source "${SCRIPT_DIR}/scripts/linux-arm64-toolchain.sh"
  LINUX_HOST_ARCH=$(uname -m)
  if [[ "${LINUX_HOST_ARCH}" == arm64 ]]; then LINUX_HOST_ARCH=aarch64; fi
  case "${ARCH}" in
    native)
      case "${VIBRANCE_LINUX_ARCH:-${LINUX_HOST_ARCH}}" in
        x86_64) ARCHITECTURES=(x86_64) ;;
        aarch64|arm64) ARCHITECTURES=(aarch64) ;;
        *) echo "Expected x86_64 or aarch64 for VIBRANCE_LINUX_ARCH." >&2; exit 1 ;;
      esac
      ;;
    all)
      case "${LINUX_HOST_ARCH}" in
        x86_64) ARCHITECTURES=(x86_64 aarch64) ;;
        aarch64) ARCHITECTURES=(aarch64 x86_64) ;;
        *) echo "Linux all builds require an x86-64 or ARM64 host." >&2; exit 1 ;;
      esac
      ;;
    *) echo "Expected native or all as the Linux platform." >&2; exit 1 ;;
  esac
  if [[ "${KWIN_GLASS}" =~ ^(build|install)$ && "${ARCHITECTURES[0]}" != "${LINUX_HOST_ARCH}" ]]; then
    echo "Build KWin Liquid Glass with the native Linux target or all." >&2
    exit 1
  fi
else
  if [[ "${ARCH}" != native ]]; then
    echo "Platform selection is supported on Linux and macOS." >&2
    exit 1
  fi
  ARCHITECTURES=(native)
fi

mkdir -p build
echo "${BUILD_TYPE}" > build/.active_build
for TARGET_ARCH in "${ARCHITECTURES[@]}"; do (
  CONFIGURE_ARGS=()
  TARGET_DIR="build/${BUILD_TYPE}"
  PREFIX="${INSTALL_DIR}"
  if [[ "${PLATFORM}" == Darwin ]]; then
    if [[ "${TARGET_ARCH}" == silicon ]]; then
      CMAKE_ARCH="arm64"
      PLATFORM_NAME="macos-silicon"
    else
      CMAKE_ARCH="x86_64"
      PLATFORM_NAME="macos-intel"
    fi
    TARGET_DIR="build/${PLATFORM_NAME}/${BUILD_TYPE}"
    CONFIGURE_ARGS+=("-DCMAKE_OSX_SYSROOT=${MACOS_SDK}" "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_ARCH}" "-DCMAKE_OSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET:-13.0}")
    if [[ "${ARCH}" == all || "${DEFAULT_INSTALL_DIR}" == 1 ]]; then
      PREFIX="${INSTALL_DIR}/${PLATFORM_NAME}"
    fi
  elif [[ "${PLATFORM}" == Linux ]]; then
    TARGET_DIR="build/${TARGET_ARCH}/${BUILD_TYPE}"
    if [[ "${ARCH}" == all || "${DEFAULT_INSTALL_DIR}" == 1 ]]; then
      PREFIX="${INSTALL_DIR}/linux-${TARGET_ARCH}"
    fi
    if [[ "${ARCH}" == all && "${TARGET_ARCH}" == "${LINUX_HOST_ARCH}" ]]; then
      unset CMAKE_TOOLCHAIN_FILE
    fi
    vibrance_select_arm64_toolchain "${TARGET_ARCH}" "${TARGET_DIR}"
    CONFIGURE_ARGS+=("-DVIBRANCE_EXPECTED_LINUX_PLATFORM=linux-${TARGET_ARCH}" "${linux_cross_args[@]}")
  fi
  echo "Building vibrance-engine ${BUILD_TYPE} (${TARGET_ARCH})"
  echo "Installing vibrance-engine SDK to: ${PREFIX}"
  cmake -S "${SCRIPT_DIR}" -B "${TARGET_DIR}" \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
    ${CONFIGURE_ARGS[@]+"${CONFIGURE_ARGS[@]}"}
  cmake --build "${TARGET_DIR}" --config "${BUILD_TYPE}" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}" --verbose
  cmake --install "${TARGET_DIR}" --prefix "${PREFIX}" --config "${BUILD_TYPE}"
  if [[ "${PLATFORM}" == Linux && "${TARGET_ARCH}" == "${LINUX_HOST_ARCH}" && "${KWIN_GLASS}" != off ]]; then
    glass_builder=("${SCRIPT_DIR}/scripts/build-kwin-liquid-glass.sh" "${PREFIX}" "${SCRIPT_DIR}/${TARGET_DIR}/kwin-liquid-glass" "${KWIN_GLASS}")
    if [[ "${KWIN_GLASS}" == auto ]]; then
      if ! bash "${glass_builder[@]}"; then
        printf '%s\n' "KWin Liquid Glass could not be staged. The engine SDK build completed." >&2
      fi
    else
      bash "${glass_builder[@]}"
    fi
  fi
  if (( PACKAGE_SDK )); then
    cmake "-DSDK_BUILD_DIR=${TARGET_DIR}" "-DSDK_CONFIGURATION=${BUILD_TYPE}" \
      -P "${SCRIPT_DIR}/scripts/package-engine-sdk.cmake"
  fi
); done

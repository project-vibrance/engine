#!/usr/bin/env bash
# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

set -euo pipefail

sdk=$(cd -- "$1" && pwd -P)
cache=$2
action=$3
assets="${sdk}/share/vibrance_engine"
patch="${assets}/patches/vibrance-kwin-liquid-glass-6.8.patch"
release=20261016-6.8.0-support
archive_hash=9c2a987eecf426e75117f4ef260619abadd151651eb756929e6fb25b5bfbf0a3

fail() {
  printf '%s\n' "$*" >&2
  exit 1
}

if [[ "${action}" == install ]]; then
  [[ "${XDG_SESSION_TYPE:-}" != x11 ]] ||
    fail "Vibrance Liquid Glass requires a KWin Wayland session. It supports X11 apps through XWayland."
  command -v kwriteconfig6 >/dev/null || fail "Install the KDE Frameworks 6 configuration tools to enable the effect."
fi

cmake_args=()
if [[ "${action}" != build ]]; then
  version=$(QT_QPA_PLATFORM=offscreen kwin_wayland --version 2>/dev/null || true)
  if [[ "${version}" =~ ^kwin[[:space:]]+(6\.8(\.[[:digit:]]+)?)$ ]]; then
    cmake_args+=("-DVIBRANCE_KWIN_VERSION=${BASH_REMATCH[1]}")
  elif [[ "${action}" == auto ]]; then
    exit 0
  else
    fail "Installing Vibrance Liquid Glass requires KWin Wayland 6.8. Found ${version:-no compatible compositor}."
  fi
else
  cmake_args+=(-DVIBRANCE_KWIN_VERSION=)
fi

qtpaths=
if command -v qtpaths6 >/dev/null; then
  qtpaths=qtpaths6
elif command -v qtpaths >/dev/null && [[ "$(qtpaths --qt-version 2>/dev/null)" == 6.* ]]; then
  qtpaths=qtpaths
fi

plugins=
qt_libs=
if [[ -n "${qtpaths}" ]]; then
  plugins=$("${qtpaths}" --query QT_INSTALL_PLUGINS)
  qt_libs=$("${qtpaths}" --query QT_INSTALL_LIBS)
  qt_prefix=$("${qtpaths}" --query QT_INSTALL_PREFIX)
  if [[ "${qt_prefix}" == /* && "${plugins}" == "${qt_prefix%/}/"* ]]; then
    cmake_args+=("-DKDE_INSTALL_PLUGINDIR=${plugins#"${qt_prefix%/}/"}")
  fi
fi
if [[ "${action}" == install && ( "${plugins}" != /* || ! -d "${plugins}" ) ]]; then
  fail "Could not locate the system plug-in directory using Qt 6 qtpaths."
fi

if [[ "${action}" == auto && -z "${VIBRANCE_KWIN_GLASS_CMAKE_PREFIX_PATH:-}${CMAKE_PREFIX_PATH:-}" &&
      ! -f "${qt_libs}/cmake/KWin/KWinConfig.cmake" ]]; then
  printf '%s\n' "Skipping KWin Liquid Glass staging. CMake needs the matching KWin development package."
  exit 0
fi

mkdir -p "${cache}"
archive=${VIBRANCE_KWIN_GLASS_ARCHIVE:-"${cache}/source.tar.gz"}
source_dir="${cache}/source"
build_dir="${cache}/build"
work=$(mktemp -d "${cache}/.prepare.XXXXXX")
trap 'rm -rf -- "${work}"' EXIT

verify_archive() {
  local found
  found=$(sha256sum < "$1")
  [[ "${found%% *}" == "${archive_hash}" ]] || fail "Unexpected KWin Glass checksum for $1."
}

if [[ -z "${VIBRANCE_KWIN_GLASS_ARCHIVE:-}" && ! -f "${archive}" ]]; then
  curl --fail --location --silent --show-error --retry 2 \
    "https://codeload.github.com/4v3ngR/kwin-effects-glass/tar.gz/refs/tags/${release}" \
    --output "${work}/source.tar.gz"
  verify_archive "${work}/source.tar.gz"
  mv -- "${work}/source.tar.gz" "${archive}"
else
  verify_archive "${archive}"
fi

if [[ ! -f "${source_dir}/CMakeLists.txt" ]] || ! cmp -s -- "${patch}" "${source_dir}/.vibrance.patch"; then
  mkdir "${work}/source"
  tar -xzf "${archive}" --strip-components=1 -C "${work}/source"
  GIT_CEILING_DIRECTORIES="${cache}" git -C "${work}/source" apply "${patch}"
  cp -- "${patch}" "${work}/source/.vibrance.patch"
  rm -rf -- "${source_dir}"
  mv -- "${work}/source" "${source_dir}"
fi

if [[ ! -f "${build_dir}/CMakeCache.txt" && -z "${CMAKE_GENERATOR:-}" ]] && command -v ninja >/dev/null; then
  cmake_args+=(-G Ninja)
fi
if [[ -n "${VIBRANCE_KWIN_GLASS_CMAKE_PREFIX_PATH:-}" ]]; then
  cmake_args+=("-DCMAKE_PREFIX_PATH=${VIBRANCE_KWIN_GLASS_CMAKE_PREFIX_PATH}")
fi
cmake -S "${source_dir}" -B "${build_dir}" \
  -DCMAKE_TOOLCHAIN_FILE= -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${sdk}" \
  -DGLASS_WAYLAND=ON -DGLASS_X11=OFF -DKDE_INSTALL_USE_QT_SYS_PATHS=OFF \
  "-DVIBRANCE_LIQUID_GLASS_PROTOCOL=${assets}/protocols/vibrance-liquid-glass-v1.xml" \
  "-DVIBRANCE_LIQUID_GLASS_PROFILE=${sdk}/include/vibranceUI/graphics/liquid_glass_refraction.h" \
  "${cmake_args[@]}"
cmake --build "${build_dir}" --config Release --target glass --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
cmake --install "${build_dir}" --config Release --prefix "${sdk}"

module=$(< "${build_dir}/install_manifest.txt")
[[ "${module}" == "${sdk}/"*/kwin/effects/plugins/vibrance_liquid_glass.so && -f "${module}" ]] ||
  fail "Could not locate the staged Vibrance Liquid Glass module."
printf 'Staged Vibrance Liquid Glass at %s\n' "${module}"

kwin_effect() {
  command -v gdbus >/dev/null || return 1
  gdbus call --session --timeout 5 --dest org.kde.KWin --object-path /Effects \
    --method "org.kde.kwin.Effects.$1" vibrance_liquid_glass
}

if [[ "${action}" == install ]]; then
  destination="${plugins}/kwin/effects/plugins/${module##*/}"
  loaded=$(kwin_effect isEffectLoaded 2>/dev/null || true)
  changed=false
  if cmp -s -- "${module}" "${destination}"; then
    printf 'Vibrance Liquid Glass is already installed at %s\n' "${destination}"
  else
    install_command=(install -D --backup=numbered -m 0755 -- "${module}" "${destination}")
    if (( EUID != 0 )); then
      install_command=(sudo "${install_command[@]}")
    fi
    "${install_command[@]}"
    changed=true
    printf 'Installed Vibrance Liquid Glass at %s\n' "${destination}"
  fi

  kwriteconfig6 --file kwinrc --group Plugins --key vibrance_liquid_glassEnabled --type bool --notify true
  if [[ "${loaded}" == '(true,)' && "${changed}" == true ]]; then
    printf 'Sign out of Plasma and back in to load the updated module.\n'
  elif [[ "${loaded}" == '(true,)' ]] ||
       [[ "$(kwin_effect loadEffect 2>/dev/null || true)" == '(true,)' ]] ||
       [[ "$(kwin_effect isEffectLoaded 2>/dev/null || true)" == '(true,)' ]]; then
    printf 'Vibrance Liquid Glass is enabled and loaded.\n'
  else
    printf 'Vibrance Liquid Glass is enabled for the next Plasma session.\n'
  fi
fi

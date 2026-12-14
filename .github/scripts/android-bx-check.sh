#!/usr/bin/env bash
# Compile-check bx against the NDK's Bionic headers at the given Android API
# levels (default: 28, labelle-android's minSdk, and 34). Zig's plain
# `aarch64-linux-android` target defaults to a newer API level, so a call that
# Bionic only declares for newer levels (posix_spawn_file_actions_addchdir_np,
# API 34) compiles there and breaks only in the app build.
#
# Usage: ANDROID_NDK_HOME=/path/to/ndk .github/scripts/android-bx-check.sh [api...]
# Run from the repository root.
set -euo pipefail

ndk="${ANDROID_NDK_HOME:?set ANDROID_NDK_HOME to an NDK (r27c or newer)}"
include=""
for dir in "$ndk"/toolchains/llvm/prebuilt/*/sysroot/usr/include; do
  if [ -d "$dir" ]; then include="$dir"; break; fi
done
if [ -z "$include" ]; then
  echo "no NDK sysroot under $ndk/toolchains/llvm/prebuilt" >&2
  exit 1
fi

if [ "$#" -eq 0 ]; then set -- 28 34; fi

for api in "$@"; do
  echo "bx: aarch64-linux-android.$api"
  zig build-obj -fno-emit-bin \
    -target "aarch64-linux-android.$api" \
    -cflags -std=c++20 -fno-exceptions -fno-rtti \
      -D__STDC_LIMIT_MACROS=1 -D__STDC_FORMAT_MACROS=1 -D__STDC_CONSTANT_MACROS=1 \
      -DBX_CONFIG_DEBUG=0 \
    -- libs/bx/src/amalgamated.cpp \
    -Ilibs/bx/include/compat/linux -Ilibs/bx/include -Ilibs/bx/3rdparty \
    -isystem "$include" -isystem "$include/aarch64-linux-android" \
    -lc++ --name bx-android-check
done

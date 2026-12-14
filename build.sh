#!/bin/sh
set -e

MODE="${1:-release}"
NAPPGUI_ROOT="${NAPPGUI_ROOT:-/usr/local/nappgui}"
APP=willdo_desktop

case "$MODE" in
  debug|gdb)
    BUILD_TYPE=Debug
    EXTRA_FLAGS=""
    ;;
  asan)
    BUILD_TYPE=Debug
    EXTRA_FLAGS="-DCMAKE_C_FLAGS=-fsanitize=address -DCMAKE_CXX_FLAGS=-fsanitize=address -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address"
    ;;
  *)
    BUILD_TYPE=Release
    EXTRA_FLAGS=""
    ;;
esac

rm -rf build
cmake -S . -B build -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DCMAKE_INSTALL_PREFIX="$NAPPGUI_ROOT" $EXTRA_FLAGS
cmake --build build

APP_BUNDLE=""
for candidate in \
  "build/Release/bin/$APP.app" \
  "build/Debug/bin/$APP.app" \
  "build/$APP.app"; do
  if [ -d "$candidate" ]; then
    APP_BUNDLE="$candidate"
    break
  fi
done

BIN=""
for candidate in \
  "build/Release/bin/$APP" \
  "build/Debug/bin/$APP" \
  "build/$APP.app/Contents/MacOS/$APP" \
  "build/$APP"; do
  if [ -x "$candidate" ]; then
    BIN="$candidate"
    break
  fi
done

if [ -z "$BIN" ] && [ -z "$APP_BUNDLE" ]; then
  echo "Built binary not found."
  exit 1
fi

if [ "$MODE" = "gdb" ]; then
  if command -v gdb >/dev/null 2>&1; then
    exec gdb -ex run -ex bt --args "$BIN"
  elif command -v lldb >/dev/null 2>&1; then
    exec lldb -o run -o bt -- "$BIN"
  else
    echo "No gdb/lldb found. Install gdb or run ./build.sh asan."
    exit 1
  fi
fi

case "$(uname)" in
  Darwin)
    if [ "$BUILD_TYPE" = "Debug" ]; then
      exec "$BIN"
    elif [ -n "$APP_BUNDLE" ]; then
      open "$APP_BUNDLE"
    else
      exec "$BIN"
    fi
    ;;
  *)
    exec "$BIN"
    ;;
esac

#!/bin/bash
# merOS Shield Android: motoru arm64 paylasilan kutuphanesine derler (Zig + Bionic sysroot)
# Gereken: ZIG_LIBC (sysroot yollari), python3 -m ziglang
set -e
cd "$(dirname "$0")/.."
OUT=${OUT:-/home/claude/android/obj}
mkdir -p $OUT
CXX="python3 -m ziglang c++ -target aarch64-linux-android"
FLAGS="-std=c++17 -O2 -fPIC -fexceptions -ffunction-sections -fdata-sections -w -DMEROS_ANDROID -DNOMINMAX -Isrc/js -Isrc -Iandroid/jni/shim -Iandroid/jni"
SRCS="src/url.cpp src/html.cpp src/dom.cpp src/css.cpp src/style.cpp src/layout.cpp src/json.cpp src/youtube.cpp src/updater_common.cpp src/ws_core.cpp
 src/js/js_builtins.cpp src/js/js_builtins2.cpp src/js/js_dom.cpp src/js/js_interp.cpp src/js/js_parser.cpp src/js/js_runtime.cpp
 src/media/mp4.cpp src/media/yt_stream.cpp $EXTRA"
pids=()
for s in $SRCS; do
  o=$OUT/$(echo $s | tr '/' '_').o
  if [ ! -f $o ] || [ $s -nt $o ] || [ src/js/js.h -nt $o ] || [ src/js/js_regex.h -nt $o ] || [ android/jni/shim/windows.h -nt $o ]; then
    ( $CXX $FLAGS -c $s -o $o 2>$o.err || { echo "HATA: $s"; head -20 $o.err; exit 1; } ) &
    pids+=($!)
  fi
done
fail=0
for p in "${pids[@]}"; do wait $p || fail=1; done
exit $fail

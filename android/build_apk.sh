#!/bin/bash
# merOS Shield Android (deneysel): libmeros.so + classes.dex + manifest -> imzali APK
# Gereken: ZIG_LIBC (Bionic sysroot yollari), python3 -m ziglang, python3 cryptography
set -e
cd "$(dirname "$0")/.."
W=${W:-/home/claude/android}
L=${SYSLIB:-$W/sysroot/usr/lib/aarch64-linux-android/29}
EXTRA="src/blocklist.cpp android/jni/meros_android.cpp android/jni/stubs_android.cpp src/js/js_media.cpp src/media/media_player.cpp android/jni/ui_android.cpp" \
  OUT=$W/obj bash android/build_native.sh
python3 -m ziglang c++ -target aarch64-linux-android -shared -fPIC -O2 -Wl,--gc-sections -Wl,-soname,libmeros.so \
  -Wl,-z,max-page-size=16384 $W/obj/*.o -o $W/libmeros.so $L/libm.so $L/libdl.so
llvm-strip --strip-unneeded $W/libmeros.so
(cd android/tools && python3 classes.py $W/classes.dex)
mkdir -p $W/res && python3 android/tools/icon.py $W/res
python3 android/tools/apkbuild.py $W/merOS-Shield-0.6-deneysel.apk android/AndroidManifest.xml $W/classes.dex $W/libmeros.so \
  android/keys/debug_key.pem android/keys/debug_cert.der $W/res

#!/bin/sh
# Builds SlateLauncher (armv7, iOS 7 and later) on a Linux computer.
#
#   build.sh OUTDIR
#
# Needs clang (any recent one: it writes armv7 Mach-O objects) and python3.
# No Apple SDK, no Apple linker: mini-uikit.h has the declarations and
# machlink.py links the one object.  The result is unsigned; the installer
# signs it on the iPad with `ldid -S`.
set -e
cd "$(dirname "$0")"
OUT=${1:?usage: build.sh OUTDIR}
mkdir -p "$OUT"
clang -target armv7-apple-ios7.0 -marm -Os -Wall -Wno-objc-root-class \
      -fno-common -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-objc-arc \
      -c SlateLauncher.m -o "$OUT/SlateLauncher.o"
python3 machlink.py "$OUT/SlateLauncher.o" -o "$OUT/SlateLauncher" \
      --lib /usr/lib/libSystem.B.dylib --lib /usr/lib/libobjc.A.dylib \
      --lib /System/Library/Frameworks/CoreFoundation.framework/CoreFoundation \
      --lib /System/Library/Frameworks/Foundation.framework/Foundation \
      --lib /System/Library/Frameworks/CoreGraphics.framework/CoreGraphics \
      --lib /System/Library/Frameworks/QuartzCore.framework/QuartzCore \
      --lib /System/Library/Frameworks/UIKit.framework/UIKit

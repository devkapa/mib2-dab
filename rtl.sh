#!/bin/sh
# Compiles librtlsdr into a folder: rtl.sh <folder> <compiler and flags ...>
set -eu
o=$1; shift; H=$(cd "$(dirname -- "$0")" && pwd); R="$H/third_party/librtlsdr-2.0.3"
for f in "$R"/src/*.c; do ( "$@" -w -I"$H/src/usb" -I"$R/include" -c "$f" -o "$o/rtl_$(basename "$f" .c).o" || : > "$o/failed" ) & done; wait
[ ! -e "$o/failed" ]

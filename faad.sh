#!/bin/sh
# Compiles FAAD2 into a folder: faad.sh <folder> <compiler and flags ...>
set -eu
o=$1; shift; F="$(cd "$(dirname -- "$0")" && pwd)/third_party/faad2-2.11.4"; n=0
for f in "$F"/libfaad/*.c; do b=$(basename "$f" .c); ( "$@" -w -DHAVE_STDINT_H -DHAVE_INTTYPES_H -DHAVE_STRING_H -DHAVE_SYS_TYPES_H -DHAVE_LRINTF -DPACKAGE_VERSION='"2.11.4"' -I"$F/include" -I"$F/libfaad" -c "$f" -o "$o/faad_$b.o" || : > "$o/failed" ) & n=$((n+1)); [ $((n % 8)) != 0 ] || wait; done; wait
[ ! -e "$o/failed" ]

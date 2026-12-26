#!/bin/sh
# The receiver for the unit (QNX 6.5, ARMv7 with NEON): sh build.sh -> bin/dabd, bin/dabbench, bin/dabsound. Needs clang and an ARM ELF linker (LD, default arm-none-eabi-ld; ld.lld works too).
# No QNX SDK and no file of the unit is needed: the program is linked against empty stand-ins that carry only the names it uses; the unit's own libraries are used when it runs.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); LD=${LD:-arm-none-eabi-ld}; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT; mkdir -p "$here/bin"
B="--target=armv7-unknown-none-eabi -march=armv7-a -mcpu=cortex-a9 -marm -std=gnu11"; T="$B -Wall -Wextra -Werror"
U="-mfloat-abi=softfp -mfpu=neon -O2 -ffreestanding -I$here/unit-include"; FI="-I$here/third_party/faad2-2.11.4/include"
clang $T -mfloat-abi=soft -c "$here/src/unit/crt0.S" -o "$o/crt0.o"; clang $T -mfloat-abi=soft -O2 -fno-builtin -c "$here/src/unit/aeabi.c" -o "$o/aeabi.o"
clang $T -mfloat-abi=softfp -mfpu=neon -O3 -ffast-math -ffreestanding -I"$here/unit-include" -c "$here/src/dab.c" -o "$o/dab.o"
clang $T $U -c "$here/src/dabbench.c" -o "$o/bench.o"; clang $T $U $FI -DSOUND -c "$here/src/dabbench.c" -o "$o/sound.o"
clang $T $U $FI -c "$here/src/dabaudio.c" -o "$o/dabaudio.o"; clang $T $U $FI -c "$here/src/dabd.c" -o "$o/dabd.o"
mkdir "$o/r"; sh "$here/rtl.sh" "$o/r" clang $B $U -DTALK; clang $T $U -DTALK -c "$here/src/usb/usb.c" -o "$o/usb.o"; clang $T $U -DTALK -I"$here/third_party/librtlsdr-2.0.3/include" -c "$here/src/stick.c" -o "$o/stick.o"
mkdir "$o/f"; sh "$here/faad.sh" "$o/f" clang $B $U -O3 -ffast-math
stub() { n=$1; so=$2; shift 2; for s in "$@"; do echo "void $s(void) { }"; done > "$o/$n.c"; clang $B -mfloat-abi=soft -fPIC -fno-builtin -w -c "$o/$n.c" -o "$o/$n.o"; $LD -shared -soname "$so" -o "$o/$n.so" "$o/$n.o"; }
stub libc libc.so.3 __aeabi_idiv __aeabi_uidiv __aeabi_idivmod __aeabi_uidivmod __aeabi_ldivmod __aeabi_uldivmod abs atoi calloc clock clock_gettime close dlopen dlsym exit free malloc memcmp memcpy memmove memset open printf pthread_create read signal sleep snprintf strchr strcmp strtoul usleep write
stub libm libm.so.2 cos exp log pow sin sqrt
stub libsocket libsocket.so.3 accept bind connect inet_addr listen recv send setsockopt socket
L="$LD --dynamic-linker /usr/lib/ldqnx.so.2 -e _start $o/crt0.o"
$L "$o/bench.o" "$o/dab.o" "$o/aeabi.o" "$o/libc.so" -o "$here/bin/dabbench"
$L "$o/sound.o" "$o/dab.o" "$o/dabaudio.o" "$o"/f/faad_*.o "$o/aeabi.o" "$o/libc.so" "$o/libm.so" -o "$here/bin/dabsound"
$L "$o/dabd.o" "$o/stick.o" "$o/usb.o" "$o"/r/rtl_*.o "$o/dab.o" "$o/dabaudio.o" "$o"/f/faad_*.o "$o/aeabi.o" "$o/libc.so" "$o/libsocket.so" "$o/libm.so" -o "$here/bin/dabd"
if [ "${1:-}" = test ]; then   # the pretend stick for the emulated unit: put it in front of the real library with LD_LIBRARY_PATH; never on a real unit
  stub libt libc.so.3 __aeabi_idiv __aeabi_uidiv atoi calloc close exit free getenv malloc memcpy memset open pthread_create read sleep snprintf strchr strcmp strlen usleep write
  mkdir -p "$here/bin/test"; clang $B -mfloat-abi=softfp -mfpu=neon -O2 -ffreestanding -fPIC -I"$here/unit-include" -w -c "$here/test/fakeusb.c" -o "$o/fake.o"; $LD -shared -soname libusbdi.so.2 "$o/fake.o" "$o/aeabi.o" "$o/libt.so" "$o/libsocket.so" -o "$here/bin/test/libusbdi.so.2"; fi
ls -l "$here/bin"

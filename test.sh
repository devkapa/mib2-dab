#!/bin/sh
# Receiver core against the test transmitter, all cases at the same time (about 45 s): sh test.sh
set -eu
cd "$(dirname -- "$0")"; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
${CC:-clang} -std=gnu11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -g src/dab.c test/test_dab.c -lm -o "$d/t"
F=third_party/faad2-2.11.4; sh faad.sh "$d" ${CC:-clang} -O2
${CC:-clang} -std=gnu11 -O2 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined -g -DHAVE_STDINT_H -DHAVE_INTTYPES_H -DHAVE_STRING_H -DHAVE_LRINTF -I$F/include -I$F/libfaad test/test_audio.c src/dab.c src/dabaudio.c "$d"/faad_*.o -lm -o "$d/a"
R=third_party/librtlsdr-2.0.3; sh rtl.sh "$d" ${CC:-clang} -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined; ${CC:-clang} -std=gnu11 -O2 -Wall -Wextra -shared -fPIC test/fakeusb.c -o "$d/fakeusb.so"
X="-DHAVE_STDINT_H -DHAVE_INTTYPES_H -DHAVE_STRING_H -DHAVE_LRINTF -I$F/include -I$F/libfaad"
${CC:-clang} -std=gnu11 -O2 -Wall -Wextra -Wno-unused-function -DH11_READY test/dabair.c src/dab.c -lm -o "$d/dabair"
${CC:-clang} -std=gnu11 -O2 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -g $X -I$R/include -DUSBDI="\"$d/fakeusb.so\"" src/dabd.c src/stick.c src/usb/usb.c "$d"/rtl_*.o src/dab.c src/dabaudio.c "$d"/faad_*.o -lm -o "$d/dabd"
for k in scan play usbscan usbplay usbhang usbbad; do mkdir "$d/w$k"; ( python3 test/test_dabd.py "$d/dabair" "$d/dabd" "$d/w$k" $k > "$d/q$k" 2>&1 || : > "$d/bad" ) & done   # the receiver program over rtl_tcp, about 40 s
for k in 0 1 2; do ( "$d/a" $k > "$d/p$k" 2>&1 || : > "$d/bad" ) & done
for k in 0 1 2 3 4 5 6 7 8 9 10 11 100 101 102; do ( "$d/t" 36 $k > "$d/o$k" 2>&1 || : > "$d/bad" ) & done; wait
for k in 0 1 2 3 4 5 6 7 8 9 10 11 100 101 102; do cat "$d/o$k"; done
cat "$d"/p? "$d"/q*
if [ -e "$d/bad" ]; then echo "FAILED"; exit 1; fi; echo "ALL PASS"

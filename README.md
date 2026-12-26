# mib2-dab

A DAB+ receiver in software for the VW MIB2 High head unit (Harman MHI2), meant for units that were sold **without** a DAB receiver. It sits behind the unit's own DAB pages. The unit is not replaced.

A unit without DAB still has the whole DAB user interface in its firmware (seen in MHI2_ER_VWG13_K4525). What it lacks is the receiver. This project supplies one: a program that runs on the unit, takes the raw radio signal from a cheap USB radio stick (RTL2832U), finds the stations, decodes one and plays it.

## State: December 2026

| | |
|---|---|
| Finds ensembles and stations, decodes DAB+ to sound | works, **with our own test signal only** |
| Unit's own DAB pages: station list, arrows, change of ensemble, sound | works on the [emulated unit](https://github.com/devkapa/mhi2-emulator) |
| A real broadcast | not tried yet |
| In a car | **not tried yet.** Nothing here installs anything |
| USB driver for the stick on the unit (QNX) | written; passes with a **pretend stick** on a Mac and on the emulated unit, and connects to the unit's real USB server. Not tried with a real stick yet |
| The service that connects the pages in the car (`car/`) | written; on an emulated unit **without** a DAB receiver and with DAB off in its coding: station list, arrows, change of ensemble, silence during a call, FM and back all work. Without a stick the page shows "no reception". Not in a car yet |
| Processor time on the real unit | not known; estimated from counted instructions only |
| Radio text, pictures, letters beyond ASCII, classic DAB (MP2) | not yet |

## Parts

- `src/dab.c`: 2.048 MS/s I/Q to lock, frequency and clock tracking, station information, one DAB+ station with equal protection up to 192 kbit/s, error correction.
- `src/dabaudio.c`: its AAC frames to 16-bit stereo, with [FAAD2](https://github.com/knik0/faad2).
- `src/dabd.c`: the receiver program. Takes the signal from the stick (`-s usb`) or an `rtl_tcp` server (`-s address:port`), scans Band III, plays through the unit's `libnvaudio.so`. It takes one-line orders on 127.0.0.1:5393; they are listed at the top of the file.
- `src/stick.c`, `src/usb/`: the stick, with [librtlsdr](https://github.com/steve-m/librtlsdr) on a small libusb layer of our own over QNX's `libusbdi`. The unit's own libusb only looks at the inner USB host; the outside port is `/dev/io-usb/otg`. `-b 1` switches on the supply for an active aerial (off by default).
- `src/dabbench.c`: decodes a recording and prints stations and processor time.
- `car/`: `DabRadio.java`, the unit's `DSIDABTuner` service on top of `dabd`, and its test. Java 1.3 class files, built against the class library of your own unit. The hook that makes the HMI read its DAB coding as "Band III" (call `DabRadio.coded(id)` first in the coding reader's `getValue`) changes one of the maker's classes and is therefore described, not included. Off unless a file `wcarhmi.dab` exists; the coding stored in the unit is never written.
- `test/`: a test transmitter (`dabair`, two ensembles with three stations each, served like `rtl_tcp`; nothing is radiated), a pretend stick (`fakeusb.c`: takes the chip registers at their word and stops on a wrong call) and the tests.

## Try it on a Mac

    sh test.sh        # everything, about a minute; needs clang and Python 3
    sh build.sh       # the programs for the unit in bin/; needs clang and arm-none-eabi-ld, no QNX SDK and no firmware

Give `dabd` an output file to hear it without a unit: `dabd -s 127.0.0.1:1234 -w sound.raw -o "play 201072 1201"` writes 16-bit stereo. `test.sh` shows how the Mac version is built.

## Test results

- Radio part: exact down to 6 dB signal-to-noise, breaks up at 5 dB (synthetic signal).
- Station change 0.4 to 1.0 s, then about 0.3 s until the first sound.
- In about 200 station changes and starts, two were odd (a short loss of sound, one late start). Both happened while the computer was busy compiling; the cause is not proven.

## Licence

GPL version 2, see `LICENSE`. `third_party/faad2-2.11.4` is FAAD2 (GPL version 2 or later). `third_party/librtlsdr-2.0.3` is librtlsdr (GPL version 2 or later). Code from FAAD2 is copyright (c) Nero AG, www.nero.com. The rest was written from the standards ETSI EN 300 401 and TS 102 563; its tables were compared with those of welle.io, dablin and ODR-DabMod.

HE-AAC may be covered by patents where you live. Nothing of Volkswagen's or Harman's is included. Not connected with either.

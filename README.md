# SoundModem Port

A cross-platform (Linux / Windows) sound-card packet modem that combines
**UZ7HO SoundModem 1.14** and **UZ7HO High-Speed SoundModem 0.27** in one
program. Each channel (A/B, and C/D) can run any mode from either original,
e.g. A = AFSK 1200 and B = G3RUH 9600 at the same time. It keeps the AGW
(default 8000) and KISS (default 8100) host interfaces.

Based on [QtSoundModem](https://github.com/g8bpq/QtSoundModem) by G8BPQ.
See `NOTICE` for credits. GPL-3.0-or-later.

## Modes

| Origin | Modes | Status |
|---|---|---|
| SoundModem 1.14 | AFSK 300/600/1200/2400, BPSK 300–2400, BPSK FEC 4x100, QPSK 2400/3600/4800, QPSK V26A/V26B, 8PSK V27 (+ FX.25, IL2P) | available |
| HS SoundModem | FSK G3RUH 2400/4800/9600/19200 | available, interoperates with the original both ways |
| HS SoundModem | Manchester 1200/2400/3600/4800/7200, HAPN 4800 | available, interoperates with the original both ways |
| HS SoundModem | AAUSAT-4 2400/9600, GOMX-1 2400/4800, GOMX-3 4800/9600/19200 | receive-only (as in the original); decoded frames go to KISS clients as data frames and to the monitor |
| HS SoundModem | BeeSat 4800 (Mobitex-NX), LilacSat-2 4800 | listed, not yet implemented (greyed out) |

Line coding of the HS modes was confirmed by recording the original
program's transmissions (black-box, no decompiling):

* G3RUH: AX.25 HDLC → NRZI → G3RUH scrambler (x^17+x^12+1).
* Manchester: AX.25 HDLC → NRZI → Manchester (2 chips/bit, unscrambled);
  the rate in the name is the data bit rate.
* HAPN 4800: AX.25 HDLC → NRZI, sent as a pulse at each level change.

Those recordings are in `tests/vectors/` and are decoded on every CI run.

Satellite framings (checked against the original's KISS output for public
recordings and for synthetic frames at every rate):

* AAUSAT-4: 48-bit sync, FSM byte, CCSDS r=1/2 K=7 convolutional code,
  CCSDS randomizer, RS(255,223) shortened to (124,92) or (63,31).
* GOMX-1: U482C framing (sync `C3AA6655`, Golay(24,12) header, randomizer,
  RS) sent as AF-GMSK on an audio subcarrier.
* GOMX-3: AX100 framing (G3RUH-scrambled, sync `930B51DE`, length byte, RS).
* As the original does, GOMX frames are output with the 4-byte CSP header
  byte-reversed.

The GOMX-3 recording in `tests/vectors/sat/` holds 11 frames; the original
decodes all 11, this port 10 (the last one is weak).

When any channel uses a high-speed mode the sound card runs at 48 kHz and
the standard modems are resampled to 12 kHz with proper anti-alias filtering.

## Building

Requires CMake ≥ 3.16, Qt **5.15** (Widgets, Network, SerialPort, Multimedia)
and FFTW3 (single precision). Qt 6 is not supported: the audio code uses Qt 5
audio APIs.

Linux (Debian/Ubuntu):

```sh
sudo apt install cmake ninja-build qtbase5-dev libqt5serialport5-dev \
  qtmultimedia5-dev libfftw3-dev libasound2-dev libpulse-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build        # FEC, resampler, mode table, loopback, interop + satellite vectors
```

Windows: see `.github/workflows/build.yml` (MSVC + Qt 5.15.2 + vcpkg `fftw3`).

## Running

```sh
./build/soundmodem            # GUI
./build/soundmodem nogui      # headless (AGW/KISS server only)
```

Settings are stored in `QtSoundModem.ini` in the working directory.

Fixes over upstream QtSoundModem that matter for the high-speed modes:
48 kHz is now selected in headless mode too, the PulseAudio and OSS
backends open the device at the selected rate (they were fixed at 12 kHz),
12→48 kHz TX upsampling no longer drops samples, and G3RUH TX timing is
set per channel (including C/D).

## CI

GitHub Actions builds a Linux AppImage + tarball and a Windows zip on every
push; pushing a `v*` tag publishes them as a GitHub release.

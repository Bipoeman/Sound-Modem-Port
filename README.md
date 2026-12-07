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
| HS SoundModem | GMSK satellite modes (AAUSAT-4, GOMX-1/3, BeeSat-2/4, LilacSat-2) | listed, not yet implemented (greyed out); receive-only in the original |

Line coding of the HS modes was confirmed by recording the original
program's transmissions (black-box, no decompiling):

* G3RUH: AX.25 HDLC → NRZI → G3RUH scrambler (x^17+x^12+1).
* Manchester: AX.25 HDLC → NRZI → Manchester (2 chips/bit, unscrambled);
  the rate in the name is the data bit rate.
* HAPN 4800: AX.25 HDLC → NRZI, sent as a pulse at each level change.

Those recordings are in `tests/vectors/` and are decoded on every CI run.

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
ctest --test-dir build        # FEC, resampler, mode table, modem loopback, interop vectors
```

Windows: see `.github/workflows/build.yml` (MSVC + Qt 5.15.2 + vcpkg `fftw3`).

## Running

```sh
./build/soundmodem            # GUI
./build/soundmodem nogui      # headless (AGW/KISS server only)
```

Settings are stored in `QtSoundModem.ini` in the working directory.

## CI

GitHub Actions builds a Linux AppImage + tarball and a Windows zip on every
push; pushing a `v*` tag publishes them as a GitHub release.

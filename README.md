# SoundModem Port

A cross-platform (Linux / Windows / macOS) sound-card packet modem that combines
**UZ7HO SoundModem 1.14** and **UZ7HO High-Speed SoundModem 0.27** in one
program. Each channel (A/B, and C/D) can run any mode from either original,
e.g. A = AFSK 1200 and B = G3RUH 9600 at the same time. It keeps the AGW
(default 8000) and KISS (default 8100) host interfaces.

Based on [QtSoundModem](https://github.com/g8bpq/QtSoundModem) by G8BPQ.
See `NOTICE` for credits and contributors. GPL-3.0-or-later.

## Modes

| Origin | Modes | Status |
|---|---|---|
| SoundModem 1.14 | AFSK 300/600/1200/2400, BPSK 300–2400, BPSK FEC 4x100, QPSK 2400/3600/4800, QPSK V26A/V26B, 8PSK V27 (+ FX.25, IL2P) | available |
| HS SoundModem | FSK G3RUH 2400/4800/9600/19200 | available, interoperates with the original both ways |
| HS SoundModem | Manchester 1200/2400/3600/4800/7200, HAPN 4800 | available, interoperates with the original both ways |
| HS SoundModem | AAUSAT-4 2400/9600, GOMX-1 2400/4800, GOMX-3 4800/9600/19200, LilacSat-2 4800, BeeSat-2/4 4800 (Mobitex-NX) | receive-only (as in the original); decoded frames go to KISS clients as data frames and to the monitor |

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
* LilacSat-2: whole stream CCSDS convolutionally coded; ASM `1ACFFC1D`,
  randomizer, RS(146,114). The data is a KISS byte stream; like the
  original, the packets inside are unescaped and output one by one, also
  when a packet spans two frames.
* BeeSat-2/4 (Mobitex-NX): sync `CCCC0EF0`, (12,8)-coded header, blocks of
  18 bytes with x^9+x^5+1 scrambling, 12x20 interleaving, (12,8) code and
  CRC. Output matches the original: an 8-byte prefix, then the TUBiX20
  master frame; frames with a bad block are dropped, as the original does.

No public LilacSat-2 or BeeSat-2/4 recordings were found, so those two are
checked with synthetic signals whose decoding by the original is stored
in `tests/vectors/sat/`.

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
ctest --test-dir build        # FEC, resampler, mode table, loopback, interop + satellite vectors, GUI
```

The `gui` test starts the real window offscreen and clicks through every menu
and dialog (sound over UDP on localhost, so no sound card or radio is used).
To watch it run on your desktop: `SMP_GUI_TEST_VISIBLE=1 build/tests/test_gui`.

Windows: see `.github/workflows/build.yml` (MSVC + Qt 5.15.2 + vcpkg `fftw3`).

macOS (Apple Silicon), with [Homebrew](https://brew.sh):

```sh
brew install qt@5 fftw ninja pkg-config
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt@5)"
cmake --build build
ctest --test-dir build
open build/SoundModem.app
```

On macOS the sound card is used through Core Audio (Qt Multimedia) and always
runs at 48 kHz; the 12 kHz modes are resampled. **Settings → Setup Devices**
shows it as "Core Audio" (plus UDP). Settings and logs are kept in
`~/Library/Application Support/SoundModem/` unless `--config FILE` is given.
macOS asks for microphone permission on first start; allow it, or nothing is
received. CM108 USB PTT isn't supported on macOS; use serial RTS/DTR, CAT,
rigctld (HAMLIB) or FLRig. The same backend can be tried on Linux with
`-DSMP_QT_AUDIO=ON`.

The release `.dmg` is not notarised (that needs a paid Apple developer
account). The first time, macOS will refuse to open it: open
**System Settings → Privacy & Security** and click **Open Anyway**, or run
`xattr -dr com.apple.quarantine /Applications/SoundModem.app`.

## Running

```sh
./build/soundmodem                                 # GUI
./build/soundmodem nogui                           # headless (AGW/KISS server only)
./build/soundmodem --config my.ini                 # use a specific settings file
./build/soundmodem --import hs_soundmodem.ini      # import an original UZ7HO ini, then start
```

Settings are stored in `QtSoundModem.ini` in the working directory unless
`--config FILE` is given. Original `soundmodem.ini` (SoundModem 1.14) and
`hs_soundmodem.ini` (HS SoundModem 0.27) files can be imported via `--import`
or **Settings → Import SoundModem Settings...**; HS modem numbers are remapped
automatically, `[Mobitex] Sync` is honoured for BeeSat-2/4, and per-channel
`FullDuplex` (`[AX25_A]`..`[AX25_D]` or **Settings → Modems**) lets a channel
transmit without waiting for DCD/CSMA and keep receiving during TX.

Fixes over upstream QtSoundModem that matter for the high-speed modes:
48 kHz is now selected in headless mode too, the PulseAudio and OSS
backends open the device at the selected rate (they were fixed at 12 kHz),
12→48 kHz TX upsampling no longer drops samples, G3RUH TX timing is
set per channel (including C/D), PulseAudio waits for the end of a
transmission instead of discarding its last ~70 ms, the high-speed modes
send TX-tail flags (and no stale audio) after the frame, and negative
overshoot in the AFSK/PSK modulators is limited instead of wrapping round.

Mixed modes were checked end to end: two instances over a PipeWire null
sink, A = AFSK 1200 and B = G3RUH 9600, 20 of 20 frames received.

## CI

GitHub Actions builds a Linux AppImage + tarball and a Windows zip on every
push; pushing a `v*` tag publishes them as a GitHub release.

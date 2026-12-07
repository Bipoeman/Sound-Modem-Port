# Satellite test vectors

* `aausat_4.wav`, `gomx_1.wav`, `gomx_3.wav`: recordings from
  <https://github.com/daniestevez/satellite-recordings> by Daniel Estévez
  (The Unlicense), 48 kHz mono FM-discriminator audio.
* `*.uz7ho_output.hex`: the frames UZ7HO High-Speed SoundModem 0.27 sent to
  its KISS port (one payload per line) when each recording was played into
  it in the matching mode (AAUSAT4 2400, GOMX1 4800, GOMX3 19200).

The port's decoder must reproduce those payloads byte for byte. For
`gomx_3.wav` the original decodes 11 frames and the port 10: the last frame
in the recording has bit errors our receiver does not correct.

* `lilacsat2_synth.wav`, `beesat_synth.wav`: synthetic signals made with
  `tests/tools/satencode` (`lilacsat2 4800`, `mobitex 4800 3`). No public
  recordings of these satellites were found, so these test the framing
  only. Their `.uz7ho_output.hex` files are what the original output when
  the signals were played into it (LilacSat2 4800 and BeeSat 4800 modes).

# How AUTO CHOP learned to listen
`src/sample/listen.cpp` runs a very small network (108,300 whole numbers, `src/sample/listen_weights.h`) that says how loud the drums, the bass, the
voice and everything else are, every third of a second. `pick_pads()` in `src/sample/analysis.cpp` picks the pads from that.

It was trained on a PC on 154 commercial recordings (soul, funk, jazz, disco, electronic, reggae, African and Latin music), taken apart into drums, bass,
voice and the rest by [Demucs](https://github.com/adefossez/demucs) (`htdemucs`). Neither the recordings nor Demucs are part of Crate Digger or this
repository; the network holds no audio.

- `split.py` takes the records in `audio/` apart into `stems/`; those named `t-...` are for training, the rest only for the test.
- `train.py <name> 20,32,48,72 12000` trains (about 5 minutes on a graphics card) and writes `net-<name>.pt`.
- `export_weights.py net-<name>.pt src/sample/listen_weights.h tests/listen_expected.h` puts it in the plugin and its test.
- `truth.py` says what each kind of pad has to be; `score.py <dump>` judges the plugin's own pads (`dump.cpp`, built with `analysis.cpp` and
  `listen.cpp`) against the separated parts.

Result on 21 records it was not trained on (2026-12-27), judged against Demucs, not by ear. Right / records that have one, and labels given where the
record has none:

| Pad | 3.0 | Now |
|---|---|---|
| BREAK | 3 of 8, 13 false | 7 of 8, 3 false |
| MELODIC | 10 of 14, 7 false | 11 of 14, 1 false |
| FULL MIX | 12 of 17, 4 false | 13 of 17, 0 false |
| VOCAL | none | 14 of 14, 2 false |
| BASSLINE | none | 7 of 11, 2 false |
| BREAKDOWN | none | 11 of 13, 0 false |

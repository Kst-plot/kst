# Session fixtures

Session files for `tests/integration/testsessionroundtrip`. Each is loaded, saved, reloaded and
saved again; the test also checks each file's contents. The data files sit next to the sessions,
and each session refers to them through its `fileRelative` attributes. Its absolute `file` paths
point to the machine it was saved on, so loading falls back to the relative paths, as it does for a
session copied from another computer.

| Session | Version | Origin | Data |
|---|---|---|---|
| `example-2.0.kst` | 2.0 | Saved by Kst 2.0: the Debian package example (Mark Hymers, public domain), restored from git history (c616540e). Only `fileRelative` was changed. | `y.dat` (4 Hz sine and cosine at 200 Hz), `yn.dat` (with noise) |
| `matlab-2.0.kst` | 2.0 | Saved by Kst 2.0 (2012, formerly `tests/matlab.kst`). Only `fileRelative` was changed. Skipped if the Matlab plugin is not built. | `matlab_basic_types.mat` (copy of `sample_data/`) |
| `v2.0.9.kst` | 2.0.9 | Saved by Kst 3.2.0 (Dec 2026, before the 2.1.0 format) for this test: line widths of every kind to migrate (curves 0-5, pens, grid, markers), an equation and a label referring to scalars by short name, a filter plugin, a generated vector, a spectrogram, two images, a box, an arrow, a shared axis box, a log axis, two tabs. Its plot markers carry the garbage curve modes that version saved. Absolute paths replaced with `/elsewhere/sessions`. | `y.dat`, `yn.dat`, `testimage.png` |
| `current-2.1.0.kst` | 2.1.0 | Written by current Kst with `writesession` (below). | `y.dat`, `yn.dat`, `testimage.png` (see `tests/common/testimage.h`) |
| `lorentzian-amplitide.kst` | 2.1.0 | Saved by Kst 3.2.90 through pykst: an unweighted Lorentzian fit of two editable vectors, whose amplitude that version called "Amplitide", and an equation that uses it. Checks the rename to "Amplitude" on load. | none (the vectors are in the file) |

Sessions older than 2.0.9 change once on their first save: their vectors gain the iMin/iMax
scalars, which renumbers the scalars' short names. The test allows exactly that.

## Adding a session

1. Put the `.kst` file and its (small) data files here. Make every `fileRelative` attribute the
   bare file name, and check the file holds nothing private: paths, names, server names.
2. Add a row to `roundTrip_data()` in `tests/integration/testsessionroundtrip.cpp`, and a test of
   what the session contains (counts, a few values), like `example20()`.
3. Add it to the table above.

## Regenerating the current-format session

When the session format version changes, keep the old `current-*.kst` (it becomes a fixture of an
older version) and write a new one. From this directory, after building with `-DKST_BUILD_TESTS=ON`:

```
QT_QPA_PLATFORM=offscreen <build>/bin/writesession current-<version>.kst \
  -T Curves -P xy y.dat -x 1 -y 2 -d -y 2 yn.dat -e 2 -y 2 \
  -T Analysis -A --xlabel Frequency -r 200 -p 2 yn.dat -h 2 \
  -T Image testimage.png -z GRAY
```

`writesession` runs Kst's command-line parser with no user settings, saves the session, and
replaces this directory's absolute path with `/elsewhere/sessions`.

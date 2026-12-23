# Data generators for manual testing

Programs that write test data, mostly live (growing) files to watch Kst update. They are not
built by CMake and not run by ctest; the automated tests are in `tests/`.

| Tool | Writes | Build and run |
|---|---|---|
| `dirfile_maker/dirfile_maker.c` | a growing dirfile `<time>.dm` in the current directory, with many field types, until stopped | `cc -o dirfile_maker dirfile_maker.c -lm` |
| `dirfile_maker/dirfile_maker_new.c` | the same, with options | `cc -o dirfile_maker_new dirfile_maker_new.c -lm`; `./dirfile_maker_new [frame types] [max frames] [delay ms]` |
| `dirfile_replay/replay.c` | copies an existing dirfile frame by frame, at a given rate, to simulate live data | `make` (needs libgetdata); `./replay [-r framerate] [-p preplay] <source> <dest>` |
| `sine_writer.py` | a growing ASCII file: time, sine; frequency, rate, amplitude and duration are options | `python3 sine_writer.py [-f Hz] [-r rate] [-s seconds] [--header] [file]` |
| `datagenerator.pl` | a growing ASCII file: index, noisy sine, noisy cosine | `perl datagenerator.pl <file>` |
| `asciifilegenerator.cpp` | a large ASCII file, for parser speed | Qt Core: `c++ -fPIC asciifilegenerator.cpp $(pkg-config --cflags --libs Qt6Core)`; `./a.out <file> <columns> <size in MB>` |

# Packaging checks

| Tool | Does | Run |
|---|---|---|
| `check-debs-in-podman.sh` | builds the debs (`kst`, `kst-doc`, `python3-pykst`) from a checkout of `UBUNTU-NOBLE` in a podman container of an Ubuntu series, runs lintian, installs them in a fresh container and tests pykst and the PyPI / crates.io packages | `tools/check-debs-in-podman.sh noble ../kst-noble` (`devel-docs/releasing_clients.md`) |
| `check-datasource-abi.py` | compares the libkst classes that datasource plugins use with the last release's, and says whether `KST_DATASOURCE_IID` must be bumped | `tools/check-datasource-abi.py [old release tag]` (`devel-docs/launchpad.md`, step 2) |

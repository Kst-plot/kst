Kst - Visualize your data
=========================

Kst is a fast real-time plotting and data analysis tool for large data sets.
It reads ASCII, dirfile, netCDF, FITS, HDF5, MATLAB and image files, keeps
plots up to date as files grow, and has spectra, fits, filters, equations,
histograms and images built in. It can be scripted from Python and Rust.

* Web site: <https://kst-plot.kde.org/>
* Handbook: <https://kst-plot.kde.org/docbook/html/>
* Bugs: <https://bugs.kde.org/enter_bug.cgi?product=kst> (or Help > Bug Report Wizard)
* Source: <https://invent.kde.org/graphics/kst-plot>
* Questions: kst@kde.org

Building
--------

Kst builds on Linux with CMake 3.22 or later and Qt 6.4 or later
(Core, Concurrent, Widgets, Network, Xml, PrintSupport, Svg, LinguistTools
and Designer).

These libraries are optional; each one adds support for something, and CMake
lists what it found when it runs:

| Library  | Adds                                                     |
|----------|----------------------------------------------------------|
| getdata  | dirfiles                                                 |
| GSL      | fits, filters (Butterworth), interpolation, correlation  |
| netCDF   | netCDF files (the C++4 library)                          |
| CFITSIO  | FITS images                                              |
| HDF5     | HDF5 files                                               |
| matio    | MATLAB .mat files                                        |
| libtiff  | 16-bit TIFF images                                       |

Two tools are optional too. kdoctools' `meinproc6` (or `meinproc5`) builds the
handbook, which is installed in `share/doc/kst/handbook` (packagers can change that
with `-DKST_HANDBOOK_DIR=...`) and opened by Help; without it, Help opens the web
copy. Qt's `lrelease` (`qt6-l10n-tools` on Ubuntu)
compiles the translations in `po/`, which `./get-translations` fetches from KDE.

On Ubuntu or Debian:

```bash
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-svg-dev qt6-tools-dev \
    libgetdata-dev libgsl-dev libnetcdf-c++4-dev libcfitsio-dev libhdf5-dev \
    libmatio-dev libtiff-dev kdoctools6 qt6-l10n-tools
```

(`kdoctools6` is `kdoctools5` on Ubuntu 24.04.)

Then, from the source directory:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build/bin/kst
```

`sudo cmake --install build` installs it (under `/usr/local` unless
`-DCMAKE_INSTALL_PREFIX=...` was given).

The SSDB data source (live telemetry from StarSpec's database) also needs
Rust's `cargo` and the `cmd-tlm` workspace, expected at `../ss/cmd-tlm`; set
`-DSSDB_WORKSPACE_ROOT=...` for another location, or to an empty value to leave
it out. Without the workspace it is skipped.

Tests
-----

Configure with `-DKST_BUILD_TESTS=ON`, build, and run `ctest` in the build
directory. `tests/prepush.sh` builds and runs the tests in a normal and an
AddressSanitizer build before a push. See `devel-docs/testing.md`.

Scripting
---------

A running Kst can be scripted over a local socket:

* Python: `clients/python` (pykst), see its `README.md`.
* Rust: `clients/rust` (kstrs), see its `README.md`.

The protocol is described in `devel-docs/ipc_protocol.md`.

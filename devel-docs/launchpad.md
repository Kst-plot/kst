# Releasing kst and updating the Launchpad PPA

Remotes: `origin` is invent.kde.org (the main repo), `github` is the GitHub mirror that
Launchpad imports. Only make a release if something has changed. Every release needs a new
version number.

This file is the release procedure to follow. The scripting clients, pykst (PyPI, and the
`python3-pykst` deb built here) and kstrs (crates.io), have versions of their own; when a
client is released with kst, the lines marked **Clients:** below and step 5b add what it
needs. The one-time setup for PyPI, crates.io, GitHub and Read the Docs, and the details, are
in `releasing_clients.md`.

## 1. Merge the feature branch and bump the version (master)

    git switch master
    git merge feature-branch

Then edit `./CMakeLists.txt` and bump at least one of these numbers:

    set(kst_version_major 3)
    set(kst_version_minor 2)
    set(kst_version_patch 0)

Then run the tests that KDE GitLab can't (see "Tests before a release" below) before you commit.

**Clients:** in the same commit, set the version of each client released with kst:
`__version__` in `clients/python/src/pykst/__init__.py` (e.g. `"3.0.0"`) and `version` in
`clients/rust/Cargo.toml` (e.g. `"0.1.0"`). Then check what will be uploaded, against the kst
just built (it builds, checks and tests the packages, uploads nothing):

    clients/check_packages.sh /tmp/kst-packages build/bin/kst

### Tests before a release

The unit and integration tests run on invent.kde.org for every push and merge request
(`.kde-ci.yml`). Check that the latest pipeline on master passed. Launchpad runs no tests: the PPA
build leaves `KST_BUILD_TESTS` off.

Two kinds of test only run locally, in a sanitizer build (AddressSanitizer for memory errors and
leaks, UBSan for undefined behaviour) that includes the SSDB plugin:

- the whole suite under the sanitizers;
- the SSDB tests (label `ssdb`), which need the Rust workspace next to kst (`../ss/cmd-tlm`).

`tests/prepush.sh` runs both, and the normal suite as CI does (`testing.md`):

    tests/prepush.sh --latest-sphinx

It builds `build/` and `build-asan/` (creating them if missing), and with the workspace found
the build also makes the SSDB programs the tests run (`database`, `ssdb-synth`, with cargo).
`--latest-sphinx` also builds pykst's manual with the newest Sphinx, as Read the Docs does.

All tests must pass. Its summary fails the run on UBSan `runtime error` lines and lists skipped
tests. A test skips when what it needs is missing, such as the SSDB workspace or an optional
datasource plugin: before a release, nothing should be listed. Known leaks in Qt and in the
equation parser are suppressed in `tests/lsan.supp`.

## 2. Check the datasource plugin IID

`src/libkst/dataplugin.h` defines

    #define KST_DATASOURCE_IID "com.kst.DataSourcePluginInterface/5"

The number must go up when a change breaks compiled datasource plugins. Qt then refuses old
plugins instead of loading them and crashing. Changes far from the plugin interface can do that,
such as a new member in `Object`, which `DataSource` inherits, so let the script decide:

    tools/check-datasource-abi.py

It compares the libkst headers that the datasource plugins use with the last release, as the
compilers see them (class layouts, virtual functions, function parameters, enum values), and
ends with "OK" or "BUMP IT". It takes about 10 seconds, and needs clang++ and a configured
`build/`, which `tests/prepush.sh` made in step 1. Run it before step 3: once the new release is
tagged, name the release to compare with (`tools/check-datasource-abi.py 3.2.1`).

It can't see a function that keeps its form but behaves differently, or changed inline code and
macros. It lists the changed headers when it finds nothing else, so you can look.

When you bump the IID, commit it with step 3, and change `Provides: kst-datasource-abi-N` in
`debian/control` on UBUNTU-NOBLE to match (step 4). Separately built plugin packages, such as
kst-datasource-ssdb, depend on that name.

## 3. Commit, tag and push master to both remotes

    git commit -am "Bump version to 3.2.0"
    git tag -a 3.2.0 -m "Kst 3.2.0"
    git push origin master 3.2.0
    git push github master 3.2.0

The tag must be annotated (`-a`): invent.kde.org rejects a push that contains a lightweight tag,
and the commits in that push are rejected with it. Tag the version-bump commit locally. A tag created only on the invent web page doesn't exist in
your checkout until you fetch it, and the kst-datasource-ssdb packaging reads the version from it.

## 4. Update the UBUNTU-NOBLE branch

Launchpad builds a GitHub branch that contains a `./debian` directory for the target series.
UBUNTU-NOBLE covers 24.04 and later. UBUNTU-JAMMY (22.04) no longer builds since the move to Qt 6.

    git switch UBUNTU-NOBLE
    git merge master

Fetch the current translations from KDE and commit them. `po/` is git-ignored, and Launchpad
builds without network access, so the release's translations must be in the branch. The
script replaces the old files, so `-A` also removes languages that fell below the cutoff:

    ./get-translations
    git add -A -f po

It ships each language that is at least 90% translated (`--min` changes that); untranslated
strings show in English. The build compiles `po/` into kst, which needs lrelease: keep
`qt6-l10n-tools` in `debian/control`'s Build-Depends. CMake prints "Translations: ar;ca;..."
when it finds them, and warns if lrelease is missing.

The build also makes the handbook (docbook/CMakeLists.txt) with meinproc from `kdoctools5`,
also in Build-Depends, and installs it in `usr/share/doc/kst/handbook` (CMake's default
`KST_HANDBOOK_DIR`), where Help looks for it and where the snap Firefox (Ubuntu's default browser)
can read it: snaps see the system's `/usr/share/doc` but not the rest of `/usr/share`.
`kst-doc.install` ships that directory; Debian lets a -doc package use its main package's doc
directory, as debhelper does for the examples. CMake prints "Handbook: built with meinproc5,
installed in share/doc/kst/handbook".

Add a new entry at the top of `debian/changelog`. The format must be exact: two spaces before
`*`, one space before `--`, two spaces between the email and the date (`date -R` gives it):

    kst (3.2.0+ppa1) noble; urgency=medium

      * New release: ...

     -- Barth Netterfield <netterfield@astro.utoronto.ca>  Wed, 02 Dec 2026 10:00:00 -0500

The version must be higher than the last entry's. If only the packaging changes, bump the
suffix (`3.2.0+ppa2`) instead of the kst version. If the IID changed, update the `Provides:`
line in `debian/control` too. Build problems usually mean editing `debian/control` (for example,
its Build-Depends).  Get the date with `date -R`.

**Clients:** the branch also builds `python3-pykst` (from `clients/python`), so the local test
is best done with `tools/check-debs-in-podman.sh noble .` and then `resolute .` (from this
checkout, one after the other): it builds the three debs, runs lintian, installs them in a
fresh container and runs pykst's tests. Each takes about 15 minutes.
It passed only if the last line says "tests passed".

Optionally, test the package locally (`dpkg-buildpackage -b -us -uc` in a noble container), then:

    git commit -am "debian: 3.2.0+ppa1"   # includes the staged po/ files
    git push github UBUNTU-NOBLE
    git switch master

## 5. Build on Launchpad

1. Go to https://code.launchpad.net/~kst-plot/kst/+git/kstgithub and check that the last
   import includes your push. If it doesn't, request an import and wait for it to finish.
   "Import finished" doesn't say which commits it got. To be sure, check that these two print
   the same commit:

       git rev-parse UBUNTU-NOBLE
       git ls-remote https://git.launchpad.net/~kst-plot/kst/+git/kstgithub refs/heads/UBUNTU-NOBLE

   The "Branches" list on the page shows the same thing, but can lag behind while the page says
   "Updating repository...".
2. Go to https://code.launchpad.net/~kst-plot/+recipes and log in. Choose the recipe (e.g.
   kst-noble2) and click "Request build(s)", the green link near the bottom left. Pick the series.
3. Wait until the packages are *published* in the PPA, not just built. Check with
   `apt-cache policy kst` after `add-apt-repository ppa:kst-plot/ppa`. There are three:
   `kst`, `kst-doc` and `python3-pykst` (`apt-cache policy python3-pykst`).

## 5b. Release the clients (when pykst or kstrs is released)

Once the PPA has the new kst, so that `pip install pykst` finds a kst it can talk to: follow
`releasing_clients.md`, "Release checklist", steps 5 to 7. In short: upload a kstrs version
by hand if it is kstrs's first (`cargo publish`); push the tags `pykst-v<version>` and
`kstrs-v<version>` (annotated, on the version-bump commit tagged in step 3) to both
remotes, and the GitHub workflow publishes them; check PyPI, crates.io, docs.rs and Read
the Docs; smoke-test as a user. For a kst release without a client release, skip this step.

## 6. Announce the release on invent.kde.org

Go to https://invent.kde.org/graphics/kst-plot, then Releases, then New release. Choose the
existing tag `3.2.0` (pushed in step 3) and write the release notes.

**Clients:** mention what was released with it: `pip install pykst` and the `python3-pykst`
package, kstrs on crates.io, and the manual at https://pykst.readthedocs.io/.

## 7. Separately built datasource packages

Plugin packages built outside Launchpad, such as kst-datasource-ssdb (in the private cmd-tlm
repo, `packaging/kst-ssdb`), must be rebuilt for each new minor release and for each IID change.
Do this once the PPA kst is published: `./build.sh noble 3.2.0`, then `./test.sh noble`.

To save time, build and test them while Launchpad is still building, against the kst debs that
step 4's `tools/check-debs-in-podman.sh` left in `/tmp/kst-debs-<series>`:

    KST_DEBS=/tmp/kst-debs-noble ./build.sh noble 3.2.0
    KST_DEBS=/tmp/kst-debs-noble ./test.sh noble

Then run `./test.sh noble` once more, without `KST_DEBS`, when the PPA kst is published, before
giving the deb to anyone.

## Launchpad navigation

From https://launchpad.net/~kst-plot, click "View Git repositories" (top right), then the lp:kst
repo, then "N recipes using this repository". From there you can edit recipes or request builds.
The old bzr repos are dead.

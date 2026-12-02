# Releasing kst and updating the Launchpad PPA

Remotes: `origin` is invent.kde.org (the main repo), `github` is the GitHub mirror that
Launchpad imports. Only make a release if something has changed. Every release needs a new
version number.

## 1. Merge the feature branch and bump the version (master)

    git switch master
    git merge feature-branch

Then edit `./CMakeLists.txt` and bump at least one of these numbers:

    set(kst_version_major 3)
    set(kst_version_minor 2)
    set(kst_version_patch 0)

Build and run the tests before you commit.

## 2. Check the datasource plugin IID (only if datasource ABI changed)

`src/libkst/dataplugin.h` defines

    #define KST_DATASOURCE_IID "com.kst.DataSourcePluginInterface/4"

Bump the number when a change breaks compiled datasource plugins: that is, when it changes
`DataSource`, `DataSourcePluginInterface` or the classes they use (class layout, virtual
functions, signatures that plugins call or override). Qt then refuses old plugins instead of
loading them and crashing. When you bump it, also change `Provides: kst-datasource-abi-N` in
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

Add a new entry at the top of `debian/changelog`. The format must be exact: two spaces before
`*`, one space before `--`, two spaces between the email and the date (`date -R` gives it):

    kst (3.2.0+ppa1) noble; urgency=medium

      * New release: ...

     -- Barth Netterfield <netterfield@astro.utoronto.ca>  Wed, 02 Dec 2026 10:00:00 -0500

The version must be higher than the last entry's. If only the packaging changes, bump the
suffix (`3.2.0+ppa2`) instead of the kst version. If the IID changed, update the `Provides:`
line in `debian/control` too. Build problems usually mean editing `debian/control` (for example,
its Build-Depends).  Get the date with `date -R`.

Optionally, test the package locally (`dpkg-buildpackage -b -us -uc` in a noble container), then:

    git commit -am "debian: 3.2.0+ppa1"
    git push github UBUNTU-NOBLE
    git switch master

## 5. Build on Launchpad

1. Go to https://code.launchpad.net/~kst-plot/kst/+git/kstgithub and check that the last
   import includes your push. If it doesn't, request an import and wait for it to finish.
2. Go to https://code.launchpad.net/~kst-plot/+recipes and log in. Choose the recipe (e.g.
   kst-noble2) and click "Request build(s)", the green link near the bottom left. Pick the series.
3. Wait until the packages are *published* in the PPA, not just built. Check with
   `apt-cache policy kst` after `add-apt-repository ppa:kst-plot/ppa`.

## 6. Announce the release on invent.kde.org

Go to https://invent.kde.org/graphics/kst-plot, then Releases, then New release. Choose the
existing tag `3.2.0` (pushed in step 3) and write the release notes.

## 7. Separately built datasource packages

Plugin packages built outside Launchpad, such as kst-datasource-ssdb (in the private cmd-tlm
repo, `packaging/kst-ssdb`), must be rebuilt for each new minor release and for each IID change.
Do this once the PPA kst is published: `./build.sh noble 3.2.0`, then `./test.sh noble`.

## Launchpad navigation

From https://launchpad.net/~kst-plot, click "View Git repositories" (top right), then the lp:kst
repo, then "N recipes using this repository". From there you can edit recipes or request builds.
The old bzr repos are dead.

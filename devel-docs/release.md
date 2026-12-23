# Releasing kst, pykst and kstrs

The steps for every release, in order. The examples release kst 3.4.0 with pykst 3.1.0 and
kstrs 0.2.0. How the accounts and services used here are set up is in `accounts_and_repos.md`.

| What | Where it goes | How |
|---|---|---|
| kst | git tag on invent and GitHub; Ubuntu PPA | steps 1 to 6 |
| `kst-doc`, `python3-pykst` | the same PPA, built with kst | steps 5 and 6 |
| pykst | PyPI; manual on Read the Docs | step 8, a tag |
| kstrs | crates.io; manual on docs.rs | step 8, a tag |
| kst-datasource-ssdb | built locally, from cmd-tlm | step 7 |

Remotes: `origin` is invent.kde.org, the main repository; `github` is github.com/Kst-plot/kst,
which Launchpad, Read the Docs and the publishing workflow use.

Only release what has changed. pykst and kstrs have their own version numbers: leave out the
**Clients** parts and step 8 when neither is released. Never move or reuse a published tag or
version: fix the problem and release the next number.

## 1. Set the versions (master)

Merge what belongs in the release, and KDE's latest translation commits:

    git switch master
    git pull --no-rebase origin master

In `CMakeLists.txt`:

    set(kst_version_major 3)
    set(kst_version_minor 4)
    set(kst_version_patch 0)

**Clients:** for each client being released:

- pykst: `__version__ = "3.1.0"` in `clients/python/src/pykst/__init__.py`. Check
  `clients/python/docs/changes.rst`.
- kstrs: `version = "0.2.0"` in `clients/rust/Cargo.toml`.
- Check both READMEs.
- If kst gained types or properties: regenerate with `clients/python/tools/generate.py --dump
  --kst build/bin/kst`, and raise the protocol's minor version in kst, in `ipc_protocol.md`
  and, if the clients use the new things, in their `PROTOCOL_VERSIONS`. Within protocol 1.x
  only add things, so that older clients keep working.

Don't commit yet.

## 2. Test

    tests/prepush.sh --latest-sphinx

It runs the whole suite in a normal and in a sanitizer build, with the SSDB tests if
`../ss/cmd-tlm` is there, and builds pykst's manual. Everything must pass, and the summary must
list no skipped tests (`testing.md` has the details). The latest pipeline on invent's master
must have passed too: Launchpad runs no tests.

**Clients:** build and test the packages that will be uploaded. This uploads nothing:

    clients/check_packages.sh /tmp/kst-packages build/bin/kst

If it warns about yanked crates, run `cargo update` in `clients/rust` and repeat it.

## 3. Check the datasource plugin interface

    tools/check-datasource-abi.py

It compares what datasource plugins use from libkst with the last release, and ends with "OK"
or "BUMP IT". For a bump, raise the number at the end of `KST_DATASOURCE_IID` in
`src/libkst/dataplugin.h`, and remember `debian/control` in step 5. Kst then refuses old plugins
instead of crashing in them.

Run it before tagging; afterwards, name the release to compare with
(`tools/check-datasource-abi.py 3.3.0`). It can't see code that keeps its form but behaves
differently. When it finds nothing else, it lists the changed headers: look through them.

## 4. Commit, tag and push

    git commit -am "Bump version to 3.4.0; pykst 3.1.0, kstrs 0.2.0"
    git tag -a 3.4.0 -m "Kst 3.4.0"
    git push origin master 3.4.0
    git push github master 3.4.0

The tag must be annotated (`-a`): invent rejects a push with a lightweight tag, commits included.

## 5. Update UBUNTU-NOBLE

This branch is master plus `debian/` and the translations. It covers Ubuntu 24.04 and later.

    git switch UBUNTU-NOBLE
    git merge --no-ff 3.4.0
    ./get-translations
    git add -A -f po

`po/` is git-ignored on master, and Launchpad has no network while building, so the translations
have to be committed here. `-A` also removes languages that fell below the 90% cutoff.

Then edit, in `debian/`:

- `changelog`: a new entry at the top. The spacing is strict: two spaces before `*`, one before
  `--`, two between the email address and the date (from `date -R`):

      kst (3.4.0+ppa1) noble; urgency=medium

        * New release 3.4.0.
        * ...

       -- Name <email>  Wed, 03 Feb 2027 10:00:00 -0500

  For a change in the packaging only, raise the suffix instead: `3.4.0+ppa2`.
- `control`: if step 3 bumped the interface, `Provides: kst-datasource-abi-N`. Also any new
  build dependencies.

Test the packages, one series after the other (about 15 minutes each; two at once can run out of
memory):

    tools/check-debs-in-podman.sh noble .
    tools/check-debs-in-podman.sh resolute .

Each passed only if its last line says `tests passed`. Check that the translations are in:

    grep 'Translations:' /tmp/kst-debs-*/build.log

It must list languages, not `none`. Keep the debs in `/tmp/kst-debs-<series>` for step 7. Then:

    git commit -am "debian: 3.4.0+ppa1"
    git push github UBUNTU-NOBLE
    git switch master

## 6. Build on Launchpad

1. Open https://code.launchpad.net/~kst-plot/kst/+git/kstgithub and request an import if the last
   one was before your push. These two must print the same commit:

       git rev-parse UBUNTU-NOBLE
       git ls-remote https://git.launchpad.net/~kst-plot/kst/+git/kstgithub refs/heads/UBUNTU-NOBLE

2. Open https://code.launchpad.net/~kst-plot/+recipe/kst-noble2, click "Request build(s)", and
   pick the series (noble, resolute, stonking).
3. Wait until `kst`, `kst-doc` and `python3-pykst` are *published*, not just built. This takes
   from about two hours to more than a day, nearly all of it queueing, twice: for the recipe
   and for the package. Requesting the build again only loses your place.

       sudo apt update && apt-cache policy kst kst-doc python3-pykst

4. In the build log of one of the packages (from the PPA's page, "View package details"), check
   that the `-- Translations:` line lists languages.

## 7. Rebuild the ssdb package

kst-datasource-ssdb must be rebuilt for every minor release of kst and every interface bump. Until
it is, apt holds kst back for its users. In `cmd-tlm/packaging/kst-ssdb`, while Launchpad is
building, with the debs from step 5:

    for s in noble resolute; do
        KST_DEBS=/tmp/kst-debs-$s ./build.sh $s 3.4.0 && KST_DEBS=/tmp/kst-debs-$s ./test.sh $s || break
    done

Once the PPA has the new kst, test against that before giving the debs to anyone:

    for s in noble resolute; do ./test.sh $s || break; done

For a series without local debs, wait for the PPA and leave out `KST_DEBS`. Each test must end
with `PASS: ssdb plugin loaded`.

## 8. Release the clients

After the PPA has the new kst, so that users of the new clients can install it. Tag the commit
that kst's tag is on, not the tip of master (the quotes are for zsh):

    git tag -a pykst-v3.1.0 -m "pykst 3.1.0" '3.4.0^{commit}'
    git tag -a kstrs-v0.2.0 -m "kstrs 0.2.0" '3.4.0^{commit}'
    git push github pykst-v3.1.0 kstrs-v0.2.0
    git push origin pykst-v3.1.0 kstrs-v0.2.0

The push to GitHub publishes them; invent keeps the record. The tag must match the version in the
package's files. Then check:

- https://github.com/Kst-plot/kst/actions, "Publish clients": one green run for each tag.
- https://pypi.org/project/pykst/ and https://crates.io/crates/kstrs show the new versions.
- https://docs.rs/kstrs has the new version, a few minutes later.
- https://pykst.readthedocs.io/ opens the new version. If not, set *Settings → Default version*
  to `pykst-v3.1.0` on Read the Docs (not *Default branch*, which stays `master`).

A version can't be replaced on PyPI or crates.io, only yanked. If a run fails before uploading
because of a setting, fix the setting and use *Re-run failed jobs*; don't retag. If the code is
at fault, fix it on master and release the next version.

To try a change to the publishing workflow, tag a pre-release first (`pykst-v3.1.0rc1`, with
`__version__ = "3.1.0rc1"`); pip and cargo don't install those unless asked.

## 9. Try it as a user

In a fresh `ubuntu:noble` container, or on a machine that uses the PPA:

- `add-apt-repository ppa:kst-plot/ppa`, `apt install kst python3-pykst`, then export a plot from a
  short script with the system `python3`.
- The same script in a venv with `pip install pykst`.
- A small program with `cargo add kstrs`.

## 10. Announce

- **invent:** https://invent.kde.org/graphics/kst-plot/-/releases, *New release*, tag `3.4.0`.
  The notes are Markdown. Start with what matters most to users, and list what they must know
  before upgrading: changed results, scripts to rewrite, plugins to rebuild. Mention the clients.
- **Email:** a short summary with a link to the release page, to kst@kde.org and
  kde-announce-apps@kde.org.
- **Web site**, if installation or features changed: edit the pages in the `kst-plot-kde-org`
  repository and push. The site updates by itself.

The source archives on the release page are made from the tag, so they have no translations;
whoever builds from them runs `./get-translations` first.

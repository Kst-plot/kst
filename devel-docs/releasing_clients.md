# Releasing pykst and kstrs

pykst (`clients/python`) goes to PyPI, kstrs (`clients/rust`) to crates.io, and pykst
also into the PPA as the `python3-pykst` deb, built from kst's own source package on
`UBUNTU-NOBLE`. Decisions and reasons: `ipc_plan.md`, "Clients". kst's own release:
`launchpad.md`.

## Versions

- The clients' versions are their own, not kst's: pykst in
  `clients/python/src/pykst/__init__.py` (`__version__`; `pyproject.toml` reads it),
  kstrs in `clients/rust/Cargo.toml`. pykst uses PEP 440 (`3.0.1`, `3.1.0rc1`), kstrs
  semver (`0.1.1`, `0.2.0-rc.1`).
- Compatibility comes from the protocol version (`ipc_protocol.md` section 5.1). kst 3.3.0
  speaks `1.0`; a kst speaking `1.n` also speaks every older `1.m`, so a client that asks
  for `1.0` works with every kst from 3.3.0 on. New things come as additions within 1.x,
  found through `describe`.
- When kst adds types or properties: regenerate (`clients/python/tools/generate.py --dump
  --kst build/bin/kst`), bump the protocol minor version (kst, the spec, and the clients'
  `PROTOCOL_VERSIONS` if they use the new things), and release the clients after that kst.
- The `python3-pykst` deb has kst's version (it is built from kst's sources); its
  Python metadata says pykst's.
- Tags: `pykst-v<version>` and `kstrs-v<version>`, annotated, pushed to **both remotes**:
  github publishes (`.github/workflows/clients.yml`), invent keeps the record of which
  commit each upload came from (there a tag runs only the normal CI pipeline). kst's tags
  (`3.3.0`) do not trigger anything on github.

## Checking the packages

Before any upload, on the commit that will be tagged, with a kst built from it:

    clients/check_packages.sh /tmp/kst-packages build/bin/kst

It builds pykst's sdist and wheel and kstrs's crate into `/tmp/kst-packages/dist`, runs
`twine check --strict` and `cargo package`, then installs the wheel in a fresh venv and runs
the sdist's tests against it, and the packed crate's tests, both with a headless kst. It
needs the network (PyPI, crates.io) and uploads nothing. Also on noble and resolute: see
"Checking in containers" below.

## One-time setup

Done once, by the maintainer, in the web pages of each service. No token is stored in the
repository or in GitHub.

1. **GitHub environments.** github.com/Kst-plot/kst, *Settings → Environments*: create
   `pypi` and `crates-io`. In each, *Deployment branches and tags → Selected branches and
   tags → Add rule*, **Ref type: Tag** (the dialog defaults to *Branch*, and a branch rule
   never matches a tag): `pykst-v*` for `pypi`, `kstrs-v*` for `crates-io`, so nothing else
   can publish through them. With a branch rule, or with *Protected branches only*, the
   publish job fails with "Tag ... is not allowed to deploy to pypi due to environment
   protection rules"; nothing is uploaded. Fix the rule, then *Re-run failed jobs* on that
   run (no new tag needed). Optionally give each a required reviewer
   (yourself), so a pushed tag waits for a click before it uploads.
2. **PyPI.** Log in at pypi.org (with two-factor authentication). *Your account →
   Publishing → Add a new pending publisher*, GitHub: PyPI project name `pykst`, owner
   `Kst-plot`, repository `kst`, workflow `clients.yml`, environment `pypi`. The first
   upload through the workflow creates the project; the pending publisher does not reserve
   the name until then.
3. **crates.io.** It needs the first version uploaded by hand. Log in at crates.io with
   GitHub; *Account Settings → API Tokens → New Token*: name `kstrs first upload`,
   expiry a few days, scopes `publish-new` and `publish-update`, crate pattern `kstrs`.
   Then, in a terminal (cargo asks for the token; it is not typed on the command line):

       cargo login
       cd clients/rust && cargo publish --dry-run && cargo publish
       cargo logout

   and revoke the token on crates.io. Then *kstrs → Settings → Trusted Publishing → Add*,
   GitHub: owner `Kst-plot`, repository `kst`, workflow `clients.yml`, environment
   `crates-io`. Later versions come from the workflow.
4. **Read the Docs.** Log in at readthedocs.org with GitHub, *Add project*, import
   `Kst-plot/kst`, name `pykst` (so the manual is at pykst.readthedocs.io). It reads
   `.readthedocs.yaml`. *Settings → Automation rules → Add rule*: tag, custom match
   `^pykst-v`, action *Activate version*. Set the default version to the newest pykst tag
   at each release (until then, `latest` = master).
5. **docs.rs** needs nothing: it builds each kstrs version uploaded to crates.io.

## A pykst pre-release to test the workflow (pykst 3.0.0rc1)

Done right before the release, the same day. It is the first run of
`.github/workflows/clients.yml` and of PyPI trusted publishing: a mistake found here costs
one more commit before the release commit, while one found on `pykst-v3.0.0` would mean
moving a published tag or skipping to 3.0.1 (PyPI never takes a version twice). `pip
install pykst` skips pre-releases, so the rc reaches only those who ask for it (`pip
install --pre pykst`); it speaks protocol 1.0 and needs a kst built from master.

kstrs has no pre-release (decided 2026-12-22): crates.io takes its first version by hand
anyway, so an rc would not test the workflow, and `cargo package` already builds the packed
crate. kstrs 0.1.0 is uploaded by hand at the release (checklist step 5).

1. master is pushed to both remotes (`.github/workflows/clients.yml` must be on GitHub).
2. Check the packages (above), on master, with pykst's version as it is (`3.0.0rc1`).
3. One-time setup steps 1 and 2 (GitHub environment `pypi`, PyPI pending publisher).
4. Tag and push:

       git tag -a pykst-v3.0.0rc1 -m "pykst 3.0.0rc1"
       git push github pykst-v3.0.0rc1
       git push origin pykst-v3.0.0rc1

   Watch *Actions → Publish clients* on GitHub (approve the `pypi` environment if it has a
   reviewer), then check https://pypi.org/project/pykst/.
5. Try it: in a fresh venv `pip install --pre pykst`, against a kst built from master.
6. One-time setup step 4 (Read the Docs), so the manual is up before the release.

If the workflow fails, fix it in a new commit on master, push, and tag `pykst-v3.0.0rc2`
on that commit (with `__version__ = "3.0.0rc2"`); the rc1 tag stays where it is.

## Release checklist: kst 3.3.0 with pykst 3.0.0 and kstrs 0.1.0

In this order. Steps 1 to 4 and 8 are `launchpad.md`; the client steps go after kst, so
that when pykst 3.0.0 appears there is a kst it can talk to.

1. **master: versions.** `CMakeLists.txt` 3.3.0; `clients/python/src/pykst/__init__.py`
   `__version__ = "3.0.0"`; `clients/rust/Cargo.toml` `version = "0.1.0"`. Check
   `clients/python/docs/changes.rst` and both READMEs.
2. **Tests** (`launchpad.md` step 1: KDE CI pipeline, sanitizer build), and
   `clients/check_packages.sh` with the new versions, on the host and in the noble and
   resolute containers. Commit: "Bump version to 3.3.0; pykst 3.0.0, kstrs 0.1.0".
3. **Tag kst and push** (`launchpad.md` step 3): `git tag -a 3.3.0 -m "Kst 3.3.0"`, push
   master and the tag to origin and github.
4. **UBUNTU-NOBLE** (`launchpad.md` step 4): merge master, translations, changelog entry
   `kst (3.3.0+ppa1)`, build locally, push to github; Launchpad build (step 5) for noble and
   resolute; wait until `kst`, `kst-doc` and `python3-pykst` are *published* in the PPA.
5. **Clients**, both from the release commit (the version bump of step 2, tagged `3.3.0`):
   - **kstrs 0.1.0 by hand**, the first version on crates.io: one-time setup step 3
     (`cargo publish` from `clients/rust` on that commit, then the trusted publisher for
     later versions).
   - **Tags**, pushed to both remotes:

         git tag -a pykst-v3.0.0 -m "pykst 3.0.0"
         git tag -a kstrs-v0.1.0 -m "kstrs 0.1.0"
         git push github pykst-v3.0.0 kstrs-v0.1.0
         git push origin pykst-v3.0.0 kstrs-v0.1.0

     The workflow uploads pykst (approve the `pypi` environment if it has a reviewer) and
     skips kstrs 0.1.0, which is already on crates.io. Check https://pypi.org/project/pykst/,
     https://crates.io/crates/kstrs, docs.rs/kstrs a few minutes later, and on Read the
     Docs that `pykst-v3.0.0` was built; make it the default version.
6. **Smoke test as a user**, in a fresh `ubuntu:noble` container:
   `add-apt-repository ppa:kst-plot/ppa`, `apt install kst python3-pykst`, then a headless
   export with the system `python3`; and in a venv `pip install pykst` (3.0.0, not the rc)
   against the same kst.
7. **The old pyKst web page.** kst-plot.kde.org/pykst/ still describes the Python 2 pykst of
   kst 2.x: replace it with a short page (or a redirect) pointing at
   https://pykst.readthedocs.io/ and `pip install pykst`.
8. **Announce** (`launchpad.md` step 6), mentioning `pip install pykst`, `python3-pykst`,
   kstrs on crates.io and the manual. Then the separately built datasource packages
   (`launchpad.md` step 7).
9. **After the release**, the client versions on master stay as released until the next
   release of that client bumps them.

If a later release's upload fails half way (PyPI has pykst, crates.io not), fix the cause
and re-run the failed job from the Actions page; a version that is already on crates.io is
skipped, and PyPI refuses a file it already has (it never lets a version be replaced:
release a new version, `3.0.1`, instead).

## Checking in containers

The debs and the PyPI / crates.io packages on an Ubuntu series, with its own Python, NumPy
and cargo, from a checkout of `UBUNTU-NOBLE` (master merged in):

    tools/check-debs-in-podman.sh noble    ../kst-noble    # path of that checkout
    tools/check-debs-in-podman.sh resolute ../kst-noble

Each builds `kst`, `kst-doc` and `python3-pykst` with `dpkg-buildpackage` in
`ubuntu:SERIES`, runs `lintian --pedantic -I`, then installs the debs in a fresh container
and runs pykst's tests with the system `python3`, and `clients/check_packages.sh` against
the installed kst. Output (debs, `build.log`, `test.log`) in `/tmp/kst-debs-SERIES`. Run
them one after the other: two LTO builds at once can run out of memory. Each takes about
15 minutes. Before the release's changelog entry exists, the copy is built as
`3.3.0~test1`; the checkout is not changed.

# Accounts and repositories

What kst's releases depend on outside this checkout, and how each is set up. The release steps
are in `release.md`. Checked on 2026-12-23. No passwords or tokens are kept here or in
the repositories, and publishing needs none (see "Trusted publishing").

| Service | Address | Used for | Set up by |
|---|---|---|---|
| invent.kde.org | `graphics/kst-plot` | main repository, CI, releases | KDE |
| invent.kde.org | `websites/kst-plot-kde-org` | the web site | KDE |
| GitHub | `Kst-plot/kst` | copy for Launchpad, Read the Docs; publishes the clients | us |
| Launchpad | `~kst-plot` | Ubuntu packages | us |
| PyPI | `pykst` | pykst | us |
| crates.io | `kstrs` | kstrs | us |
| Read the Docs | `pykst` | pykst's manual | us |
| docs.rs | `kstrs` | kstrs's manual | nothing to set up |

How they connect:

    invent  <- push -  your checkout  - push ->  GitHub Kst-plot/kst
      |                                            |-> Launchpad import -> recipe -> PPA
      |-> KDE CI                                   |-> Read the Docs
      |-> KDE/kst-plot (read-only mirror)          |-> Actions, on client tags -> PyPI, crates.io

Nothing copies invent to `Kst-plot/kst`: push to both.

## invent.kde.org: graphics/kst-plot

- https://invent.kde.org/graphics/kst-plot, remote `origin`
  (`git@invent.kde.org:graphics/kst-plot.git`), default branch `master`. Log in with a KDE
  Identity; pushing needs a KDE developer account and an SSH key.
- **CI:** `.gitlab-ci.yml` includes KDE's Linux Qt 6 template, and `.kde-ci.yml` turns on the tests
  and requires them to pass. It runs on pushes, merge requests and tags, and publishes nothing.
- **Tags** must be annotated; a push with a lightweight tag is rejected. Tags are `3.4.0` for kst,
  `pykst-v3.1.0` and `kstrs-v0.2.0` for the clients.
- **Releases** are made by hand on the web page. invent adds source archives made from the tag.
- **Translations:** KDE's scripty extracts the messages (`Messages.sh`) every night and commits
  translated `.desktop` entries to master, so pull before pushing. The translations themselves
  are in KDE's svn (`trunk/l10n-kf6`); `./get-translations` fetches them, anonymously.
- KDE mirrors the repository to https://github.com/KDE/kst-plot. That mirror is read-only and not
  used by anything here; the publishing workflow doesn't run there.
- Bugs: https://bugs.kde.org, product `kst`. Mailing list: kst@kde.org.

## invent.kde.org: websites/kst-plot-kde-org

- https://invent.kde.org/websites/kst-plot-kde-org, default branch `master`: the static HTML of
  https://kst-plot.kde.org/. Clone it with
  `git clone git@invent.kde.org:websites/kst-plot-kde-org.git`.
- `.gitlab-ci.yml` includes KDE's `website-static.yml`: a push to `master` puts the pages online
  within a minute or so.
- The menu is copied into every page, so a change to it means editing all of them. The Scripting
  page is `pykst/index.html`, a name kept so that old links work.

## GitHub: Kst-plot/kst

- https://github.com/Kst-plot/kst, remote `github` (`git@github.com:Kst-plot/kst.git`), default
  branch `master`. It belongs to the `Kst-plot` organization.
- **Branches used:** `master`, and `UBUNTU-NOBLE`, which is only here: master plus `debian/` and the
  committed translations. `UBUNTU-JAMMY` (22.04) no longer builds, since the move to Qt 6.
- **Pull requests** are merged locally and pushed to both remotes (`merging_github_pr.md`).
- **Workflow** `.github/workflows/clients.yml`, "Publish clients": runs on the tags `pykst-v*` and
  `kstrs-v*`, checks that the tag matches the version in the package, builds, and uploads. It
  runs only in `Kst-plot/kst`. It skips a kstrs version that crates.io already has. kst's own
  tags don't start it.
- **Environments** (*Settings → Environments*), with *Selected branches and tags* and one rule each:

  | Environment | Rule | Ref type |
  |---|---|---|
  | `pypi` | `pykst-v*` | **Tag** |
  | `crates-io` | `kstrs-v*` | **Tag** |

  The dialog starts on *Branch*, and a branch rule never matches a tag: the job then fails with
  "Tag ... is not allowed to deploy". Neither has a required reviewer, so a pushed tag
  publishes at once. There are no secrets.

## Launchpad: ~kst-plot

- https://launchpad.net/~kst-plot, a moderated team. Members can request builds and edit the
  recipe.
- **Import:** https://code.launchpad.net/~kst-plot/kst/+git/kstgithub (also `lp:kst`) copies
  `https://github.com/Kst-plot/kst.git`, every few hours or when asked on that page.
- **Recipe:** https://code.launchpad.net/~kst-plot/+recipe/kst-noble2, not built daily, into the PPA
  below. It must build the UBUNTU-NOBLE branch itself:

      # git-build-recipe format 0.4 deb-version {debupstream}~{time}
      lp:kst UBUNTU-NOBLE

  The recipe used up to 3.3.0+ppa1 took `master` and only `debian/` from UBUNTU-NOBLE
  (`nest-part packaging lp:kst debian debian UBUNTU-NOBLE`). That left out the translations, which
  are committed only on UBUNTU-NOBLE, and built whatever master was at the time. The other
  recipes there are old and unused.
- **PPA:** https://launchpad.net/~kst-plot/+archive/ubuntu/ppa, `ppa:kst-plot/ppa`, for amd64.
  Launchpad signs it with its own key.
- **Priority:** recipe builds are always marked `urgency=low`, whatever `debian/changelog` says, so
  when Launchpad is busy they wait behind other PPA builds. Uploading source packages with
  `dput` would avoid that, but needs a GPG key registered on Launchpad.

## PyPI: pykst

- https://pypi.org/project/pykst/, owner `netterfield`. The account needs two-factor
  authentication.
- **Trusted publisher** (*Your projects → pykst → Publishing*): GitHub, owner `Kst-plot`, repository
  `kst`, workflow `clients.yml`, environment `pypi`.
- A version can be yanked, but never replaced.

## crates.io: kstrs

- https://crates.io/crates/kstrs, owner `netterfield`. Log in with GitHub; the account needs a
  verified email address.
- **Trusted publisher** (*kstrs → Settings → Trusted Publishing*): GitHub, owner `Kst-plot`, repository
  `kst`, workflow `clients.yml`, environment `crates-io`.
- The first version, 0.1.0, was uploaded by hand with a short-lived token, since revoked, because
  crates.io can't create a crate through trusted publishing. Later versions need no token.
- https://docs.rs/kstrs builds the manual of every version by itself.

## Trusted publishing

PyPI and crates.io accept an upload from the GitHub workflow because GitHub vouches for which
repository, workflow file and environment it comes from. So renaming the repository, `clients.yml` or
an environment stops the uploads until the publisher entries above are changed to match.

## Read the Docs: pykst

- https://app.readthedocs.org/projects/pykst/, public at https://pykst.readthedocs.io/, user
  `netterfield`. Log in with GitHub. It builds from `Kst-plot/kst`.
- `.readthedocs.yaml` says how: Python 3.12, `clients/python/docs`, with what
  `clients/python/docs/requirements.txt` lists. Sphinx warnings fail the build. It doesn't need kst.
- **Settings:** *Default branch* is `master`, which `latest` is built from: leave it. *Default
  version* is what https://pykst.readthedocs.io/ opens: the newest `pykst-v` tag.
- **Automation rules** (*Settings → Automation rules*), both for tags:

  | Pattern | Action | For |
  |---|---|---|
  | `^pykst-v` | Activate version | building the manual of each pykst release |
  | `^pykst-v\d+\.\d+\.\d+$` | Set version as default | opening the newest one, but not a pre-release |

- Read the Docs makes `stable` by itself, from kst's tags and not pykst's: don't make it the default.

## The private cmd-tlm repository

kst's ssdb datasource needs the Rust workspace of StarSpec's cmd-tlm, looked for in `../ss/cmd-tlm`.
Without it kst builds without ssdb, as on KDE's CI and Launchpad. Its `packaging/kst-ssdb` builds the
kst-datasource-ssdb debs, which are not in the PPA.

## If something has to be set up again

- **PyPI**, for a project that doesn't exist yet: *Your account → Publishing → Add a new pending
  publisher*, with the values above. The first upload creates the project.
- **crates.io**, for a new crate: make a token (*Account Settings → API Tokens*; a few days,
  `publish-new` and `publish-update`, only that crate), `cargo login`, `cargo publish` from a
  checkout of the release tag, `cargo logout`, revoke the token, then add the trusted publisher.
- **GitHub environments:** create them before pushing the first tag that uses them. GitHub makes a
  missing one by itself, without any rule.
- **Read the Docs:** *Add project*, import `Kst-plot/kst`, name `pykst`, then the settings above.

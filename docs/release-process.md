# Release process

Island publishes unsigned releases for six targets. A signed, stable release is blocked until
signing and notarization work (#97).

## Build and package locally

```bash
./scripts/setup_deps.sh
cmake -B build -S .
cmake --build build
ctest --test-dir build --output-on-failure
python3 scripts/package.py --target macosarm64 --build-dir build --version "$(cat VERSION)" --output-dir dist
```

Package layout:

- macOS/Windows: `island_browser-<version>-<target>.zip`.
- Linux: `island_browser-<version>-<target>.tar.gz`.
- `SHA256SUMS.txt` contains the package digest and file name.
- Each package includes `build-metadata.json` and `THIRD_PARTY_NOTICES.txt`.
- Current metadata is `signed=false`, `notarized=false`, and `publicReleaseEligible=false`.

What has been checked on each target is in `docs/supported-platforms.md`.

## Publish a version

1. Merges do not build `main`, so build it first: dispatch `build-release.yml`, which builds all six
   targets and publishes a new `nightly`. Fix what fails, and try the builds you need to try.
2. Run `python3 scripts/version.py bump <part>` in a pull request. It moves the `[Unreleased]` notes
   in `CHANGELOG.md` under the new version.
3. The owner merges it. Combine stacked release branches first and merge once, because each merge
   that changes `VERSION` starts six builds.
4. `version-tag.yml` tags the commit `v<VERSION>`, and `build-release.yml` builds and publishes it.
5. Check that the release has 13 files: six archives, six installers and `SHA256SUMS.txt`. Only then
   call it published.

A published version is never replaced. If the build fails after the tag exists, dispatch
`build-release.yml` with `commit=v<VERSION>`. A fix to the code needs a new patch version.

## Automatic unsigned releases

`.github/workflows/build-release.yml` runs on pushes to `main` that change `VERSION` (and on
dispatch). Other merges build nothing. It calls `package.yml` for all six targets and, only when all six succeed, publishes
unsigned GitHub releases — never a signed or stable one:

- `nightly`: a rolling prerelease, never marked latest; deleted and recreated each time so its tag
  moves to the built commit (it never moves backwards along `main`). Package version
  `<VERSION>-nightly.<run number>`, or `<VERSION>` when the same run also creates the version
  release.
- `v<VERSION>`: created once, from a build of the commit tagged `v<VERSION>` (or of the commit
  that bumped `VERSION`, when no tag exists yet). A normal release marked as the latest GitHub
  release. Title `Island <VERSION> (unsigned)`, body from
  `python3 scripts/version.py notes <VERSION>`. Never replaced.
- Assets on both: `island_browser-<version>-<target>.zip|.tar.gz` for the six targets (the
  portable builds the in-browser updater installs), one installer per target from
  `scripts/installers.py` — `<target>.dmg` (ad-hoc signed `Island.app` plus an `Applications`
  link), `<target>.deb` (installs to `/opt/island-browser`), `<target>-setup.exe` (per-user Inno
  Setup installer) — and one `SHA256SUMS.txt` (`<sha256>  <file name>` per file, sorted, LF),
  built by `scripts/release_assets.py`.

After a publish succeeds, the `notify-site` job asks the site to rebuild so the website shows the
new release. It needs the optional `SITE_DEPLOY_HOOK` secret, a Vercel deploy hook for the site's
main branch, which lives in the `site-deploy` environment and is available to `main` only. The hook
can only start a site build, and a failure there never fails the release. Without the secret the
site updates on its own schedule, which can take hours.

Note that `<VERSION>-nightly.N` sorts *below* `<VERSION>` in SemVer precedence; treat `nightly`
as its own channel rather than comparing it to version tags. The REST `/releases/latest` endpoint
returns the latest `vX.Y.Z` release (`nightly` is a prerelease and is never latest). The
in-browser updater lists `/releases` and ignores the prerelease flag.

## Other workflows

These run only when someone starts them by hand. Their automatic triggers are paused to save GitHub
Actions minutes, and the original triggers are in git history.

- `package.yml`: builds and packages all six targets without publishing. `build-release.yml` calls
  it.
- `ci.yml`: configure, build and test on each target.
- `search.yml`: the search kernel alone.
- `dependency-check.yml`: reports newer dependencies. It does not change the lock file.
- `release.yml`: the gate for a signed release. It fails on purpose until signing exists.

`.github/workflows/AGENTS.md` has more detail on most of them. No workflow merges dependency updates or
publishes a signed release.

The website is deployed from `island-browser/site`. It reads `VERSION`, `CHANGELOG.md` and the user
guide at the newest release tag.

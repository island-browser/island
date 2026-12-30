# Package managers

How Island reaches Homebrew, apt, dnf, winget and the AUR. **None of this is switched on yet**,
so the commands below do not work. Plan and open decisions:
[issue 309](https://github.com/island-browser/island/issues/309).

`scripts/package_managers.py` writes every file from a published `vX.Y.Z` release. Nightlies are
not sent to package managers.

| Manager | What it gets | Who publishes it |
|---|---|---|
| Homebrew | a cask for the `.dmg` | `packaging/homebrew/update-cask.yml`, run by the tap |
| apt | `.deb` and a flat repository in the `packages` prerelease | `package-managers.yml` |
| dnf | `.rpm` in the `packages` prerelease, metadata on GitHub Pages | `package-managers.yml` |
| winget | three manifest files | by hand, from the workflow artifact |
| AUR | `PKGBUILD` and `.SRCINFO` | by hand, from the workflow artifact |

The apt and dnf repositories hold only the latest version.

## Install commands, once switched on

Homebrew:

```bash
brew install --cask island-browser/tap/island-browser
```

The app is not signed with a Developer ID or notarized, so macOS blocks the first launch: open
it once, then System Settings > Privacy & Security > Open Anyway. The same can happen after an
upgrade. This is also why the cask cannot be in Homebrew's own repository
([Acceptable Casks](https://docs.brew.sh/Acceptable-Casks)).

apt (Debian, Ubuntu):

```bash
sudo curl -fsSL -o /etc/apt/keyrings/island-browser.asc https://github.com/island-browser/island/releases/download/packages/island-browser.asc
```

```bash
echo "deb [signed-by=/etc/apt/keyrings/island-browser.asc] https://github.com/island-browser/island/releases/download/packages/ ./" | sudo tee /etc/apt/sources.list.d/island-browser.list
```

```bash
sudo apt update && sudo apt install island-browser
```

dnf (Fedora, RHEL):

```bash
sudo curl -fsSL -o /etc/yum.repos.d/island-browser.repo https://island-browser.github.io/island/rpm/island-browser.repo
```

```bash
sudo dnf install island-browser
```

winget:

```bash
winget install IslandBrowser.Island
```

AUR:

```bash
yay -S island-browser-bin
```

## Switching it on

1. Create the public repository `island-browser/homebrew-tap`, copy
   `packaging/homebrew/update-cask.yml` to its `.github/workflows/`, and run it once. GitHub
   pauses scheduled workflows of a repository with no activity for 60 days.
2. Make a signing key without a passphrase, used for Island packages only, and store its private
   half as the repository secret `PACKAGE_SIGNING_KEY`. Keep a copy offline: with a new key,
   everyone who added the repository has to add the key again.
3. In the repository settings, set GitHub Pages to deploy from GitHub Actions. The deployment
   replaces the whole Pages site of this repository.
4. Set the repository variable `PACKAGE_REPOS_ENABLED` to `true`. The next release publishes;
   for the current one, dispatch `package-managers.yml` with its version.
5. winget: from the `package-manifests-X.Y.Z` artifact, open a pull request to
   `microsoft/winget-pkgs` with the files under
   `manifests/i/IslandBrowser/Island/X.Y.Z/`.
6. AUR: needs an existing AUR account while registration is closed. Push `PKGBUILD` and
   `.SRCINFO` to `ssh://aur@aur.archlinux.org/island-browser-bin.git`.

The in-browser updater cannot write to `/opt/island-browser`; a package install updates through
its package manager.

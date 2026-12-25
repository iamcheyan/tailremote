# TailRemoteX11

**TailRemoteX11 is a community maintained fork of [TailRemote](https://github.com/LewisOrton/tailremote) focused on Linux X11/Xorg and XRDP desktops.** It keeps the upstream browser viewer, WebRTC transport, and Wayland path where practical, and adds an X11 host so an existing desktop can be reached from a browser.

- **Fork source, Issues and Actions:** [github.com/iamcheyan/tailremotex11](https://github.com/iamcheyan/tailremotex11)
- **Fork website:** [tailremotex11.iamcheyan.com](https://tailremotex11.iamcheyan.com)
- **Upstream:** [github.com/LewisOrton/tailremote](https://github.com/LewisOrton/tailremote)
- **X11 guide:** [docs/X11.md](docs/X11.md)
- **Security policy:** [SECURITY.md](SECURITY.md)

> This fork is not audited or endorsed by the upstream author. Please report X11/Xorg/XRDP and fork packaging issues in [this fork's issue tracker](https://github.com/iamcheyan/tailremotex11/issues), **not** upstream. Report vulnerabilities privately through [this fork's Security Advisories](https://github.com/iamcheyan/tailremotex11/security/advisories/new).

## Relationship to upstream and current integration status

This is a focused Linux/X11 fork, not a replacement for upstream. macOS, Windows, the web viewer, TailRTC, and the Wayland backend come from TailRemote under AGPL-3.0. The fork thanks [Lewis Orton (@MumblingLewis)](https://github.com/LewisOrton) and upstream contributors for creating and continuing to develop TailRemote.

**Do not assume parity with the newest upstream release.** At this revision:

- The Git merge base with upstream is **`f35f252` (`v2.4.0`)**.
- Upstream **`v2.5.0` exists but is not merged yet**. Changes added after the merged baseline — including newer Linux CLI commands such as `start`, `stop`, `direct`, `update`, and `wake`, and other upstream Wayland/Linux changes — are not all present here.
- The Linux tree is not “latest upstream plus one patch”. It retains X11-capable earlier host code and selectively integrates fixes. Some upstream Linux refactors and capabilities are intentionally absent or still pending.
- macOS, Windows and shared transport code remain at the merged baseline until upstream synchronization.
- The X11-specific source in this fork does not add telemetry or new network endpoints.

The weekly sync workflow merges upstream only when the merge and checks complete without conflicts. A conflict stops the sync with the repository unchanged for review. Use the commands in [Inspect and verify this fork](#inspect-and-verify-this-fork) to see the live difference rather than relying only on this status snapshot.

## Differences from upstream

| Area | Upstream TailRemote | TailRemoteX11 fork |
| :--- | :--- | :--- |
| Linux display server | Wayland: Hyprland/Omarchy, wlroots/Sway, and portal-based GNOME/KDE support | Adds existing **X11/Xorg and XRDP** desktops; keeps the Wayland backend |
| X11 screen capture | Not provided | RandR monitor discovery with root-window fallback; **MIT-SHM** capture with **XGetImage** fallback; XFixes cursor composition |
| X11 input | Not provided | **XTest** keyboard, pointer and wheel input; standard Xorg evdev keycodes; releases held keys on disconnect; XScreenSaverSuspend while connected |
| X11 clipboard | Not provided | Bounded `xclip` text/image read and write; XFixes selection watching; host text changes pushed to connected viewers; newly connected viewers fetch current text; copied **PNG** images offered through a short-lived download prompt; KDE `x-kde-passwordManagerHint` content is rejected |
| X11 file drops | Wayland drag-and-drop only | Native X11 **XDND** (`text/uri-list`) to supported apps and file managers, with pointer-target probing and fallbacks |
| X11 virtual desktop | Native Wayland virtual displays | Optional **separate** managed Xvfb + XFWM4 + xterm desktop. It is not an extra monitor of the existing Xorg/XRDP session and does not resize that session |
| Unsupported X11 UI | Wayland Hub panel and display mode controls exist upstream | Physical display-mode controls and the native Wayland Hub panel are unavailable on X11; use the desktop's own XRDP/Xorg controls. A native Wayland Hub panel remains for Wayland |
| Linux service | `tailremote-host.service` | Adds `tailremote-x11.service` with private `~/.config/tailremote/x11.env` display setup; `tailremote-host.service` remains for Wayland |
| Linux packages | `tailremote` / `tailremote-bin` | Fork packages are **`tailremotex11`** (Debian) and **`tailremotex11-bin`** (Arch). They conflict with and replace the upstream `tailremote` package because both ship the same `tailremote` executable and system paths |
| Linux release automation | Upstream manual release workflow | Fork tag workflow builds and attaches `tailremotex11_VERSION_ARCH.deb` on `v*-x11.*` tags; Arch release builds still use the manual inherited release workflow |
| Linux in-app updater | Newer upstream Linux host has update checks/CLI | Not enabled in this fork's current Linux tree; update by downloading a newer fork package |

The X11 host does not capture a microphone; PipeWire audio capture records a configured output sink. A headless machine needs a virtual output sink for audio. See [docs/X11.md](docs/X11.md) for setup, boundaries and security notes.

## Inspect and verify this fork

Everything X11-specific is ordinary source in this repository. No prebuilt fork binary is checked in, and the Linux packages are built from the checked-out source by public GitHub Actions workflows.

### 1. Compare source with upstream

```sh
git clone https://github.com/iamcheyan/tailremotex11.git
cd tailremotex11
git remote add upstream https://github.com/LewisOrton/tailremote.git
git fetch upstream main --tags

BASE=$(git merge-base main upstream/main)
printf 'merge base: %s\n' "$BASE"
git log --oneline --left-right --graph upstream/main...main
git diff --stat "$BASE..main"
git diff --stat "$BASE..main" -- linux docs/X11.md .github/workflows
```

The X11 implementation is concentrated in these files:

| Component | Source |
| :--- | :--- |
| X11 display enumeration and capture | `linux/src/capture/tr_capture_x11.c`, `linux/src/capture/tr_capture_x11.h` |
| Xvfb virtual desktop lifecycle and X11 error trapping | `linux/src/capture/tr_capture_x11_virtual.c`, `linux/src/capture/tr_capture_x11_virtual.h` |
| XTest input and idle inhibition | `linux/src/tr_input_x11.c`, `linux/src/tr_input_x11.h` |
| X11 XDND file drops and target probing | `linux/src/tr_wayland_dnd_x11.c`, `linux/src/tr_drop_target_x11.c`, `linux/src/tr_drop_target_x11.h` |
| X11 clipboard change watching and routing | `linux/src/host/tr_x11_clipboard_watch.c`, `linux/src/tr_clipboard_wayland.c`, `linux/src/host/tr_host_media.c` |
| X11 clipboard image staging | `linux/src/transfer/tr_transfer_clipboard.c` |
| Backend selection and status capability reporting | `linux/src/capture/tr_capture_displays.c`, `linux/src/host/tr_host_status.c`, `linux/src/main.c` |
| Fork regression tests | `linux/tests/test_*x11*`, `linux/tests/test_host_auth.c`, `linux/tests/test_local_auth.c`, `linux/tests/test_transfer_stage_download.c` |

Useful live searches:

```sh
# Backend switch and X11 integration points
rg -n 'TAILREMOTE_BACKEND|tr_capture_is_x11|tr_x11_' linux/src linux/packaging docs/X11.md

# Security-sensitive checks kept in the Linux host
rg -n 'TR_LOCAL_KEY_HEADER|tr_tailscale_is_trusted_loopback_proxy|x-kde-passwordManagerHint' linux/src

# X11 test names and harness setup
rg -n 'test_.*x11|XVFB_RUN|Xvfb' linux/CMakeLists.txt linux/tests
```

In particular, the fork retains upstream's per-run local management capability key (`X-TailRemote-Local`), verifies that loopback Tailscale connections belong to the root-owned proxy before trusting forwarded tailnet identity, and filters KDE password-manager clipboard hints. Regression tests cover those paths.

### 2. Run the public checks yourself

On Debian/Ubuntu, install the build, X11, PipeWire and Web test dependencies:

```sh
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake ninja-build pkg-config \
  libssl-dev libwayland-dev wayland-protocols libpipewire-0.3-dev \
  libx11-dev libxext-dev libxfixes-dev libxrandr-dev libxtst-dev libxss-dev \
  libva-dev libdrm-dev libgbm-dev libx264-dev \
  xclip xvfb xauth xfwm4 xterm dbus-x11 thunar \
  python3 nodejs npm
sudo npm install --global esbuild@0.28.2
```

Build and test the host:

```sh
cmake -S linux -B linux/build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DTAILREMOTE_VERSION="local-$(git rev-parse --short HEAD)"
cmake --build linux/build --parallel
ctest --test-dir linux/build --output-on-failure
node --test tests/*.test.mjs
python3 scripts/minify-web.py --check
```

X11 tests run under disposable Xvfb servers, not your live desktop. Some virtual-desktop integration tests are registered only when `xvfb-run`, `xfwm4`, `xterm`, and `dbus-run-session` are installed. `test_audio_pipewire --fixture` is an opt-in live audio test and is not part of default CTest.

### 3. Build and inspect a Debian package locally

```sh
./linux/packaging/deb/build-deb.sh \
  --binary linux/build/tailremote \
  --version local \
  --arch amd64 \
  --out-dir dist
dpkg-deb --info dist/tailremotex11_local_amd64.deb
dpkg-deb --contents dist/tailremotex11_local_amd64.deb
```

The package should report `Package: tailremotex11`, Maintainer `CHEYAN <me@iamcheyan.com>`, Homepage `https://tailremotex11.iamcheyan.com`, and `Conflicts`/`Replaces: tailremote`. Its payload installs `/usr/bin/tailremote`, the service/desktop files, and the minified Web assets.

### 4. Trace a published build through GitHub Actions

Fork packages are built from source on public runners. Their workflow files are part of this repository, so every build step can be reviewed before running or installing anything:

| Workflow | Trigger and purpose |
| :--- | :--- |
| [CI Checks](.github/workflows/ci-checks.yml) | On pushes touching Linux/Web/TailRTC paths or manual dispatch: web minifier, JS tests, Chromium smoke, TailRTC ASan/UBSan C tests with Mbed TLS and OpenSSL, Debian X11 build/CTest, Arch build/CTest |
| [Release Linux Debian packages](.github/workflows/release-linux-deb.yml) | On `v*-x11.*` tags or manual dispatch: builds from source on Ubuntu 24.04 (`amd64`) and Ubuntu 24.04 ARM (`arm64`), runs CTest/JS/minifier checks, builds `tailremotex11_*.deb`, uploads workflow artifacts, then attaches them to the matching GitHub Release. Existing releases are updated with `--clobber` |
| [Release](.github/workflows/release.yml) | Manual upstream-compatible release workflow for macOS/Windows/Arch and optional upstream R2/Cloudflare publishing. It requires repository secrets/signing services when configured; Linux Arch artifacts now use `tailremotex11-*.pkg.tar.zst`, and checksums/attestations in this workflow cover its release artifacts |
| [Sync upstream](.github/workflows/sync-upstream.yml) | Weekly Monday 07:23 UTC or manual dispatch: merges upstream `main` into an automation branch, runs Debian/Arch/Web/TailRTC checks, and opens a pull request if the merge and checks pass; it does not push directly to `main`, and a conflict stops the workflow for review |
| [Deploy website](.github/workflows/deploy-website.yml) | Publishes `site/` to GitHub Pages when website files change |
| [Build Windows (Unsigned)](.github/workflows/build-windows.yml) | Upstream-oriented unsigned Windows build check |

**Important release-verification note:** the fork's dedicated `.deb` tag workflow currently attaches packages and logs but does **not** create a separate signed checksum file or GitHub build-provenance attestation for those `.deb` files. The inherited `release.yml` checksum/attestation steps do not cover `.deb` packages from the separate workflow. Do not describe a fork package as upstream-signed or endorsed.

To inspect a published package:

1. Find the tag on [GitHub Releases](https://github.com/iamcheyan/tailremotex11/releases) and note its commit SHA.
2. Open [GitHub Actions](https://github.com/iamcheyan/tailremotex11/actions) and find the **Release Linux Debian packages** run for that tag/commit. Check that checkout, tests, package build, and upload jobs all succeeded.
3. Download the package only from that GitHub Release, or build the same tag yourself using the source commands above.
4. Run `dpkg-deb --info`, `dpkg-deb --contents`, and `sha256sum` on the file. If you need independent assurance, rebuild from the tag and compare the executable/package contents; GitHub's artifact digest is attached to the workflow artifact, not to a third-party mirror.

Older `v2.1.0-x11.*` releases predate the package rename and use legacy `tailremote` archive names. New tag releases use `tailremotex11` package names.

## Install a fork release

Open [GitHub Releases](https://github.com/iamcheyan/tailremotex11/releases) and use the Linux package listed for your architecture when available. New Debian packages are named `tailremotex11_VERSION_ARCH.deb`; new Arch packages are named `tailremotex11-VERSION-RELEASE-ARCH.pkg.tar.zst`.

```sh
# Debian / Ubuntu amd64 (use the actual downloaded filename)
sudo apt install ./tailremotex11_VERSION_amd64.deb

# Arch Linux / Omarchy
sudo pacman -U tailremotex11-*.pkg.tar.zst
```

`tailremotex11` replaces/conflicts with upstream `tailremote` because the shared executable and system paths cannot coexist. The executable command remains `tailremote`. For an existing Xorg/XRDP desktop, enable `tailremote-x11.service` after creating `~/.config/tailremote/x11.env` with your real `DISPLAY` and `XAUTHORITY` values. Follow [docs/X11.md](docs/X11.md#user-service) for the service and optional sleep-inhibition setup.

To run once from a source build against your current desktop:

```sh
TAILREMOTE_BACKEND=x11 DISPLAY=:0 XAUTHORITY="$HOME/.Xauthority" \
  ./linux/build/tailremote up --web-dir "$PWD/web"
```

The local HTTP listener is `127.0.0.1:7442`; Tailscale Serve publishes HTTPS on port `7443`. Do not enable Tailscale Funnel.

## Credits and license

TailRemoteX11 is maintained independently and distributed under [AGPL-3.0](LICENSE), like upstream TailRemote. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) and [SECURITY.md](SECURITY.md). Upstream's original design, documentation, tests and shared implementation are credited to Lewis Orton and TailRemote contributors.

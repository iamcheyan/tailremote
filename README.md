# TailRemoteX11

**TailRemoteX11 brings browser based remote desktop access to Linux X11 sessions.** It is a community maintained fork of [TailRemote](https://github.com/LewisOrton/tailremote), with an X11 backend for existing Xorg and XRDP desktops while retaining the upstream Wayland implementation and shared viewer and transport.

- **Project:** [tailremotex11.iamcheyan.com](https://tailremotex11.iamcheyan.com)
- **Source and releases:** [github.com/iamcheyan/tailremotex11](https://github.com/iamcheyan/tailremotex11)
- **Upstream:** [github.com/LewisOrton/tailremote](https://github.com/LewisOrton/tailremote)
- **X11 guide:** [docs/X11.md](docs/X11.md)
- **Issues and support:** [github.com/iamcheyan/tailremotex11/issues](https://github.com/iamcheyan/tailremotex11/issues)

> Please report X11/Xorg/XRDP and packaging issues in this fork's issue tracker, **not** in upstream TailRemote. Report security vulnerabilities privately through this fork's [Security Advisories](https://github.com/iamcheyan/tailremotex11/security/advisories/new).

## What this fork adds

TailRemoteX11 works with an existing Xorg session, including common Debian desktops and XRDP. The X11 host provides:

- Screen capture with RandR monitor discovery and XFixes cursor composition.
- Keyboard, pointer, and scroll input through XTest.
- Touch controls in the browser viewer.
- PipeWire output audio and bidirectional X11 text clipboard synchronization.
- Native XDND file drops to supported desktop applications.
- An optional private Xvfb desktop with XFWM4 and xterm. This is a separate desktop; it does not extend or resize the existing Xorg or XRDP session.
- Screen saver inhibition while viewers are connected, plus system sleep inhibition when authorized by the host system.

The existing Wayland backend remains available. On X11, physical display mode controls and the native Wayland Hub panel are unavailable. See the [X11 guide](docs/X11.md) for dependencies, behavior, and deployment boundaries.

## Install a release

Open [GitHub Releases](https://github.com/iamcheyan/tailremotex11/releases) and download the Linux package for your system when it is listed. Debian and Ubuntu packages use the `.deb` format and are built for `amd64` and `arm64`.

Install a downloaded Debian package with:

```sh
sudo apt install ./tailremotex11_VERSION_amd64.deb
```

Replace the filename with the downloaded package and use `arm64` for ARM systems. The Debian package is named `tailremotex11` and replaces/conflicts with the upstream `tailremote` package because both install the same `tailremote` executable and system files. The executable and user service retain the compatible names `tailremote` and `tailremote-x11.service` / `tailremote-host.service`; the correct service depends on the desktop backend. Follow [docs/X11.md](docs/X11.md#user-service) to configure the X11 user service for your display and Xauthority file.

### Automatic Linux package releases

Pushing a version tag in the form `v2.1.0-x11.6` starts the GitHub Actions release workflow. It builds and checks `tailremotex11` `.deb` packages for `amd64` and `arm64`, then attaches both packages to that tag’s GitHub Release. The workflow source is [release-linux-deb.yml](.github/workflows/release-linux-deb.yml).

## Build and run from source

On Debian or Ubuntu, install the build and X11 test dependencies:

```sh
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake ninja-build pkg-config \
  libssl-dev libwayland-dev wayland-protocols libpipewire-0.3-dev \
  libx11-dev libxext-dev libxfixes-dev libxrandr-dev libxtst-dev libxss-dev \
  libva-dev libdrm-dev libgbm-dev libx264-dev \
  xclip xvfb xauth xfwm4 xterm dbus-x11 thunar \
  python3 nodejs npm
npm install --global esbuild@0.28.2
```

Build the Linux host and run the available checks:

```sh
cmake -S linux -B linux/build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DTAILREMOTE_VERSION=2.1.0-x11.6
cmake --build linux/build --parallel
ctest --test-dir linux/build --output-on-failure
node --test tests/*.test.mjs
python3 scripts/minify-web.py --check
```

To run against the current X11 display, set the display and Xauthority values for your session:

```sh
TAILREMOTE_BACKEND=x11 DISPLAY=:0 XAUTHORITY="$HOME/.Xauthority" \
  ./linux/build/tailremote up --web-dir "$PWD/web"
```

Use your actual `DISPLAY` and `XAUTHORITY` values. The default local HTTP listener is `127.0.0.1:7442`; the host can publish HTTPS through Tailscale Serve on port `7443`. See the [X11 deployment guide](docs/X11.md) before setting up a background service.

## Project relationship and credits

TailRemoteX11 is maintained independently to support Linux X11 users while preserving the upstream project’s design and functionality where practical. The fork thanks [Lewis Orton (@MumblingLewis)](https://github.com/LewisOrton) for creating and continuing to develop TailRemote. Changes from upstream are periodically integrated and checked in this fork.

## License

TailRemoteX11 is distributed under [AGPL-3.0](LICENSE). See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for third party notices and [SECURITY.md](SECURITY.md) for security reporting information.

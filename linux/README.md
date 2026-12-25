# Linux host

TailRemoteX11 is a community maintained fork with native C11 **X11 (Xorg / XRDP)** and Wayland capture and input, PipeWire audio, hardware HEVC/H.264 encoding (NVENC, VA-API, and software fallback), clipboard sync (`xclip` / `wl-clipboard`), an optional Xvfb virtual desktop, and sleep inhibit.

> Report X11/Xorg/XRDP and fork package bugs in [TailRemoteX11 Issues](https://github.com/iamcheyan/tailremotex11/issues), not in upstream TailRemote. For the full X11 setup guide, see [docs/X11.md](../docs/X11.md).

## Install

Download the fork's distinctly named `tailremotex11` package from [GitHub Releases](https://github.com/iamcheyan/tailremotex11/releases). Debian package filenames are `tailremotex11_VERSION_ARCH.deb`; Arch package filenames are `tailremotex11-VERSION-RELEASE-ARCH.pkg.tar.zst`. The package owns the existing `tailremote` command and system paths, so it replaces/conflicts with the upstream `tailremote` package and cannot be installed alongside it.

- **Arch Linux / Omarchy (x86_64):**
  ```sh
  sudo pacman -U tailremotex11-*.pkg.tar.zst
  systemctl --user enable --now tailremote-host.service
  ```
- **Ubuntu 24.04+ / Debian (amd64 / arm64):**
  ```sh
  sudo apt install ./tailremotex11_*_amd64.deb   # or tailremotex11_*_arm64.deb
  systemctl --user enable --now tailremote-host.service
  ```

Enable HTTPS Certificates in your [Tailscale Admin Console](https://login.tailscale.com/admin/dns) (or switch TailRemote to **LAN / VPN** mode), then run `tailremote status` or open the Hub UI (`tailremote`) to connect.

## Support Matrix

### Tested & Supported

These environments are actively tested on real x86_64 and ARM64 (`.deb`) setups and receive full bugfix support:

| Environment | Packaging | Capture & Input | Audio | Virtual Display | Hardware Video |
| :--- | :--- | :--- | :---: | :---: | :--- |
| **Hyprland** (Omarchy / Arch) | `.pkg.tar.zst` | Native Wayland / wlroots | **Yes** | **Yes** | NVENC / VA-API / SW |
| **Sway** (Arch / Ubuntu / Debian) | `.pkg.tar.zst` / `.deb` | Native Wayland / wlroots | **Yes** | **Yes** | NVENC / VA-API / SW |
| **GNOME Wayland** (Ubuntu 24.04+ / Arch) | `.deb` / `.pkg.tar.zst` | `xdg-desktop-portal` + PipeWire | **Yes** | **Yes**¹ | NVENC / VA-API / SW |
| **KDE Plasma 6 Wayland** (Arch / Ubuntu / Debian) | `.pkg.tar.zst` / `.deb` | `xdg-desktop-portal` + PipeWire | **Yes** | **Yes**² | NVENC / VA-API / SW |

<sub>¹ GNOME virtual displays use `xdg-desktop-portal` with live Match Screen resize; requires a one-time local approval (remembered automatically) and an active unlocked session.</sub><br />
<sub>² KDE virtual displays require Plasma 6.5+ (live Match Screen resize requires Plasma 6.8+) and a one-time local approval (remembered automatically).</sub><br />
<sub>System audio uses PipeWire across all supported sessions. Display wake (DPMS) works on Hyprland and Sway; sleep inhibit works everywhere.</sub>

### Best-Effort

May work via standard Wayland protocols, without per-compositor guarantees:

- Other Wayland compositors implementing `xdg-desktop-portal` (`ScreenCast` + `RemoteDesktop`) + PipeWire, or standard `wlroots` screencopy / virtual-pointer / virtual-keyboard protocols (e.g. Niri, River, COSMIC).
- Other Linux distributions (e.g. Fedora, NixOS, openSUSE) built from source with CMake + Ninja.

### X11 and other environments

- **X11 / Xorg / XRDP** is supported by this fork; see [docs/X11.md](../docs/X11.md).
- Legacy distributions without PipeWire are best-effort; PipeWire is required for audio capture.
- Request additional distributions, package formats, or compositor support in [this fork's issue tracker](https://github.com/iamcheyan/tailremotex11/issues).

## Build from source

Requires CMake 3.20+, Ninja, pkg-config, a C11 compiler, Wayland development headers (`wayland-protocols`), and OpenSSL (`libssl-dev` / `openssl`). Install PipeWire (`libpipewire-0.3-dev`) for audio/portal capture and `libsystemd` (`libsystemd-dev`) for `xdg-desktop-portal` support, plus `libei` (`libei-dev`) for virtual display input (`libxkbcommon` and `wl-clipboard` are runtime dependencies):

```sh
cmake -S linux -B linux/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build linux/build
```

Run the C contract test suite with:

```sh
ctest --test-dir linux/build --output-on-failure
```

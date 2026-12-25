# Security Policy

This repository is the community maintained **TailRemoteX11** fork, focused on Linux X11 (Xorg / XRDP) support while retaining the upstream Wayland implementation and shared browser viewer and transport.

> **Report X11 and fork-specific issues in this repository, not in upstream TailRemote.** The upstream maintainer is not responsible for changes, packages, releases, or security fixes in this fork.

## Reporting a Vulnerability

Please do not report security vulnerabilities through public GitHub issues.

Use **[GitHub Private Vulnerability Reporting](https://github.com/iamcheyan/tailremotex11/security/advisories/new)** to send a private report to the TailRemoteX11 maintainer.

Include:

- A clear description of the vulnerability and its impact.
- Steps to reproduce or a minimal proof of concept.
- The affected component (X11 host, Wayland host, Web viewer, or packaging) and version or commit.
- Any relevant configuration details, with tokens, private addresses, and other secrets removed.

Please allow time to investigate and prepare a coordinated fix before public disclosure.

## Non-security bugs and support

Open a regular [GitHub Issue](https://github.com/iamcheyan/tailremotex11/issues) for X11/Xorg/XRDP bugs, package issues, and other fork support requests. Include redacted diagnostics from `tailremote status` or relevant service logs. Do not post access tokens, session cookies, private keys, or `.dmp` memory dumps in public issues.

Security problems in the unmodified upstream project can also be reported to upstream through [LewisOrton/tailremote Security Advisories](https://github.com/LewisOrton/tailremote/security/advisories/new).

## Security Model

- **Tailscale mode**: Tailscale provides the private WireGuard network. TailRemoteX11 serves the browser UI and signaling over Tailscale Serve HTTPS and uses WebRTC DTLS/SRTP for media. Local management requests use a per-run capability key rather than assuming every loopback connection is trusted; loopback Tailscale proxy requests are checked against the root-owned proxy socket before forwarded tailnet identity is trusted.
- **Direct Network (LAN / VPN)**: HTTP signaling and authentication are not encrypted by the host. Use only on a trusted private LAN or inside an encrypted VPN. Do not expose the Direct Network port to the public internet or untrusted networks.
- **Upstream features inherited by this fork**: macOS and Windows hosts and the Web viewer come from upstream TailRemote. Their security properties and release signing originate upstream; review the upstream project and source before relying on them.
- **Linux packages in this fork**: Packages built by this repository's GitHub Actions workflows come from this fork's public source. Verify the workflow run and checksums before installing, especially if you obtained a package from a third party.

## Supported Versions

Security fixes are provided for the latest `main` branch and the latest X11 release published by this repository. Older releases are not guaranteed to receive fixes.

## Scope notes

- Tailnet access control is delegated to Tailscale ACLs and node sharing. This fork does not add per-session approval prompts on top of Tailscale.
- Direct Network uses a host-generated token and rate limiting; network attackers on an untrusted LAN can intercept plain HTTP signaling and must be excluded from the threat model.
- Telemetry is not added by the X11 implementation. This fork's Linux host does not include the inherited in-app updater and does not perform update checks; update by downloading a newer fork package.
- Reports must include a concrete, reproducible issue against the current source or a published fork release. Unverified automated scanner output alone is not sufficient.

# Security Policy

## Scope & Threat Model

`precislided` runs as an unprivileged user-space daemon (`$USER`) interacting with:
- Read-only kernel multitouch devices (`/dev/input/event*`)
- A user-owned UNIX datagram control socket (`0600` permissions in `$XDG_RUNTIME_DIR` or UID-scoped `/tmp/precislide-<uid>.sock`)
- Virtual keyboard/scroll synthesis (`/dev/uinput`) when enabled in `v0.3+`
- Local user configuration (`~/.config/precislide/config.toml`) and session/system D-Bus APIs

`precislided` **never** requires `setuid` root or elevated runtime capabilities (`CAP_SYS_ADMIN`). Local privilege boundaries rely on standard `udev` `uaccess` seat rules and UNIX filesystem permissions.

## Supported Versions

| Version | Supported |
| --- | --- |
| `0.2.x` (`main`) | Yes |
| `0.1.x` (prototype) | Unsupported (superseded by `0.2.0`) |

## Reporting a Vulnerability

Please **do not** disclose security vulnerabilities (such as local privilege escalation via `udev` rules, cross-user socket spoofing, lockscreen bypass, or arbitrary command execution via IPC) in public GitHub issues.

Instead:
1. Open a **GitHub Security Advisory** (`Security -> Advisories -> Report a vulnerability`) at https://github.com/sky-ruler/precislide/security, or
2. Email **skyruler3281@gmail.com** with subject `[SECURITY][precislide]` and reproduction details.

We aim to acknowledge reports within **72 hours** and coordinate a fix + advisory cleanly before public disclosure.

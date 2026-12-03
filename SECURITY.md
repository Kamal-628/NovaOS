# Security Policy

> **Important:** Nova OS is an **experimental** Linux desktop and distribution project. It is not hardened or validated for production or primary daily-driver use.

## Supported Versions

Only the `main` branch and the latest tagged pre-release are actively reviewed.

| Version / Branch | Supported |
|---|---|
| `main` | Best-effort experimental maintenance |
| Older snapshots / tags | No |

## Reporting a Vulnerability

If you discover a security vulnerability in Nova OS (for example: privilege escalation in D-Bus/Polkit daemons, path traversal in backup/restore, unsafe Kickstart/installer behavior, or credential leakage):

1. **Do not** open a public GitHub issue with exploit details.
2. Report the issue privately using **GitHub Private Vulnerability Reporting** under the repository's **Security -> Advisories** tab (when enabled), or contact the repository maintainer directly.
3. Include:
   - Affected file(s), component, or script
   - Clear reproduction steps or proof of concept
   - Impact assessment and any suggested mitigation

## Security Architecture & Boundaries

For detailed security design documentation, trust boundaries, and known limitations, see [docs/SECURITY.md](docs/SECURITY.md), [docs/INSTALLER_SECURITY.md](docs/INSTALLER_SECURITY.md), and [docs/KERNEL_SECURITY.md](docs/KERNEL_SECURITY.md).

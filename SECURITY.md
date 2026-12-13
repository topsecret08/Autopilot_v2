# Security policy

## Supported versions

Security fixes are provided for the current release line:

| Version | Supported |
|---|---|
| 2.3.x | yes |
| < 2.3 | no |

## Reporting a vulnerability

Please **do not open a public issue** for a security problem.

Use GitHub private vulnerability reporting:
**Security → Advisories → Report a vulnerability** in this repository.

Include:
- affected version/commit and build (`build-info.json` if available);
- steps to reproduce;
- impact (remote/local, auth required, physical access required);
- logs without API keys, tokens, passwords or private keys.

Best-effort response: initial triage within 7 days. There is no bug bounty.

## Scope

In scope: controller firmware, HMI firmware, CAN/Wi-Fi protocols, web API/PWA,
Android app, OTA/signature verification, authentication and secret handling.

Out of scope: physical attacks on a running 220 V apparatus, unsafe DIY wiring,
third-party forks, and issues that require the API key or physical access unless
they bypass an intended security boundary.

## Secrets

- Never commit API keys, OTA private keys, Android keystores or passwords.
- `tools/keys/ota_sign_public.pem` is public by design; the private key lives
  only in the OTA_SIGNING_KEY GitHub Actions secret.
- Pull requests touching `.github/`, `tools/keys/`, `ota/`, `api_auth`,
  `estop_logic` or `safety_gate` need maintainer review.

## Safety

This is an open hardware/software project controlling mains-voltage heaters.
It is **not certified** and comes without warranty. Do not operate unattended;
use a physical E-STOP and a properly rated safety relay.

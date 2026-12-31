# Post-Quantum Cryptography (PQC) Readiness

**Reference:** [USG Follow-Up Joint Statement on Post-Quantum Cryptography (ODNI, ONCD, NSA, CISA, NIST — Dec. 30, 2026)](https://www.nsa.gov/Press-Room/Press-Releases-Statements/Press-Release-View/Article/4687735/usg-follow-up-joint-statement-on-post-quantum-cryptography/)

Recent joint advisories from U.S. national security and standards agencies highlight an urgent risk to traditional public-key cryptography from both quantum computing advances and novel mathematical discoveries by frontier AI/SI labs—reinforcing the need to migrate toward **NIST PQC standards** and **CNSA 2.0** (using approved interim algorithms where 2.0 is not yet supported).

Because **Project ALICE** treats its entire network infrastructure as Personally Identifiable Information (PII), cryptographic resilience is a core architectural requirement.

## Threat Model for Project ALICE

1. **Harvest Now, Decrypt Later (HNDL):** Encrypted traffic captured today over public networks (cloud-to-edge overlay tunnels, API calls, SSH) could be decrypted later if it relies solely on vulnerable classical public-key exchange.
2. **Asymmetric Key Exchange Exposure:** Classical ECC/RSA key exchanges (e.g., X25519, Ed25519, ECDHE) are the primary targets—whereas high-entropy **symmetric** primitives (AES-256, ChaCha20, SHA-256/512, HMAC) remain much stronger with doubled key sizes.
3. **Constrained Edge Hardware:** Microcontrollers (ESP32 / ESP32-S3) have tight RAM/flash budgets, making full PQC signatures/KEMs on-device challenging without careful planning.

## Component-by-Component Audit & Migration Plan

| Layer | Current Cryptography | PQC / Cryptographic Hardening Path |
| --- | --- | --- |
| **Overlay Mesh (`Tailscale` / WireGuard)** | Curve25519 + ChaCha20-Poly1305 | Minimize public exposure, track upstream Tailscale/WireGuard PQC hybrid key-exchange support, and layer symmetric PSKs where supported. |
| **SSH / Remote Admin** | Ed25519 / Tailscale SSH | Prefer OpenSSH hybrid PQC key exchange (`mlkem768x25519-sha256` / `sntrup761x25519-sha512`) and short-lived session authorization. |
| **Cloud & Web APIs (`HTTPS` / `TLS 1.3`)** | TLS 1.3 (ECDHE) | Enable hybrid PQC key exchange (`X25519MLKEM768`) in client/server TLS stacks (OpenSSL 3.5+ / BoringSSL) and keep WordPress/API tokens scoped & rotatable. |
| **Pi ↔ ESP32 Local Links** | WPA2/WPA3 Wi-Fi + 256-bit Bearer tokens | Keep traffic isolated to local/private Wi-Fi, use 256-bit random symmetric Bearer tokens (`hmac.compare_digest`), and evaluate ESP-IDF PQC/TLS options as they mature. |

## Actionable Priorities

1. **Crypto-Agility:** Avoid hardcoding cryptographic assumptions; keep tokens, SSH keys, and TLS configs easy to rotate.
2. **Favor High-Entropy Symmetric Auth on Edge Bridges:** All MCP bridges (`pi-oled-mcp`, `pi-cam-mcp`, `pi-audio-mcp`) and ESP32 HTTP endpoints use 256-bit random Bearer tokens with constant-time verification.
3. **Track NIST & CNSA 2.0 Milestones:** Audit host OpenSSL, OpenSSH, and Tailscale versions quarterly and enable NIST-approved PQC hybrid algorithms as upstream packages ship them.

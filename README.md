# Project ALICE

**A**daptive **L**ocal **I**nference and **C**ommand **E**nvironment

**Project Page:** [szabomakes.com/projects/project-alice](https://szabomakes.com/projects/project-alice/)

## Executive Summary
**Project ALICE** is a private, security-bounded personal AI system that connects an autonomous software agent to physical edge hardware over an encrypted Tailscale network.

**What it's used for:**
- **Hands-free wearable assistance:** Ask questions via Bluetooth earbuds and capture on-demand snapshots from a wearable camera for real-time visual help.
- **Physical status & alerts:** Push text and graphics to local ESP32 OLED displays.
- **Lab & site operations:** Draft logs, manage GitHub repos, and run scheduled automation.

## Overview
- Project ALICE is a local-first, security-conscious network architecture that connects edge devices, local compute, and optional cloud services.

## Key Architectural & Design Pillars
- **Networked Infrastructure:** Developing a networked architecture where a single operator can move between any environment with continuous local, personal AI/SI oversight to augment their capabilities.
- **Cyber/Physical Capability:** Capabilities span both online (digital) and physical domains.
- **Cyber-Physical Systems:** Pre-defined algorithms and control logic ensure critical decisions—especially those with physical consequences—execute exactly as planned using hardened code.
- **Physical AI/SI:** Where prediction, pattern sensing, and strategic oversight are needed for the operator, AI/SI can suggest and request approval to implement physical or cyber actions.
- **Security:** Treat the entire network infrastructure as Personally Identifiable Information (PII) and protect it as such.
- **(Optional) Cloud Capability:** Capacity may be offloaded to the cloud, provided all communication follows PII-handling policy: sanitization, encryption, and anonymization.

## Post-Quantum Cryptography (PQC) Readiness
In light of the [Dec. 30, 2026 USG Joint Statement on Post-Quantum Cryptography](https://www.nsa.gov/Press-Room/Press-Releases-Statements/Press-Release-View/Article/4687735/usg-follow-up-joint-statement-on-post-quantum-cryptography/) warning of risks to traditional public-key cryptography from frontier AI/SI and quantum advances, Project ALICE tracks PQC migration as a core security priority:
- **Hybrid PQC Transport:** Prioritize hybrid PQC key exchange (`X25519MLKEM768` for TLS 1.3, `mlkem768x25519-sha256` / `sntrup761x25519-sha512` for OpenSSH) as upstream stacks ship them, aligned with NIST/CNSA 2.0 guidance.
- **High-Entropy Symmetric Edge Auth:** Keep edge MCP bridges and ESP32 endpoints protected with rotatable 256-bit symmetric Bearer tokens inside private overlay networks.
- **Full Threat Model & Audit:** See [docs/post-quantum-readiness.md](docs/post-quantum-readiness.md).

## Current Status
- **[Done]** Agent runtime (Hermes Agent) online with persistent memory, modular skills, and unprivileged OS isolation
- **[Done]** Discord command interface and out-of-band external-API notification hook
- **[Done]** Zero-trust userspace Tailscale mesh connectivity across cloud and edge nodes
- **[Done]** Restricted MCP hardware bridge verified over Tailscale: Raspberry Pi gateway controlling an ESP32 OLED display (text & graphics)
- **[Done]** Scoped WordPress publishing workflow on SzaboMakes.com (project pages, drafts, and automated engineering logs)
- **[Done]** Integrated GitHub workflow (`gh` CLI) for repo-backed development
- **[In Progress]** Wearable wireless camera node (ESP-IDF firmware + MCP bridge) and backpack gateway audio integration
- **[Planned]** Environmental sensing, everyday appliance control, and local inference integration

## Hardware BOM (Simplified)
- **Edge Gateway:** Raspberry Pi (Ubuntu Server) — runs Tailscale, restricted MCP bridges, and local voice TTS/STT
- **Wearable Camera Node:** ESP32-S3 Camera Module — untethered Wi-Fi camera for on-demand snapshots
- **Status Display Node:** ESP32 Microcontroller + 0.96" I2C OLED display — USB-tethered text & pixel-art status screen
- **Audio Interface:** Bluetooth wireless earbuds — paired to the Pi gateway for mic input & spoken replies
- **Power & Connectivity:** USB-C power bank, mobile hotspot / Wi-Fi, and USB data cables

## Engineering Logs

[![Engineering Log #1 — Bringing ALICE Online](media/engineering-log-1.jpg)](https://szabomakes.com/engineering-log-1-bringing-alice-online-at-szabomakes/)

- **[Engineering Log #1: Bringing ALICE Online at SzaboMakes](https://szabomakes.com/engineering-log-1-bringing-alice-online-at-szabomakes/)** ([Markdown copy](docs/engineering-log-1.md))
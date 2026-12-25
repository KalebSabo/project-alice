# Project ALICE

**A**daptive **L**ocal **I**nference and **C**ommand **E**nvironment

**Project Page:** [szabomakes.com/projects/project-alice](https://szabomakes.com/projects/project-alice/)

## Overview
- Project ALICE is a local-first, security-conscious network architecture that connects edge devices, local compute, and optional cloud services.

## Key Architectural & Design Pillars
- **Networked Infrastructure:** Developing a networked architecture where a single operator can move between any environment with continuous local, personal AI/SI oversight to augment their capabilities.
- **Cyber/Physical Capability:** Capabilities span both online (digital) and physical domains.
- **Cyber-Physical Systems:** Pre-defined algorithms and control logic ensure critical decisions—especially those with physical consequences—execute exactly as planned using hardened code.
- **Physical AI/SI:** Where prediction, pattern sensing, and strategic oversight are needed for the operator, AI/SI can suggest and request approval to implement physical or cyber actions.
- **Security:** Treat the entire network infrastructure as Personally Identifiable Information (PII) and protect it as such.
- **(Optional) Cloud Capability:** Capacity may be offloaded to the cloud, provided all communication follows PII-handling policy: sanitization, encryption, and anonymization.

## Current Status
- **[Done]** Agent runtime (Hermes Agent) online with persistent memory, modular skills, and unprivileged OS isolation
- **[Done]** Discord command interface (structured project/publishing channels) and out-of-band external-API notification hook
- **[Done]** Zero-trust userspace Tailscale mesh connectivity and Taildrop file exchange
- **[Done]** Restricted MCP hardware bridge (`medulla_oled`) verified end-to-end over Tailscale: Raspberry Pi edge gateway → ESP32 (MicroPython) → SSD1306 128×64 OLED (text & 1-bit `MONO_HLSB` bitmaps)
- **[Done]** Scoped WordPress publishing workflow on SzaboMakes.com (project directory, drafts, white papers, and weekly automated engineering logs)
- **[Done]** Orchestrated coding & GitHub workflow (`gh` CLI + Claude Code) integrated on the agent host
- **[In Progress]** Expanding edge hardware bridges toward environmental sensing and everyday appliance control
- **[Planned]** Local inference integration and full home/lab cyber-physical orchestration

## Engineering Logs

[![Engineering Log #1 — Bringing ALICE Online](media/engineering-log-1.jpg)](https://szabomakes.com/engineering-log-1-bringing-alice-online-at-szabomakes/)

- **[Engineering Log #1: Bringing ALICE Online at SzaboMakes](https://szabomakes.com/engineering-log-1-bringing-alice-online-at-szabomakes/)** ([Markdown copy](docs/engineering-log-1.md))
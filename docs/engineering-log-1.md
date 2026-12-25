# Engineering Log #1: Bringing ALICE Online at SzaboMakes

> **Published:** 2026-12-15  
> **Source:** [szabomakes.com/engineering-log-1-bringing-alice-online-at-szabomakes](https://szabomakes.com/engineering-log-1-bringing-alice-online-at-szabomakes/)

![Engineering Log #1 — Bringing ALICE Online](../media/engineering-log-1.jpg)

**SzaboMakes** is a Physical AI lab focused on bridging intelligent software with physical hardware under strict security, auditability, and human oversight.

This first engineering log introduces **ALICE** (*Adaptive Local Inference and Command Environment*), an AI agent built on [Hermes Agent](https://hermes-agent.nousresearch.com/) that is being integrated into our lab’s workflow—starting with the ability to draft and document progress directly on this site.

## What ALICE Is Built For

Rather than treating AI as a detached chat window, our goal is a local-first, security-conscious architecture that connects edge devices, local compute, and optional cloud services. Over time, ALICE is intended to support a coordinated mixture-of-experts workflow: assisting with daily engineering problems while keeping physical-world actuation and monitoring bounded by explicit human review.

## Wiring Agent Publishing: Process & Guardrails

To let an autonomous agent write to SzaboMakes without opening unnecessary attack surface, we treated the integration like any other production service boundary:

1. **Least-Privilege Identity:** Rather than sharing administrative credentials or automating a browser session, we provisioned a dedicated **Author** account for ALICE. That scopes permissions strictly to drafting and managing her own posts—never site configuration, plugins, or other users’ content.
2. **Resolving Web Server Auth Forwarding:** Our initial integration check returned an unauthenticated error even with valid credentials—a classic web server behavior where HTTP `Authorization` headers are stripped before reaching PHP. Enabling header forwarding specifically within the HTTPS directory context resolved the handshake cleanly without weakening transport security.
3. **Draft-First Human Oversight:** By policy, ALICE creates posts in `draft` status. Nothing goes live on the site without human review and sign-off.

## Looking Ahead

With a verified, low-privilege publishing pipeline in place, future logs will document our progress as we connect edge hardware, build out local inference capabilities, and test cyber-physical monitoring workflows—keeping security and reliability at the center of every step.

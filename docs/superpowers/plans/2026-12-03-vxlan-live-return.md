# Real VXLAN Return Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Connect Linux-decapsulated IPv4 VXLAN UDP replies to reserved PPE1 reverse NAT/LAN output with lifecycle-safe software fallback.
**Architecture:** Post-policy candidate cache with referenced conntrack and exact virtual identity; NETDEV ingress cloning/learning; private QDMA wrapper and owned PPE1 entries. Existing upstream VXLAN/netfilter/mt76 files remain untouched.
**Tech Stack:** AN7581 Linux6.18.60, independent992/overlay, host ASan/UBSan,8core persistent CCS.
**Spec:** docs/superpowers/specs/2026-12-03-vxlan-live-return-design.md

## Global Constraints

- Native source only in additive overlays/992; no action7 and no online release of quarantine/reservation.
- Require reserved PPE1, parked PON, latched WED/external-NPU fences, default-zone confirmed IPv4 UDP SNAT reply and IPS_OFFLOAD.
- VXLAN device identity, VNI, conntrack reference, exact tuple and epoch all participate in admission.
- Unsupported packet, rule loss or submission failure must preserve software forwarding.
- Local edit/test/commit/push then CCS pull/build. Retain caches and build intermediates. Every flash retains settings and exports a fresh backup.

## Review Focus

- Kernel flowtable deletion must stop injection even if conntrack remains alive.
- Device ifindex reuse or VNI mutation must not reuse an old tenant's BIND.
- A cloned first miss must not duplicate traffic delivered by software.
- PPS/hash collisions or unknown second-table state must never overwrite another owner.
- Worker/hook/notifier teardown must not invert RTNL, flow mutex, PPE or neighbour locks.

## Task1: Policy and lifecycle cache

- [x] Write RED tests for packet boundaries, flowtable/conntrack admission, lease identity and generation.
- [x] Add pure helpers and bounded post-policy candidate cache/observe diagnostics, referenced lifecycle and invalidation.
- [x] Verify host suite and exact CCS narrow compilation.

## Task2: Real injection and owned binding

- [x] Add NETDEV hooks, bounded skb copy/QDMA wrapper, owned DMA learning and exact BIND readback; no injection in observe mode.
- [x] Allow only existing outbound VXLAN template rules in first table while live return mode is active; always permit cleanup callbacks.
- [x] Add/review invalidation and fallback counters; run host suite and narrow/full CCS builds.

## Task3: Device acceptance

- [x] Preserve settings flash and validate observe tuples against actual conntrack/NAT/VNI.
- [x] Enable live mode and prove real UDP return BIND/LAN delivery/checksum plus initial learning fallback.
- [x] Exercise lifecycle and unsupported-profile negatives, then bounded sustained transfer and software fallback.
- [x] Record final support matrix and restore a usable image/config/network. Commit/push documentation.

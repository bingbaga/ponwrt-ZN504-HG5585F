# Bounded VXLAN reinjection trial implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Measure CPU-to-PPE miss and learned keys with finite fixtures and physical output quarantine.

**Architecture:** New overlay builder/guard plus private TX hooks reuse existing QDMA and reboot-latched RX capture. No BIND or production decapsulation.

**Tech Stack:** AN7581 Linux6.18.60, CCS8core persistent Compose, host sanitizers.

**Spec:** docs/superpowers/specs/2026-12-03-vxlan-reinject-trial-design.md

## Global constraints

- New overlays and992 only; no upstream VXLAN/netfilter/NPU changes.
- Default off, fixed packets, zero BIND, physical GDM TX gate plus raw RX quarantine until reboot.
- CCS local commit/push→remote pull; compatible prepared tree and cache reuse.
- Retain DUT settings and backup, board/hash/sysupgrade-T before upgrade.

## Review focus

- NETDEV_TX_OK does not imply submitted; BUSY retains skb ownership.
- Never clear quarantine or reopen GDM output online after an attempted injection.
- Reject uninitialized PPE, physical default-port nibbles, nonzero BIND or active WED/NPU.
- Compare full learned80B entries and descriptor sources; fixture VLAN is not trusted identity.
- Keep no long-lived sender work; hold RTNL through finite TX for owner lifetime.

## Task 1: Fixed fixture, admission and private QDMA submission

- [ ] Add failing host fixtures for exact wire/checksum/VID and admission negative cases.
- [ ] Implement pure builder and guard; run sanitizer suite.
- [ ] Add private TX common parameter and wrapper without changing ordinary callers.
- [ ] Add reboot-latched lab command, GDM gate readback and matching raw UNB snapshot.
- [ ] Review, narrow CCS compile and complete CT probe image.

## Task 2: Silicon measurement and recovery

- [ ] Backup/settings-preserving flash, verify build/board/rootfs/ABI.
- [ ] Seed real LAN flow, quiesce bindings, run DUT-local finite trial with forced-reboot watchdog.
- [ ] Capture returned frames and full learning keys; distinguish refused/error/no-return/success.
- [ ] Restore probe-off image and verify30config hashes, LuCI, GPY211C and LAN-to-WAN.
- [ ] Record limits and decide whether CPU-output BIND negative tests are ready.

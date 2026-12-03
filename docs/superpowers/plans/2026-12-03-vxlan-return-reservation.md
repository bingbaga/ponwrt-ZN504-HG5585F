# Exclusive return domain implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement task-by-task.

**Goal:** Eliminate idle WAN owner deadlock and establish a fail-closed reserved second PPE table before return NAT.

**Architecture:** Private992 guards and overlay helpers; no upstream VXLAN/netfilter changes. Root lab commands park inactive PON and reserve the second table until reboot.

**Tech Stack:** AN7581 Linux6.18.60, persistent CCS8core Compose, host ASan/UBSan.

**Spec:** docs/superpowers/specs/2026-12-03-vxlan-return-reservation-design.md

## Global constraints

- No active optical/PON disruption; park requires adminDOWN/no carrier/users0, explicit boot probe.
- No return BIND before domain and CPU-output discrimination checks.
- WED/NPU/QoS/PON entrance mutations fail closed while reserved, latch through errors until reboot.
- Every image uses CT-only/noHonk Actions merge, caches/rootfs checks, offdevice backup and preserve settings.

## Review focus

- PON may be adminUP without carrier; carrier alone never permits parking.
- HTB teardown retains WAN role, so reboot separates normal/dynamic/reserved tests.
- WED attachment must use its actual hw_lock; flow lock alone is insufficient.
- Hardware readback and observed learned tuples matter more than flags.
- Reservation must never silently accept a flow from an unvalidated VNI/virtual interface.

## Task1: Ownership and reservation diagnostics

- [ ] RED tests for inactive-PON parking, reserved entry controls and forwarding port restriction.
- [ ] Private park/reserve controls plus source/mode diagnostics; compile and review.
- [ ] Host suite, exact narrow Kbuild and probe-on CT image.

## Task2: Silicon domain acceptance

- [ ] Preserve settings flash, prove HTB failure owner, park idle PON and enter HTB mode.
- [ ] Observe real WAN learning and compare with CPU second-table keys.
- [ ] Reboot, reserve table, test PON/QoS reentry refusal and physical LAN/WAN negative tuples.
- [ ] CPU-output owned BIND only after above passed; gate production return NAT on its result.
- [ ] Build/flash probe-off, verify config/Web/PHY/external route, document result and remaining requirements.

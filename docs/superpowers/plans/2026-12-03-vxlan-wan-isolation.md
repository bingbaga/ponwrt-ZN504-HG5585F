# WAN/CPU isolation implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Validate WED attachment fencing and physical WAN access to the CPU-selected PPE table before reverse NAT integration.

**Architecture:** Extend existing finite fixed fixtures and lab-only readback. Separate physical UNB learning from quarantined CPU injection; never infer BIND matching from hash alone.

**Tech Stack:** Linux6.18.60 AN7581, OpenWrt,8-core CCS Compose, host ASan/UBSan.

**Spec:** docs/superpowers/specs/2026-12-03-vxlan-wan-isolation-design.md

## Global Constraints

- Independent992 and new/private overlays, no upstream VXLAN/netfilter change.
- Phase1 never writes BIND; production ingress remains software.
- Current fixture limit6, MAC/checksum/length validity, explicit TX msgs and complete80B readbacks.
- Four-GDM output gate, raw RX quarantine and WED attachment block remain latched through errors until reboot.
- Local commit/push then CCS pull/build, persistent caches, keep DUT settings and offdevice backups.

## Review Focus

- Physical evidence must identify actual ingress, observed post-NAT tuple, table, state and full entry.
- WAN/QoS mode may remain active after deleting the HTB qdisc; reboot is the restoration boundary.
- WED attach returning an error may still permit WLAN software fallback; inspect actual WED active state and refusal log.
- Physical and CPU measurements are sequential; no BIND discrimination claim is made.
- A failed isolation test blocks production reverse NAT, rather than weakening authorization.

## Task1: Lab diagnostics and fixtures

- [x] RED tests for fixed WAN tuple and valid checksums, original fixtures unchanged, invalid variants refused.
- [x] Add WAN fixture selection, record constructed TX descriptor msgs, peek bounded80B FOE and WED-fence diagnostics.
- [x] Reject unsafe harness delay, distinguish write failure and partial submission; include tc-full in lab configuration.
- [x] Host suite and local syntax/patch checks, commit/push, CCS build probe-on image.

## Task2: Hardware evidence

- [x] Flash preserving config, verify WED detached fence/re-probe refusal, reboot.
- [x] Measure default WAN and attempt dynamic WAN/QoS. HTB returned Resource busy; dynamic mode remains an explicit coverage gap.
- [x] Run corresponding finite CPU fixtures after quiescing WAN and WED, correlate full keys and domains.
- [x] Evaluate the conditional gate. NOT SATISFIED: dynamic WAN/QoS and PON ingress remain unverified; do not implement return BIND.
- [x] Flash matching probe-off firmware, validate30config hashes/Web/PHY/routes/LAN external reachability, stop temporary processes.
- [x] Record measured limits and result, intended-file commit/push.


Production CPU-decapsulation/PPE reverse-NAT integration remains pending trusted-domain proof; this diagnostic stage did not enable it.

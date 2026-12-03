# VXLAN reinjection domain implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Collect reliable read-only forwarding-domain state before considering CPU reinjection.

**Architecture:** A private overlay owns a fixed register snapshot and seq output; the existing opt-in VXLAN initialization registers it. No packet or flow behavior changes.

**Tech Stack:** AN7581 Linux6.18.60, existing debugfs/FE helpers, CCS Compose.

**Spec:** docs/superpowers/specs/2026-12-03-vxlan-reinject-domain-design.md

## Global constraints

- Independent992/private overlays only; no VXLAN/netfilter core or NPU changes.
- Root-only read-only fixed registers; no raw-write API or probe activation.
- Preserve caches and configuration; verify board/hash/compatibility and off-device backup before flash.
- Snapshot values are observations, not evidence of hardware VNI matching.

## Review focus

- Read both packed default-port words; do not confuse port index8 with a shift of32.
- Snapshot must not invoke SRAM table commands or interpret zero before initialization as a ready PPE.
- Copy before formatting, with the existing flow mutex then PPE lock ordering.
- Keep hardware decap probe disabled and ordinary forwarding behavior intact.

## Task 1: Read-only forwarding-domain diagnostic

**Files:** new `target/linux/airoha/files/drivers/net/ethernet/airoha/airoha_vxlan_domain_impl.h`; registration in `airoha_vxlan_impl.h`; assessment evidence update.

**Interface:** `airoha_vxlan_domains_show(struct seq_file *, void *)`, root0400 file `vxlan_domains`, record format version1.

- [ ] Capture only whitelisted configuration registers from existing macros; no table control register or counter reads.
- [ ] Retain raw offsets/words, per-port default CPU nibble, PPE status and timestamp, plus software initialization/quarantine flags.
- [ ] Run existing regression suite and narrow CCS Kbuild, then fresh review before committing the implementation.
- [ ] Commit/push and build full CT lab image with decap probe disabled; verify delivered files and ABI.
- [ ] Preserve-config flash, verify health, collect before/after LAN seed snapshots, restore runtime and document unknowns.

Diagnostic-only source addition does not require a synthetic mock-register unit test; Kbuild and real snapshot output are the applicable checks. Any future admission or forwarding logic requires its own failing behavioral fixture first.

## Build iteration adjustment

`ccs/check-vxlan.sh` previously invoked Kbuild with a hand-built compiler/flag
list. The complete build uses OpenWrt KERNEL_MAKE flags, including KCFLAGS,
HOSTCFLAGS and SOURCE_DATE_EPOCH-derived build timestamp. Reuse KERNEL_MAKE
for the same driver-directory target so narrow checks do not invalidate
unrelated command files. Validate on CCS that this check and a subsequent
complete build preserve unrelated Kbuild commands; do not infer success
merely from cache hit rates.

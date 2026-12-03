# VXLAN decapsulation experiment implementation plan

> **For agentic workers:** Use executing-plans to implement this plan inline. No agent delegation is needed. Unchecked items below are future work, not work completed during the investigation.

**Goal:** Implement a default-off AN7581 action7 experiment that establishes the actual stripping, recirculation, descriptor and isolation semantics before admitting any automatic decapsulation flow.

**Architecture:** Extend the existing independent 992 patch and new overlay headers. Separate a passive RX/SRAM observation stage from an explicitly armed experiment; capture and discard experimental returns. Production forwarding is a later stage whose admission depends on the experiment, not on control-word names.

**Tech stack:** Linux6.18.60 Airoha PPE/QDMA, C, host sanitizer tests, CCS persistent kernel build, settings-preserving HG5585F CT firmware.

**Spec/evidence:** [assessment, sections7–8](../../an7581-vxlan-decap-assessment.md#7-继续追踪后的编码准备度).

## Readiness decision

The evidence is enough to write this experiment without guessing where to hook RX, how to read SRAM, or which observed fields encode action7 and internal identity. It is not evidence that a production VXLAN decapsulation backend already works. Silicon observations necessarily require an executable experiment; more static constant searches cannot replace that step.

The chosen next implementation is the controlled experiment. Direct outer-key-to-LAN binding is rejected because no per-packet VNI/inner-flow isolation has been proved. CPU stripping/reinjection is a separate possible backend and must prove its own matching domain; it is not silently substituted for hardware stripping.

## Global constraints

- Retain upstream code and existing fork patches. Put private hooks only in the independent `target/linux/airoha/patches-6.18/992-*.patch`; put implementation in new overlay headers beside `airoha_vxlan_impl.h`.
- No changes to VXLAN core, netfilter core, release defaults, NPU blob or ClankerNPU are required for the first experiment.
- Default off; require explicit lab arming. Ordinary packets and the existing encapsulation path keep their current handling.
- `ppe_lock` serializes the shared FE table controller. Never use unsynchronized devmem. No sleeping or userspace copies while holding the spinlock.
- Allocate only owned dynamic slots32–63. Do not borrow factory fixed slots1/4. Their reuse and action7 on dynamic slots are experiment questions.
- Do not advertise hardware decapsulation, accept nft/TC decap rules, or deliver experimental returns to LAN/VXLAN devices before the gates below pass.
- Read the lab topology and freshly verify addresses/routes before device access. All firmware flashes retain settings, export an off-device backup and pass board/hash/`sysupgrade -T` checks.
- CCS builds retain toolchain, prepared kernel, Kbuild objects, download/ccache and stable container paths; no full clean. Use the Actions config merge, CT-only/noHonk scope and actual Web/MaxLinear rootfs checks.

## Review focus

- An identical outer tuple with another VNI must never inherit the first VNI's forwarding action.
- Wire bytes resembling0x7298 are untrusted; descriptor markers also require a current owned rule and valid lifecycle state.
- Scattered RX frames and recycled descriptors must not combine identity from one fragment with data from another.
- Interface deletion, timeout, reset and slot reuse must revoke the FOE before releasing identity/template ownership.
- A transformed packet cannot be called a successful software fallback when its original outer identity has already been lost.

## Task 1: Same-controller SRAM readback

**Files:** new overlay `airoha_vxlan_table.h`; adapt private table helpers in `airoha_vxlan_impl.h`; new `tests/vxlan/test_table.c`; extend `tests/vxlan/run.sh`.

**Interface:** `int airoha_vxlan_table_read(struct airoha_vxlan *v, unsigned int slot, unsigned int bank, u32 data[4])`, called with `ppe_lock` held. Private helper only; not a new exported kernel API.

- [ ] Write a failing fixture for slot37/bank2: command0x00022501, completion only on bit31 SET, and data registers0x208c/88/84/80 in that order. Test timeout, invalid slot/bank and no publication of partial output. Use a fake register bus only at the MMIO boundary.
- [ ] Run the fixture and observe the missing implementation fail, then implement the helper and rerun the full VXLAN suite.
- [ ] Read banks0–3 as four words and bank4 control from0x2080. Reject slot>=64/bank>4. A snapshot of all17 words is valid only if all reads succeed; retain its epoch for correlation.
- [ ] Share controller fault state with writes. A read timeout prohibits subsequent table commands until controlled recovery; do not guess whether the command completed. Preserve owned entries/slots until invalidation is confirmed.
- [ ] Expose root-only read-only snapshots with explicit validity/error, never a public raw-write register interface. Copy bounded state under the lock and format seq output after unlocking.

## Task 2: Descriptor identity and passive capture

**Files:** new overlay `airoha_vxlan_decap_rx.h`; private RX hook in992 at `airoha_qdma_rx_process()`; PPE-side state in a new decap implementation header; new `tests/vxlan/test_decap_rx.c`.

**Pure interface:** `bool airoha_vxlan_decap_rx_decode(u32 msg0, u32 msg2, struct airoha_vxlan_decap_rx_id *id)`. Result fields: `u16 marker`, `u8 virtual_if`; decoding conveys no authorization.

- [ ] First test `(msg0 >>14)&0xffff` and `(msg2 >>24)&0xff`, marker0x7298 and interface0xe2..0xf5. Include boundary/out-of-range values and unrelated descriptor bits. Test that an equal VLAN field in packet bytes grants no identity.
- [ ] Add a test for complete-frame-only consumption and first/last-fragment identity consistency. Define an explicit PASS/DROP result: every consumed skb has exactly one owner and is freed once.
- [ ] Implement passive capture before DSA metadata and PPE learning, after assembling the full skb. Snapshot the descriptor words before recycling; keep PON control packets on their existing path.
- [ ] Do not globally reinterpret0x7298 or borrow skb->cb. Passive mode records bounded raw words/header bytes and does not retarget a packet. Active owned experiment returns are captured and dropped.
- [ ] Correlate with the current armed session, owned FOE index, interface reference and epoch. Treat absent/ambiguous provenance as insufficient to deliver to a tenant device. Record reasons separately from normal encapsulation counters.

## Task 3: Candidate encoder and finite ownership state machine

**Files:** new overlay `airoha_vxlan_decap_format.h` and `airoha_vxlan_decap_impl.h`; `tests/vxlan/test_decap_format.c`, `tests/vxlan/test_decap_state.c`; minimal private hooks in992.

**Interfaces:** pure `int airoha_vxlan_decap_candidate_encode(const struct airoha_vxlan_decap_candidate *in, u32 words[17], u32 foe[20])`; states OFF, OBSERVE, ARMED, CAPTURE, QUIESCING, FAULT. The candidate is an experimental request, never an accepted production flow.

- [ ] Test an independently derived IPv4 fixture: template control0x80001245, words7/8 hold reversed outer IPv4 addresses, word15 holds VNI<<8, initially cleared unused words. For HNAPT0/1, preserve the original learned tuple; set word8 action bits31:29 to7 and word10 low7 bits to0x40|slot.
- [ ] Test the native identity fields separately: marker0x7298 at byte0x2e/word11 high16; ACTDP in word10 high8; IB2 port at word4 bits8:5. Native port4 means PPE1 recirculation, not LAN4 or CPU. Preserve unrelated fields; do not enable generic IB1 bit23.
- [ ] Use separate capture-only trials for CPU-directed output and native PPE1 recirculation. A CPU-directed trial is a deliberate deviation from native programming, so failure there alone does not disprove action7. No physical GDM/WDMA output is permitted.
- [ ] Refuse activation until passive observations establish RX provenance. Refuse multiple active experiment rules, existing template ownership, a mismatched UNB key, incompatible packet type, changed epoch, nonzero unowned slot, or inability to serialize with normal offload updates.
- [ ] Snapshot/read back all written banks before BIND. Failures at every bank, commit, timeout or teardown must keep the slot quarantined; no successful status on partial completion.
- [ ] Implement bounded lifetime/packet count and a watchdog, with teardown registered before arming. Stop traffic first, invalidate owned FOE, confirm invalidation, then clear the template and release references. If invalidation cannot be confirmed, use existing fail-closed PPE handling.

## Task 4: CCS build and isolated silicon measurement

**Files:** reproducible lab harness under `scripts/` with explicit tuple/session arguments and bounded duration; raw artifacts under `output/<run>/`; update the assessment with observations.

- [ ] Quiesce automatic hardware bindings during the active probe and confirm no pre-existing inner-flow rule could forward a recirculated packet to a physical port. Use temporary runtime control, retain software connectivity/configuration, and restore the original runtime mode on exit. Failure to prove isolation means OBSERVE only.
- [ ] Commit/push intended files, run the CCS Git/Compose build with the resolved CT-only configuration and cached kernel workflow. Verify kernel ABI, image checksum, Web/LuCI and actual MaxLinear files. Flash99.1 only through the documented settings-preserving procedure.
- [ ] Recheck traffic generator8.20, its actual route/NAT source seen on WAN199.100, and .44's management route. Capture on both outer and returned paths; preserve full RX descriptors, owned FOE and all17 SRAM words with timestamps/epoch.
- [ ] Send finite low-rate fixtures changing one field at a time: VNI237/238 with the same outer/inner tuple; inner source ports41001/41003; wrong local endpoint/UDP port; IPv4 options/fragments; invalid VXLAN I/reserved bits; truncated lengths; nonzero/bad UDP checksum; ECN cases.
- [ ] First establish action7's actual byte delta and frame layout, marker/interface/hash, number of passes, and suitability of a dynamic slot. Detect a loop or unrelated drop immediately; no throughput/soak test before these facts are known.
- [ ] Disable the candidate, repeat the valid fixture through stock Linux VXLAN, and confirm software delivery plus zero experimental bindings. After reboot/teardown verify settings, Web, MaxLinear WAN carrier/default route and LAN-to-upstream traffic.

## Task 5: Conditional production backend

This task is deliberately conditional: its exact matcher cannot be chosen until Task4 reports what the silicon retains or validates. A failed isolation gate is a legitimate unsupported-hardware result, not permission to weaken admission.

- [ ] Require per-packet outer endpoint/VNI isolation and correct inner-flow matching, with negative evidence from same-tuple/different-VNI tests. If VNI is lost and not verified in hardware, leave hardware mode disabled.
- [ ] Capture actual nf_flow_rule match/actions for this project's routed VXLAN profile. Do not assume ordinary VXLAN netdevices create lwtstate or TUNNEL_DECAP actions. Reject missing/partial ENC masks and unsupported actions.
- [ ] Only then connect ingress registration, owned rule/template lifecycle and output resolution to automatic flow offload. Route/FDB/neighbour/netdev changes must synchronously revoke authorization before reuse.
- [ ] Separate hardware stripping, CPU validation/reinjection, full bypass, and software fallback counters. Confirm checksum/ECN/TTL/MTU semantics before admitting each packet profile, then run long-duration and fallback tests.

## Investigation record

Completed: native FE table protocol; action7 vs generic decap-bit distinction; QDMA marker/interface extraction and hook registration; marker/ACTDP encoding; IB2 port4 meaning; current RX hook location; conditional netfilter generation; explicit experiment and stop conditions.

Partially answered: original TX magic producer and full hardware execution order. The first is not a prerequisite for an explicitly constructed experiment; the second requires that experiment. Neither is described as a verified deployed path.

Unanswered runtime gates: VNI/inner-key isolation, dynamic-slot action7 behavior, actual returned packet/checksum/ECN semantics and ordinary netdevice rule output. This plan's experiment is ready to implement; the production backend is not declared ready to enable.


## Execution adjustment after source review (2026-12-02)

The native descriptor marker/hash is itself an experimental unknown, so it cannot contain active returns. The baseline has no verified live FE/PSE/QDMA drain. The implemented first experiment therefore latches **all raw QDMA RX drops** before the candidate FOE commit, before GDM/PON dispatch, and keeps quarantine through teardown until hardware reset on reboot. A DUT-local collector saves bounded capture and reboots independently of Ethernet SSH. Only CPU output0 is accepted; native PPE1 recirculation output4 is refused until independent egress containment is demonstrated. Slot reuse is prohibited for the rest of the boot. This replaces Task3's former assumption that invalidation alone permits online recovery.

Task1, passive Task2 and the CPU-directed subset of Task3 have host sanitizer coverage and passed narrow CCS Kbuild. Task3's hardware fault/teardown matrix remains to be exercised; tests of the pure state helper do not prove kernel concurrency or silicon completion. The first complete experimental image is built from2cecbd92c2, including review fixes; later commits add the standalone trial harness. Production Task5 remains conditional on Task4 evidence.


## Silicon result and completion boundary (2026-12-03)

CPU-directed action7 on dynamic slot32 is now measured:113Bouter→63Binner,marker7298,virtualife2,reason16/hashc84. SRAM writes/readbacks and post-stop zeroing passed. The identical outer tuple with VNI238 also returned under the VNI237 template/virtual interface; inner41003 also shared the outer rule. Therefore the required per-packet VNI isolation gate failed for this candidate programming. Automatic decapsulation Task5 is not enabled, nor is PPE1 recirculation tested. More MTU/ECN/performance testing of an inadmissible forwarding mode would not change that gate.

Software fallback pcap confirms20VNI237 frames delivered to vx237 and0VNI238 of30mixed sent; no corresponding BIND. Driver now explicitly refuses VXLAN ingress/ENC match hardware admission. Final lab-scope image preserves encapsulation support and removes the decap-probe boot parameter. The final `55392f1ee4` CCS build exited 0, passed image/rootfs checks, and was settings-preserving flashed to the CT DUT; post-reboot Web, MaxLinear carrier/default route, upstream reachability, and unchanged configuration hashes were verified. Review fixes and all eight host C fixtures/two Python cases pass; actual fault injection at every hardware bank/commit is not claimed. Full runtime evidence and build identities are in assessment section9 and output/vxlan-decap-device/.

# VXLAN learning, software fallback and stability

**Goal:** reproduce and correct the lab's learning failure, verify software fallback and sustained hardware encapsulation, assess IPv4 hardware decapsulation.

**Architecture:** preserve the independent Airoha overlay/992 patch and default-off behavior. Fix the layer proven responsible by packet/FDB evidence. Keep a repeatable lab profile and bounded traffic evidence; do not turn off legitimate VXLAN learning or invent hardware support.

**Constraints:** CCS Compose/persistent caches/all cores for builds; local commit/push before CCS pull. Existing CT config generation, Web/PHY manifest checks and settings-preserving upgrade contract apply. Test .44 eth0 through 99.1 to host8.20, preserve production configs and remove temporary lab state.

- [x] Fast-forward local and CCS checkout from origin; inspect upstream delta and installed firmware compatibility.
- [x] Reproduce 55000→4789 failure, capture translated outer source and resulting FDB learning.
- [x] Verify symmetric fixed 4789 source/destination with dynamic learning; capture both endpoints and run TCP/UDP software fallback with no tunnel BIND/template growth.
- [x] Record the symmetric-port lab profile and validate both endpoint captures. Learning is normal NAT-observed-source behavior; no generic learning suppression or upstream VXLAN changes.
- [x] Run sustained encapsulation and sample matching FOE BIND/slot/errors, kernel logs, memory and receiver results. Investigate any early retirement; retain relevant-event invalidation.
- [x] If driver changes are necessary, add regression first, change only independent extension, run host suites and CCS incremental check/final image; retain settings for flash and verify Web/WAN.
- [x] Assess decapsulation using retained vendor/98K evidence, current FE/PPE ingress representation and VNI/outer tuple isolation requirements. Report capability separately from enabled support.
- [x] Remove test interfaces/routes/rules/processes, compare config hashes and verify Web/WAN, document evidence and remaining limits, commit/push.

Decision: no new design approval needed; user explicitly authorized investigation, fixes, tests and independent-patch scope. Diagnostic/root-cause-first, planning, CCS and regression-first workflows apply.

## Execution ledger

- Origin pulled to be49cc608f; upstream merge had no remaining driver delta.
- Reproduced 55000→4789 learning failure. Router capture shows source8.20 translated to199.1; learned return destination199.1 uses a different UDP tuple. Symmetric4789→4789 restores bidirectional data without suppressing learning. NAT exemption is the general underlay alternative; no RouterOS persistent changes made.
- Final-image learning test:60s TCP734.76Mbps;20s UDP99.995Mbps,208340packets,0loss; templates0 throughout, matching tunnel BIND absent. Original tests also passed.
- Baseline unrelated br-lan neighbour update removed active tunnel BIND. Independent helper now filters neighbour dependencies; epoch still covers concurrent attach. Fresh review found inner IPv4-via-IPv6 dependency and pre-ticket stale MAC; added live translated-inner-route neighbour validation and rejects IPv6 next hops. Kernel current macro collision fixed with regression fixture.
- Final build e6e43b88e048.lAcIUsaG exit0,8cores/persistent caches, Actions merge/CT/noHonk/required rootfs checks. Intermediate24a3 build failed on current macro; not installed. Driver-only88d check exit0. Final full image contains the later review fixes.
- Image SHA25673fdd3cc6323b965bf5e818ff087da237a595a5b646226e53a3978ae2a420f09; board/checksum/sysupgrade-T verified; off-device backup6596d7661959749a19ad4179d6c3cb33cc3770e182fb4dbee4d4ee592a6d1ba0. Default sysupgrade retained all30 config hashes. Installedr43404-e6e43b88e0.
- Actual unrelated neighbour change now preserves BIND; actual VXLAN neighbour failed state removes it and increments neigh_flushes. Postboot WAN/external ping and LuCI form/overview200.
- 20minTCP+10minUDP+60sreverse started19:23:21CST with10s driver/BIND/memory/netdev-byte samples. Monitor startup corrected for BusyBox lacking nohup: it runs through a persistent SSH process on.44; discarded initial unmonitored run kept as warmup evidence.
- Completed20minTCP906.46Mbps/135970947072bytes;10minUDP299.99Mbps/18750261packets,389loss(0.0020746%),453out-of-order;60sreverse896.39Mbps. Loss in5one-second intervals remains unlocalized; no lossless claim.
- 191snapshots/1913seconds. TCP119continuousBINDsamples/1188s;UDP59/584s;slot32ref1,updatedtimestamps,stabletemplatecountwithinstage. SoftwareTXdelta1008/0bytes respectively. No added neighbour flush, hardware errors or fatal state. Dmesg delta only packet capture promiscuity changes.
- Cleanup complete:bothinterfaces,hostroute,temporaryflowtable/rules/servers/monitorremoved;30confighashesmatchpreflash. LuCIform/overview200,WANGPY211C/carrier/defaultcorrect,bothAPs,LANexternalping3/3.
- Evidence and limitations recorded in docs/an7581-vxlan-learning-stability.md and docs/an7581-vxlan-decap-assessment.md. No new binary decompilation claimed; retained CCS REA evidence reused.

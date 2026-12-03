# VXLAN CPU reinjection domain investigation

Continue the authorized decapsulation investigation after the action7 VNI
isolation failure. A production backend requires a per-packet identity which
cannot be forged by physical ingress or another VXLAN interface.

The alternatives are hardware VNI classification before stripping, or CPU
validation before reinjection into an independently isolated hardware domain.
Neither is proved. A virtual-interface VLAN and output ACTDP are insufficient
proof. FoeHashFun's extra-table selector comes from the static FoeAddEntry API
argument at byte0xb8, not a demonstrated receive-descriptor identity. Follow
actual hardware learning rather than copying the static table-placement API.

The next bounded deliverable is a read-only forwarding-domain snapshot in a
new private overlay header, registered beside the existing VXLAN diagnostics.
It captures both PPE global/table/hash/default CPU-port registers, all current
GDM ingress/forwarding settings, CDM forwarding settings, software initialization
and quarantine state. Include raw addresses/values and timestamp; do not claim
these registers prove packet matching. Copy under flow_offload_mutex and
ppe_lock, release locks before seq output. Expose root-only mode0400 and no
write handler. GDM changes under RTNL can overlap these reads; do not claim
a globally atomic hardware snapshot. No arbitrary register access, BIND, classifier programming,
packet injection or new module activation is introduced.

Use existing overlay/992 boundaries. Retain release defaults, NPU firmware,
ClankerNPU, and upstream patches. Build on CCS from local commit/push with
Actions configuration merge, all8 cores and persistent caches. Validate image
ABI/rootfs files before a settings-preserving CT flash and export backup.

After boot, collect the snapshot before and after a real LAN-to-WAN seed;
verify actual routes and unchanged configuration. This establishes current
register state only. Further experiments must establish miss forwarding,
trusted ingress discrimination and table ownership before permitting CPU
injection, much less automatic decapsulation.

# AN7581 VXLAN extension

Status: experimental IPv4 encapsulation backend; default off. No hardware-hit or bidirectional-offload claim. Decapsulation and IPv6 outer tunnels remain software paths until the FE ingress key, VNI isolation and checksum/MTU behavior have been verified on hardware. Keep the existing 98K firmware.

## Integration and upstream updates

All implementation files are new under `target/linux/airoha/files/drivers/net/ethernet/airoha/`. The new `992-net-airoha-add-opt-in-vxlan-encapsulation.patch` adds private hooks to `airoha_ppe.c` and private fields to `airoha_eth.h`. Existing patches, release configs and firmware blobs are unchanged. OpenWrt's overlay copies the new files into the kernel tree before patching. `airoha_vxlan_impl.h` is included inside the PPE translation unit to reuse its private lock and FOE commit helpers without exporting an API or moving upstream code.

Upstream updates can still invalidate a hook's context or driver API. Resolve that small patch against the new prepared tree; never use patch fuzz to conceal an incompatible API or force the hardware path on another SoC.

## Supported experimental profile

The initial route is physical Airoha ingress → routed IPv4 TCP/UDP → static VXLAN device → physical Airoha underlay egress. It uses the existing `nf_flow_table` redirect action rather than fabricating tunnel actions in netfilter. Only exact IPv4 address/port matches are accepted; bridge rules, encapsulated ingress, VLAN/PPPoE actions, PON, IPv6, tunnel metadata and replication are excluded. Use one address domain with unambiguous inner tuples; overlapping tenants are not supported.

The VXLAN device must have an explicit IPv4 local and remote address, destination port 4789, a fixed source-port range (`max == min + 1`, with min at least 1024; Linux uses the half-open interval `[min,max)`), explicit TTL, TOS 0, `nolearning`, `noudpcsum`, and `df unset`. GBP/GPE, remote checksum extensions and metadata mode are rejected. FDB replay enumerates every remote for the selected MAC (or the all-zero fallback) and rejects replication or a remote that differs from the configured endpoint. Underlay routing must resolve directly to a running Airoha physical port with a valid neighbour and room for the 50-byte outer header. Initial RX binding also requires an untagged, unfragmented IPv4 TCP/UDP packet with TOS 0 and matching original tuple.

This profile does not establish correct behavior for ECN changes after binding, oversized packets, every IP-ID/fragmentation case, or ingress hash aliasing. Those are hardware acceptance gates, not capabilities inferred from passing host tests. The read-only boot switch is deliberately disabled by default while these remain unverified.

## Enable only for a controlled hardware test

Merge `configs/vxlan-experimental.config` after the Actions merge of `configs/an7581.config` and `configs/release.config`, then apply the existing CT-only, no-Honk and ccache constraints and run `make defconfig`. Verify the resolved `.config`, device rootfs, Web components and MaxLinear WAN PHY as required by `AGENTS.md`. This fragment does not change the normal CT build.

The built-in driver's boot argument is `airoha_eth.vxlan_encap=1`. With the default argument omitted, the extension allocates no state, registers no notifiers and writes no tunnel registers. Ordinary offload keeps its existing path. This change does not edit the active router's boot arguments or flash it.

Example VXLAN profile (replace every address and interface with a verified test topology):

```sh
ip link add vx-test type vxlan id 100 local 192.0.2.1 remote 192.0.2.2 \
    dev wan dstport 4789 srcport 4789 4790 ttl 64 tos 0 \
    nolearning noudpcsum df unset
ip link set vx-test mtu 1450 up
```

Configure the overlay addresses/routes and the normal nftables hardware flowtable for the verified test interfaces. A VXLAN interface alone does not create an eligible routed connection. Failed admission returns an error to the existing flowtable callback and leaves forwarding in software.

## Resource lifecycle

Only dynamic slots 32–63 are used. The format follows the retained vendor evidence in `an7581-stock-vxlan-offload.md`: control bank 4 followed by banks 0,1,2,3; FOE IPv4 action 6 at offset 0x22 and enable/index at 0x28. The FE completion bit is acknowledged when bit 31 is SET. MMIO timeout propagates as failure; a partially written slot is quarantined.

Identical templates share a reference count. Before releasing a template, the driver scans all shadow FOEs that reference the slot, because a software flow can bind multiple hardware hashes. Only successful invalidation permits reuse. SRAM invalidation failure disables PPE and blocks automatic reinitialization until reboot. A tunnel-controller timeout prevents further template programming.

Netdevice, neighbour, FIB and VXLAN FDB changes synchronously block admission, unlink software templates and invalidate their hardware copies. A worker waits for RTNL writers and repeats the flush before accepting a fresh snapshot. An epoch prevents an old route/FDB snapshot from being committed after an event. The retired netfilter rule ages out normally; existing traffic may remain in software until a new rule is installed.

## Verification

`tests/vxlan/run.sh` executes the production format/pool code with host adapters, AddressSanitizer and UndefinedBehaviorSanitizer. Fixtures cover MAC/IP/UDP/VNI byte order, IPv4 FOE action/index encoding, invalid inputs, ordered bank writes, sharing, exhaustion and uncertain-completion quarantine. They do not model the silicon.

After committing and pushing locally, fast-forward the CCS checkout from the fork. Run `bash checkout/ccs/check-vxlan.sh` on CCS. It serializes with the normal build, validates the tracked patch against copies of the two prepared driver files, applies only that delta and the overlay headers, then invokes the existing toolchain through Compose for `drivers/net/ethernet/airoha/` with all available cores. It preserves toolchain, Kbuild objects, download/ccache and kernel preparation stamps. Logs, resolved configs, image ID and object hashes are recorded under `output/<revision>.vxlan-<UTC>/`. This check produces driver objects, not a flashable firmware. The final matching image/modules must still use the normal CCS build entry point.

Hardware acceptance must correlate FE table readback, FOE state, captures on both underlay/overlay sides and bypassed CPU traffic. Test two VNIs with identical inner tuples, neighbour replacement, route/FDB movement, interface deletion, slot exhaustion, ECN/DF/MTU boundaries and software fallback. Do not enable decapsulation or label this implementation production-ready before those gates pass. Any subsequent lab upgrade must follow the existing topology and settings-preserving backup/sysupgrade constraints.

## Verified development build

The host regression suite passed with sanitizers. CCS compiled the Airoha directory on Linux 6.18.60 with GCC 14.4.0, 8 available CPUs and no CPU quota. Run `650c34b6a57d.vxlan-20261202T065429Z` exited 0 and rebuilt only `airoha_ppe.o` plus its archive. All four overlay headers passed checkpatch with zero errors/warnings. Later source changes require a new run; these checks establish compile/format correctness only.

## Lab image and settings-preserving validation

Run the normal CCS entry with `VXLAN_LAB_TEST=1 bash /data/app/ponwrt-zn504-hg5585f/checkout/ccs/run.sh` to merge the optional VXLAN fragment after the Actions baseline. This also generates a CT-only `chosen/bootargs-append` property in the build workspace, preserving the bootloader arguments and existing `ubi.fm_autoconvert=1` while adding `airoha_eth.vxlan_encap=1`. The canonical DTS and U-Boot environment are not edited. An ordinary run regenerates the stock workspace DTS from Git.

The requested endpoint pair is PonWrt WAN `192.168.199.100` and the development host `192.168.8.20`, routed through RouterOS. Use VNI 237 with an isolated benchmark subnet such as `198.18.237.0/30`. Test traffic starts at `.44` on its `192.168.99.0/24` NIC via `192.168.99.1`; traffic between the VXLAN endpoints alone is a CPU termination test and cannot prove forwarding offload. Changes to routes, firewall and VXLAN links must be scoped to the test and reverted after capturing results. Verify original configuration hashes after the settings-preserving flash and before introducing these temporary test changes.

## DSA ingress correction

The ingress snapshot now stores the logical user ifindex, Airoha conduit ifindex and DSA port selector separately. For a DSA interface it verifies switch index 0, the MTK tag protocol, the conduit’s GDM ownership and the reverse user-port mapping. LAG, stacked switches, VLAN ingress and ambiguous port metadata remain unsupported.

At QDMA learning the packet has already had its MTK tag removed by the FE. The descriptor supplies `METADATA_HW_PORT_MUX`, while `skb->protocol` is still `ETH_P_XDSA`. The matcher checks that metadata is the exact object owned by the current GDM for that port, validates the original Ethernet protocol, and parses the IPv4 header at the existing data pointer without changing the skb. It rejects a different conduit/port, foreign or absent metadata, VLAN, fragments, options and malformed/truncated headers. Direct physical ingress retains the regular IPv4 path.

Read `/sys/kernel/debug/ppe/vxlan` for admission, ingress, route, template, RX and hardware-error counters. Template counts establish programming attempts/success at that stage, not end-to-end hardware forwarding. Firmware validation still requires corresponding FOE state and captures.

## Learning across the current lab NAT

The lab underlay rewrites host `192.168.8.20` to `192.168.199.1` on some incoming VXLAN flows. Learning that observed address is normal Linux VXLAN behavior, not an NPU-written FDB entry. With the previous `55000 → 4789` profile the learned unicast return used a different UDP tuple and failed. Use fixed **4789 → 4789** on both endpoints (`srcport 4789 4790`, a half-open range) for this lab's stateful NAT mapping. Keepalive/conntrack expiry and peer initiation order still matter; general routed VXLAN should use a NAT-exempt underlay. Do not suppress learning globally or pin an untranslated static peer MAC: a permanent FDB with a conflicting observed source can cause Linux to reject received frames.

The learning fallback test must retain `learning` for the entire measurement and show no new tunnel templates or matching tunnel BIND. A conntrack `[HW_OFFLOAD]` flag alone cannot establish VXLAN offload: one direction or another backend can set it. For static hardware tests, switch to `nolearning` and remove only the exact dynamic entry created on the temporary test interface; leaving its stale `remote_ifindex` can correctly fail admission.

## Neighbour updates during sustained traffic

The independent extension now snapshots the outer IPv4 neighbour's device, address and MAC. Unrelated neighbours and NUD refreshes that retain the programmed MAC do not remove live bindings. Actual dependency MAC changes, invalid/dead neighbours and redirects still invalidate synchronously. Every relevant-family notification advances the admission epoch, including when no flow is attached, to reject snapshots racing attach.

Before admission, the translated inner route is resolved again and its live neighbour is compared with the Ethernet action supplied by netfilter. This catches an action generated before an earlier neighbour event. IPv4 routes using IPv6 next hops are rejected on both the inner and outer side until IPv6 dependency tracking is implemented. Inner-neighbour changes on the VXLAN output device remain conservative; FIB, FDB and netdevice invalidation also remain conservative.

Debugfs adds `neigh_events` and `neigh_flushes`. Compare the actual test FOE/slot over time, rather than inferring sustained hardware forwarding from a connection's aggregate rate.

The inner revalidation currently uses an output route lookup constrained to the VXLAN device. Source routing based on the original ingress interface (`ip rule iif`) is outside the tested lab scope; it needs a forward-route-equivalent snapshot before production use.

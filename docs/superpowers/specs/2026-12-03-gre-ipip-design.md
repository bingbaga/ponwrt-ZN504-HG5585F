# GRE/IPIP PPE offload extension

The user requests GRE/IPIP parity with the existing VXLAN and NAT work. Retain independent overlay/992 patches, local commit/push -> CCS cached builds, settings-preserving CT firmware tests. This continuation authorizes implementation without another approval round.

Reuse the proven reserved CPU/PPE domain for Linux-decapsulated IPv4 UDP SNAT replies. Bind actual flowtable, CT, tunnel netdev reference, protocol kind, local/remote addresses, underlay link and GRE keys, plus epoch. Reject metadata/collect_md, wildcard endpoints, GRE checksum/sequence extensions, IPv6/FOU/GUE, unsupported payloads and bridge tunnels. Construct an owned Ethernet shim for L3 tunnel skb copies only; do not read a nonexistent Ethernet header. Preserve original software delivery until exact owned UNB/BIND readback succeeds. Keep VXLAN behavior and physical isolation unchanged.

Approaches: use the reserved-domain return implementation for proven hardware NAT; separately recover GRE/IPIP native encapsulation formats. Reusing the VXLAN hardware template constant for another protocol is rejected because its header/checksum semantics are unproven. Existing ordinary PPE NAT is already implemented upstream; verify it rather than introducing a competing NAT engine.

Native GRE/IPIP encapsulation and hardware decapsulation require shipped-artifact evidence and bounded packet tests. Current REA tools are not exposed to this client; available saved exports establish VXLAN packing only. Do not claim native GRE/IPIP offload from source compilation or from CPU decapsulation plus PPE return NAT.

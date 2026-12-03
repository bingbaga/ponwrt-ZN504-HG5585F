# Real VXLAN return integration

The user authorized implementing real return traffic, flow/conntrack/VNI lifecycle binding, software fallback, independent overlays/992, CCS builds and settings-preserving99.1 tests. Use the proven exclusive second PPE table and Linux VXLAN decapsulation; action7 remains disabled. No additional permission round is needed for these already selected constraints.

## Approach

Use a private bounded driver flow cache. Learn a candidate only at IPv4 POST_ROUTING after ordinary filter/NAT processing, in the reply direction of a confirmed, seen-reply, default-zone IPv4 UDP SNAT conntrack which is already owned by a kernel software flowtable (`IPS_OFFLOAD`). Hold that conntrack reference and both netdev references. The cache is jointly keyed by conntrack identity, ingress VXLAN device identity, VNI, exact reply tuple, and invalidation epoch. `flow_offload_teardown()` clears IPS_OFFLOAD; each packet checks that flag, conntrack DYING/expiry and device/VNI identity. This avoids depending on opaque TC cookies and avoids taking over the global conntrack notifier used by nfnetlink.

A device-specific NETDEV ingress hook runs after Linux VXLAN decapsulation, before the software flowtable. Unsupported traffic and inactive/invalid leases return NF_ACCEPT. One static IPv4 nolearning VTEP is admitted per reserved domain; concurrent other devices/VNIs remain software. First learnable packets are copied to PPE1 while the original continues in software. Only a real second-table UNB tuple matching a pending owned candidate can create BIND. The cloned miss is consumed at the existing private DMA hook. Once BIND readback matches, successful copied QDMA submission consumes the original; BUSY/allocation failure leaves it for software. Nonzero UDP checksums must be validated end to end.

Candidates resolve the current translated route, neighbour and native DSA/LAN egress before using the existing FOE builder. Flow removal, IPS_OFFLOAD clearing, conntrack death, idle expiry, VXLAN/VNI/device/route/neighbour changes invalidate the owned hardware entry. A periodic worker sweeps references; synchronous notifier invalidation closes admission before clearing BIND. Never release reservation or force-clear retained98K references. No all-DMA quarantine is enabled/released during real traffic.

## Alternatives

Tuple-only caches lose tenant/conntrack identity and are rejected. Directly accepting VXLAN TC ingress rules would require VXLAN flow-block plumbing and couple the independent extension to more upstream paths. A kernel-flowtable ownership flag plus a conntrack reference and post-policy admission provides a narrower additive first implementation; it does not claim to hold a `struct flow_offload` reference. Per-packet flowtable ownership checks and teardown negative tests are mandatory. IPv6, TCP state/window tracking, nondefault conntrack zones, GSO, fragments, options, nonzero marks, VLAN/bridge VXLAN and multiple hardware VTEPs remain software in this version.

## Acceptance

Observe real policy-approved tuples before enabling TX. Then show actual .44 UDP replies arrive with correct IP/port/checksum, a matching PPE1 reverse NAT BIND and driver submissions, while Linux still decapsulates. Test no-reservation/observe mode, TCP and fragments, wrong VNI/other device, flowtable deletion, conntrack deletion and recreation, neighbour change and VXLAN deletion/recreation. Verify software forwarding during invalidation. Use bounded traffic and reboot recovery, new offdevice backups for each flash, CT/Web/GPY211C/ABI validation and unchanged30configuration hashes. End with a usable settings-preserving image and truthful support limits.

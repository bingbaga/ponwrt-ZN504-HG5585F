# Bounded CPU/PPE reinjection experiment

The user selected CPU validation plus PPE forwarding, conditional on packet
isolation. This experiment measures the missing CPU miss/learning behavior;
it does not install a production decapsulation rule.

Keep the implementation in new private overlays and independent992 hooks.
The only writable entry is root/CAP_NET_ADMIN lab debugfs, present only with
the existing boot-only decap-probe flag. Accept a GDM owner ifindex and PPE
index0/1, not arbitrary packet bytes, descriptors or register addresses.
Generate six fixed IPv4/UDP Ethernet fixtures: two each untagged/VID226/VID227,
same inner tuple198.18.238.2:41011→198.18.238.1:41012 and per-fixture payload.
Use real owner MAC, fixed source MAC, valid IPv4/UDP lengths and IPv4 checksum.

First hold flow_offload_mutex and RTNL, require initialized AN7581, no NPU
attached and no active WED, no shadow flow, no BIND anywhere, no previous
quarantine. The DUT-local harness must first close GDM3/4 (HG5585F CT WAN
lan1 is GDM4) and detach active wireless offload; reboot restores runtime. Validate the owner belongs to this eth, is non-PON and running.
Snapshot/read back all default CPU words and require every nibble be CDM0/5;
require selected PPE enabled and SEARCH_MISS=3. These values describe the
current configuration, not a claim about miss semantics.

Independently contain physical output: clear all four GDM TXCHN_EN bitmaps,
read back zero, latch all raw QDMA RX quarantine and prevent further automatic
rule installation. Do not inject on any failed readback. Keep the gate and
quarantine until reboot even after failure; no speculative online drain.
This intentionally interrupts normal receive and physical transmit during the
short trial. A DUT-local harness must export results and reboot with independent
timeout. Every firmware flash retains settings and has off-device backup.

Reuse QDMA mapping, queue lock, completion and BQL through a private lab
parameter to the existing TX common helper; ordinary/PON calls passNULL.
Only the fixed kernel fixture wrapper can select FPORT4/8. It records submitted
versus driver error/BUSY, owns/free skb exactly once, and never treats ordinary
NETDEV_TX_OK error return as submission. RTNL keeps owner/QDMA stable through
this finite synchronous batch; no background sender survives teardown.

Record raw DMA, descriptor, fixture identity, TX msgs, gate readback and all80B
of matching learned UNB entries. Initial trial never writes a BIND. Comparison
covers actual key/type/table domain, not hash alone. Subsequent physical ingress
fixtures can be observed in the same quarantine before forced reboot. A later
CPU-output BIND discrimination experiment requires separate ownership/readback
and teardown implementation after this initial measurement, not an implicit
extension of the first trial.

Unknowns: TX channel gate behavior outside native GDM1/2 must be verified;
no active WED/NPU/owned BIND may supply another physical path. Failure to meet
these conditions means refusal. Absence of capture proves neither submission
nor containment. Do not enable automatic VXLAN ingress offload from this test.

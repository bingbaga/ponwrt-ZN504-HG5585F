# Fixed GRE hardware encapsulation trial

Continue the user-approved native GRE implementation. Reuse the reserved PPE1,
all-DMA quarantine and fixed nat_lan probe, without generic automatic admission.

1. Extend fixed probe policy with a GRE LAN mode requiring all existing gates.
   Add RED/GREEN tests for only the fixed SNAT tuple, zero optional flags and
   no caller-controlled template or destination. Retain old CPU/DNAT probes.
2. After six owned UNB records and exact readback, resolve the LAN neighbour
   and DSA output, allocate one private template slot using the recovered L3
   GRE encoder, and bind fixed action6 with source10.30.0.2. Open only GDM1 TX,
   submit two fixed CPU frames, invalidate/readback FOE before releasing the
   template, and close TX. Errors stop PPE or poison the template slot.
3. Host suite, independent review, exact CCS narrow/full probe build. Export
   fresh backup, verify CT/SHA/sysupgrade-T, flash retaining all settings.
4. Capture at .44 and compare inner/outer GRE fields, TTL/checksums/SNAT and
   physical same-key negatives. Preserve actual failure evidence. Reboot to
   release quarantine and restore a usable normal image with settings intact.

IPIP and keyed GRE are outside this first native probe; their software paths
remain intact. Success proves this fixed hardware action, not production or
physical-ingress automatic GRE flow admission.

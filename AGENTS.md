# PonWrt test network

- Before any PonWrt device access, flashing, network change, or performance
  test, read [the lab topology](docs/ponwrt-lab-network.md). Verify the target
  address, traffic source, and first hop for the current session.
- The test device is PonWrt at `192.168.99.1` on its LAN.
  `ponclient` at `192.168.8.44` is the dual-NIC test client and jump host.
  Use its management address for access, and verify that its test traffic
  goes through PonWrt. The RouterOS-facing PonWrt WAN is `192.168.199.100`.
- Management reachability from the development host does not establish a
  test through PonWrt. Confirm the actual route from the traffic generator
  before interpreting throughput, NAT, Wi-Fi, or offload results.
- Every firmware upgrade on the test device must retain its configuration.
  Verify the target board, the image checksum, and compatibility with
  `sysupgrade -T`. Export a configuration backup off the device before
  flashing. In LuCI, leave **Keep settings** selected. From the CLI, use
  `sysupgrade <image>` with its default settings-preserving behavior and
  omit `-n`. Stop if the image requires a clean install, and verify the
  intended configuration after reboot.

# CCS firmware builds

- Generate `.config` using the Actions workflow's merge of
  `configs/an7581.config` and `configs/release.config`, followed by its kernel
  BTF, KPROBES, and BPF_EVENTS settings. Apply the CT-only device selection,
  Honk exclusion, and persistent ccache overrides after that merge. Verify
  the resolved selection and firmware manifest include the Web server and
  LuCI administration modules. Review optional packages against the requested
  build scope before removing them.
- Follow the configuration order in `.github/workflows/build-zn504.yml`:
  run `./scripts/kconfig.pl + configs/an7581.config configs/release.config`,
  apply the requested device/package and kernel settings, then run
  `make defconfig`. Building from `release.config` alone previously omitted
  uhttpd and the LuCI status, network, and system modules. Check both the
  resolved configuration and installed files in the image root filesystem.
- For the CT-only multi-profile build, retain
  `CONFIG_TARGET_MULTI_PROFILE=y` and `CONFIG_TARGET_PER_DEVICE_ROOTFS=y`,
  and select only
  `CONFIG_TARGET_DEVICE_airoha_an7581_DEVICE_fiberhome_hg5585f-ct=y`.
  When clearing other device selections, match the explicit
  `airoha_an7581_DEVICE_` prefix. A broader device-name expression previously
  deleted `CONFIG_TARGET_PER_DEVICE_ROOTFS`, causing CT profile packages to
  be built but omitted from the actual root filesystem.
- HG5585F CT requires `kmod-phy-maxlinear` and its dependencies for the
  GPY211C WAN PHY. Before publishing or flashing, check the CT manifest
  and its device-specific root filesystem for
  `/lib/modules/<kernel-version>/mxl-gpy.ko` and the
  `/etc/modules.d/18-phy-maxlinear` autoload entry. A package entry in a
  manifest alone did not detect the previous omission. After reboot,
  confirm `lan1` binds the MaxLinear GPY211C driver, has carrier, and
  installs the configured default route. Verify traffic from the LAN
  client through PonWrt reaches the upstream gateway and an external host.
- Do not trust a cached per-device `.manifest` from an earlier build. Derive
  the delivered manifest from the selected CT rootfs APK database, verify its
  installed kernel ABI against `profiles.json`, and check the actual driver
  and Web files. The output collector must reject mismatched image hashes.
- Make source changes in the local checkout, verify them, commit the intended
  files, and push to the fork's `origin/master`. To incorporate upstream changes,
  fetch `wuziwei/ponwrt-ZN504-HG5585F` locally, integrate its `master`, and push
  the result to the fork before starting CCS. Use a fast-forward when possible.
- On CCS, run `bash /data/app/ponwrt-zn504-hg5585f/checkout/ccs/run.sh`. This
  fast-forwards the CCS checkout from the fork and starts the Compose build
  from that revision. The first setup clones the fork into `checkout`. A
  rebuild after an upstream update uses the same command. Build results and
  logs are under `output/<revision>.<run>/`.
- Use the project's persistent Docker Compose workspace on CCS at
  `/data/app/ponwrt-zn504-hg5585f`. Keep the build path inside the container
  stable. Sync source from the CCS Git checkout into the existing `src` tree,
  preserving unchanged file timestamps and generated state. Serialize builds
  that write to the same workspace.
- Allow the build container to use all available CCS CPU cores and run the
  default firmware build in parallel. Verify the active make job count and
  container CPU quota before tuning a slow build.
- Keep `dl` and OpenWrt's `CONFIG_CCACHE_DIR` under
  `/data/tmp/ponwrt-zn504-hg5585f`. Enable `CONFIG_CCACHE` for iterative builds.
  Preserve `staging_dir`, `build_dir`, and their stamps across builds in
  `src`. This includes the host tools, cross-toolchain, package intermediates,
  and prepared Linux tree with its Kbuild objects and dependency files.
- Record the source revision, feed revisions, resolved `.config`, builder
  image ID, and build result for each firmware. Before reusing intermediates,
  check the target, compiler and libc, Linux version, kernel configuration,
  and patch state. Keep separate workspaces for incompatible build trees and
  reuse the download and compiler caches where applicable.
- For a kernel iteration, reuse the prepared Linux tree when the baseline is
  compatible. Apply the current source delta to that tree through the kernel
  patch workflow, then run the narrowest applicable Kbuild or OpenWrt target.
  Keep the equivalent patch tracked in the checkout and build the final image
  with matching kernel and modules. OpenWrt's kernel prepare stamp includes the
  patch inputs, so a patch-set change can recreate the tree. Keep ccache
  enabled for that case and let Kbuild rebuild dependents when required.
- For narrow checks use `ccs/check-vxlan.sh`, which invokes OpenWrt's own
  `KERNEL_MAKE` with the prepared tree's `SOURCE_DATE_EPOCH`, KCFLAGS and
  HOSTCFLAGS. Do not substitute a hand-written direct Kbuild command with
  different compiler spelling or flags; that previously invalidated unrelated
  kernel command files. Keep injected diagnostic make targets out of recursive
  Kbuild's MAKEFLAGS and pass the detected CPU count explicitly.
- Avoid `make clean`, `dirclean`, `distclean`, and deleting the kernel build
  directory during routine iteration. If a build step needs invalidation,
  limit it to the affected component and preserve the last successful firmware
  and manifest.
- The final CT configuration is generated by `scripts/merge-ct-config.sh`,
  after the Actions merge of `configs/an7581.config`, `configs/release.config`,
  and `target/linux/airoha/hg5585f-ct/research.config`. Keep
  `CONFIG_KERNEL_XDP_SOCKETS=y`, `CONFIG_KERNEL_BPF_EVENTS=y`,
  `CONFIG_KERNEL_CGROUP_BPF=y`, `CONFIG_KERNEL_DEBUG_INFO=y`,
  `CONFIG_KERNEL_DEBUG_INFO_BTF=y`, `CONFIG_PACKAGE_kmod-sched-bpf=y`, and
  `CONFIG_PACKAGE_kmod-xdp-sockets-diag=y` in the resolved CT config.
- CT builds include the tunnel and proxy package set requested for this project
  including GRE/GRE6, IPIP, VXLAN, WireGuard, VETH, TINC, XL2TP, EoIP, VXLAN
  and WireGuard LuCI protocols, WireGuard tools, nftables and iptables TPROXY.
  Keep the existing VXLAN, GRE, and IPIP patches and validation constraints.
- CT images exclude the DDNS LuCI page, rtp2httpd, and Tailscale packages.
  The default LuCI theme is Argon. Material3 remains installed as an optional
  theme. `luci-app-airoha-npu` is sourced from the pinned `airoha-status`
  repository and `supervisord` from the pinned `supervisor-go` repository.
  Record the source commit for each imported package in the build output.

# VXLAN decapsulation experiments

- Before changing VXLAN decapsulation admission or enabling CPU/PPE
  reinjection, read `docs/an7581-vxlan-decap-assessment.md`, especially the
  silicon isolation result in section9 and reinjection-domain findings in
  section10. Action7 stripping is measured; per-packet VNI isolation failed
  for the tested programming. Keep automatic decapsulation in software until
  a different matcher or trusted reinjection domain passes negative tests.
- A template VNI, virtual-interface VLAN, skb magic, QDMA channel, output
  ACTDP, or static API table-placement argument does not independently prove
  hardware ingress authorization. Compare actual learned keys/table domains
  and same-tuple/different-VNI plus physical-ingress negative cases.
- Collect `vxlan_domains` before/after actual LAN traffic when available.
  It is read-only configuration evidence, not an atomic hardware snapshot
  or permission to arm a probe. All-DMA quarantine blocks CPU RX only; it
  does not contain a PPE path that can output directly to physical ports.
- Section 11 records the bounded CPU/PPE reinjection result. CPU injection to
  zero-based PPE1 selected its second table while GDM1/LAN traffic selected
  zero-based PPE0. In register names, hardware PPE1 is zero-based PPE0 and
  hardware PPE2 is zero-based PPE1. GDM2 currently selects hardware PPE2, and
  GDM3/GDM4 can switch to it in dynamic WAN/QoS mode. Do not treat the second
  table, VID e2/e3, QDMA channel, or RX descriptor source bits as a
  CPU-exclusive authorization domain. Do not add a CPU-output BIND path until
  a new matcher or physical-ingress negative tests covering those modes
  establish a trusted domain.
- A one-time `airoha_wed_is_active()` read cannot exclude concurrent WED
  attachment. Reinjection admission must latch the WED attach block under
  WED's own `hw_lock`, and assignment must check that block under the same
  lock. Keep it latched until reboot; validate runtime reattachment refusal
  before relying on it for another hardware trial.
- Section 12 verifies WED reattachment refusal and default GDM4/WAN versus
  CPU table selection. HTB offload mode returned Resource busy and was never
  entered; GDM2/PON physical ingress was not covered. Treat these as missing
  isolation coverage, not passing negative tests. Return-path BIND remains
  disabled until table reservation and all physical retargeting paths are
  controlled and validated.
- With upstream SMAC patch996 present, `ccs/check-vxlan.sh` normalizes only the
  known overlapping prepare-call argument in staging copies, restores
  `rule->is_bridge` before syncing, and rejects unexpected contexts. Keep that
  upstream behavior and exact patch checks when iterating the private992.
- Section13 records the resolved dynamic WAN ownership conflict and explicit
  reservation controls. An inactive PON can be parked only with adminDOWN,
  no carrier, no port users and no TX QoS; keep reopening blocked until reboot.
  Dynamic GDM4 HTB was measured selecting the same second-table index as CPU
  injection. Never use an unreserved second table for return authorization.
- WED fencing does not fence mt7915's independent 98K NPU RX transport.
  Reservation must exclude all external PPE consumers under the same flow
  mutex used to publish the reservation. Published98K transport references
  survive unload because DMA drain is unproven; never force-clear the count.
  Decap-probe images must cold-boot with NPU RX disabled, and reject runtime
  reattachment even if explicitly requested. Ordinary images retain NPU RX.
- Reservation must remain latched and block automatic BIND across `stop` and
  errors. A CPU-output-only discrimination probe may run only after physical
  forwarding readback, PON/QoS/WED/NPU reentry refusal and actual ingress
  negatives pass. Keep all physical TX closed during the probe, bound its
  lifetime, invalidate/read back the entry, and reboot to release quarantine.
  The fixed `nat_lan` successor may open only GDM1 TX after exact CPU-only
  BIND discrimination passes, with the other physical TX gates closed, a
  resolved LAN neighbour/DSA port and confirmed rule cleanup before reboot.
  A successful CPU-output probe alone does not authorize production LAN
  output, overlapping VXLAN tenants or generic return NAT rules.

- Real Linux VXLAN return integration is an opt-in experiment described in
  assessment section14. Keep ordinary boot probe-off and retain CPU VXLAN
  decapsulation. First admission supports one static nolearning IPv4 VTEP,
  default-zone confirmed UDP SNAT replies and a real live NFT flowtable at
  ingress priority0; IPS_OFFLOAD alone is insufficient. Preserve per-packet
  flow/CT/device/VNI/epoch checks and software fallback.
- A learning mirror can span1024-byte RX descriptors. Only discarded mirror
  headers may use the pending validated original length; real skb validation
  must still check full length and UDP checksum. Require exact pending lease
  and hardware UNB key before BIND, and never retry multiple outstanding
  learning copies. Retire related forward encapsulation on return teardown.
- Conntrack deletion tests have shown transient packet loss during asynchronous
  cleanup; do not claim lossless lifecycle transitions or general production
  readiness. Keep physical isolation and unsupported-profile negatives in the
  acceptance record, and distinguish bounded tests from long-term stability.


# GRE/IPIP return NAT experiments

- Read docs/an7581-gre-ipip-offload.md before enabling GRE/IPIP PPE return
  submission. It shares the same exclusive reserved domain and cold NPU RX
  prohibition as VXLAN; ordinary boot keeps this return path disabled.
- Match tunnel kind, static endpoints, underlay link, GRE input/output keys
  and key-presence bits, netdev/CT references and epoch. A GRE/IPIP skb is L3;
  only its owned copy may receive a synthesized Ethernet shim. Retain full
  original length/checksum validation and physical-ingress BIND refusal.
- Linux default IPIP protocol0 is admitted only with per-packet IPv4/UDP
  validation. Non-IPv4 payloads and unsupported flags stay in software.
  Ordinary PPE NAT already uses the native flowtable driver; verify actual
  forward/reverse BIND and address/port rewrites rather than adding another
  NAT engine or treating OFFLOAD alone as hardware-hit evidence.
- GRE/IPIP native encapsulation and hardware decapsulation remain
  unimplemented. Never reuse the VXLAN template control word by assumption.
  Recover the exact native format through CCS REA and pass bounded packet
  tests before enabling it; CPU decapsulation plus PPE return NAT must be
  reported with its remaining CPU work explicit.


# Native GRE probe

- Read docs/an7581-gre-ipip-native-assessment.md before programming native
  GRE templates. Only boot-probe gre_lan may currently program the recovered
  plain L3 GRE format. It retains the fixed tuple/SNAT, exclusive second table,
  all-DMA quarantine and GDM1-only bounded TX controls of nat_lan.
- Read back all five template banks before BIND. Close TX and invalidate/read
  the FOE before releasing the slot; read back the cleared template. Uncertain
  entry/template cleanup must stop PPE or poison the slot, never recycle it.
- Fixed CPU frames have proven GRE protocol47/flags0/IPv4 payload plus SNAT;
  physical LAN/WAN same-tuple negatives passed. This does not enable general
  native GRE admission, optional GRE fields or IPIP template programming.
  Ordinary firmware remains probe-off, and every recovery flash retains settings.

# LuCI Airoha status page

- `luci-app-airoha-npu` must use the pinned upstream `airoha-status` source as a complete package baseline. Do not layer the previous local status-page patch set onto it.
- Keep the upstream `status.js` and `luci.airoha_npu` files byte-identical to the pinned source commit. Verify both files with SHA-256 before every build.
- The page must retain LuCI module declarations (`'require view'`, `'require poll'`, `'require rpc'`, and `'require ui'`). Never use a standalone browser script that assumes a global `rpc` object. Run `node --check` on the source and on the installed image copy before flashing.
- If a status-page change is needed, update the pinned source snapshot or create a source-derived patch against that exact snapshot. Do not reintroduce the removed mixed-baseline patches.
- The pinned upstream ACL must include the upstream read methods `getStatus`, `getPpeEntries`, `getTokenInfo`, and `getFrameEngine`. Do not remove `getTokenInfo` from `root/usr/share/rpcd/acl.d/luci-app-airoha-npu.json`, and verify the installed ACL before flashing. An `Access denied` response from `luci.airoha_npu/getTokenInfo` means the ACL and page are mixed-baseline and the build must stop.

# 98K MT7916 NPU firmware provenance

- HG5585F CT must use the vendor/original MT7916 98K RV32 firmware from the pinned source snapshot. The original file is 98,260 bytes with SHA-256 `d74aa2f81214fda24725529a6000bb05c22c2da6f40dfd63f0c20ef067db08af`.
- Do not apply `tdma_length_guard`, `pipeline_order`, TDMA enqueue-lock, trampoline, or any other private binary rewrite in the normal CT build. The final image must contain the original SHA and size. These scripts and config symbols are excluded from the normal package.
- A firmware SHA of `70169b2f4ef266bf74ce546bf8daafd3b7fced198cfdab70ca8f6ab4d6d0189b` and size 258,208 identifies the private patched image and must fail provenance validation for an original-firmware build.
- Before flashing, compare the selected package file, CT rootfs `/lib/firmware/airoha/en7581_MT7916_npu_rv32.bin`, and the device file. Record both firmware hashes. REA comparisons must upload both exact binaries through the CCS sample helper and preserve their sample paths and digests.

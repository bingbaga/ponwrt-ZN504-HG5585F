# CCS firmware builds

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
- Avoid `make clean`, `dirclean`, `distclean`, and deleting the kernel build
  directory during routine iteration. If a build step needs invalidation,
  limit it to the affected component and preserve the last successful firmware
  and manifest.

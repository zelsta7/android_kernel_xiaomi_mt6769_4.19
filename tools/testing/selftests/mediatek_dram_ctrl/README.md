# MediaTek DRAM controller host lifecycle tests

Run from the kernel root:

```sh
python3 tools/testing/selftests/mediatek_dram_ctrl/run.py \
  --output /tmp/opencode/mediatek-dram-ctrl-selftest --negative-controls
```

Requires Python 3, Clang with AddressSanitizer/UndefinedBehaviorSanitizer, and
POSIX threads. Generated files and small host executables stay in `--output`.
There is no kernel build, device access, vendor change, or frequency tuning.

The runner compiles **all production C** in `dram_ctrl.c`, replacing only its
include directives with host kernel-service shims. Production structs, globals,
functions, proc fops and conditional code are retained. Proc fops helper macros
are copied from the production `mtk_perfmgr_internal.h`.

Configurations:

- Active MT6768 defines: `MTK_K14_DRM_BOOST`, `MTK_QOS_SUPPORT`,
  `CONFIG_MACH_MT6768`, `CONFIG_MTK_DRAMC`; both DTS and fallback paths.
- Optional `CONFIG_MEDIATEK_DRAMC` LP5 callback path.
- VCORE fallback branch without MTK_QOS_SUPPORT.
- DTS-only branch without MTK_K14_DRM_BOOST.

Fault/ownership checks:

- NULL parent and driver registration errors; repeated init/exit.
- Synchronous probe/remove during driver registration/unregistration.
- Every DTS allocation and proc publication failure, including missing `ddr`.
- Every fallback proc publication failure, full unregister/unwind, and retry.
- Probe failure followed by fallback, matching driver-core registration semantics.
- Single-owner legacy proc directory, per-device QoS request, late/second probe,
  remove/rebind, and genpd release.
- Initialized QoS/default state at every publication; exact add/remove balance.
- Valid DTS indices use supplied performance states; invalid indices release to
  the existing default. Fallback preserves `-1..DDR_OPP_NUM-1` validation.
- Per-process DDR aggregation on both the DTS and fallback `ddr` nodes: the
  strongest active writer wins, one writer's `-1` release never clears
  another's OPP, dead writers are reaped on the next read/write, and client
  slot exhaustion returns `-EBUSY` with freed slots reusable. Simulated
  writer identities are host-only `pid`/`task_struct` doubles.
- Empty/missing OPP list releases without indexing or inventing OPPs.
- Proc rundown blocks cleanup while callbacks can still use owned state; a
  callback invoked during mock rundown remains valid. A threaded exit and DFRC
  callback check the lock ordering and request lifetime.
- ASan/UBSan and deliberate regression controls (ignored fallback failure,
  leaked device request, uninitialized fallback request).

The host `DDR_OPP_NUM` and supplied DTS states are test boundary fixtures, **not
device OPP tables**. QoS add/remove APIs are void in this kernel, so the shim
detects duplicate adds/inactive updates/removes rather than fabricating a QoS
allocation-error return. Proc/allocator/registration failures are injected.
Proc rundown is a mock of this tree's `proc_remove` → `remove_proc_subtree` →
`proc_entry_rundown` contract, not an execution of the kernel VFS. No boot,
hardware DVFS, real procfs concurrency, or thermal/battery behavior is proven.

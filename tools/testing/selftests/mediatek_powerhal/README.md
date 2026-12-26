# MediaTek powerhal CPU-control host regression

Standalone Linux host tests for
`drivers/misc/mediatek/performance/powerhal_cpu_ctrl/powerhal_cpu_ctrl.c`.
No root, device access, kernel configuration, cross compiler or kernel build is
required. Dependencies: Bash, Python 3, a GNU C11 host compiler, pthreads, and
working AddressSanitizer/UndefinedBehaviorSanitizer runtimes (including leak
detection). ThreadSanitizer is optional. Nothing is wired into the global
selftests build or installed on a device.

## Run

From the repository root:

```sh
make -C tools/testing/selftests/mediatek_powerhal
# Optional race detection; explicit capability skips are reported:
make -C tools/testing/selftests/mediatek_powerhal tsan
# Preserve generated sources, executables, logs and source hashes:
bash tools/testing/selftests/mediatek_powerhal/run.sh --keep --tsan
```

The runner works from any current directory and in checkout paths containing
spaces. `HOSTCC` selects a host compiler executable (default `cc`, not the target
kernel's `CC`); `TMPDIR` selects the temporary parent and is preserved if set.
Otherwise an existing `/tmp/opencode` is preferred, falling back to `/tmp`.
All output goes into a new `mktemp` directory outside the checkout. The extractor
resolves the output path, rejects locations inside the checkout (including
symlink aliases), and refuses to overwrite any existing generated include or
hash manifest. An existing empty output directory is allowed. Successful runs
remove it unless `--keep` is used; failures always retain it and print its path.
`results.txt` contains compiler/host information, an independent SHA-256 for each
production input and test source, and the test output. `source-sha256.txt` is
also available separately, with paths relative to the repository root. No
generated `.inc`, binary or result file is committed.

Required ASan/UBSan compilation, runtime, assertion, leak or sanitizer failures
exit nonzero (UBSan recovery is disabled). `--tsan` runs a separate compiler and
runtime capability probe: unsupported TSan produces a clearly labelled **SKIP**
and does not invalidate a passing required suite. Recognized TSan address-space
startup failures are also capability skips, not passes. Any other TSan harness
failure exits nonzero. Without `--tsan`, its omission is explicitly reported.
The script neither retries failures nor changes ASLR/system settings.

## What is tested

`extract.py` locates the repository relative to itself. It copies the complete
current driver, removing **only include directives**, and copies these four
functions unchanged from `kernel/power/qos.c`:

* `freq_qos_apply`
* `freq_qos_add_request`
* `freq_qos_update_request`
* `freq_qos_remove_request`

Generated includes live only in temporary output. Source hashes describe the
exact bytes read for extraction, not copies of production logic checked in as
fixtures. Extraction or compilation errors fail the test, rather than silently
falling back to old code.

The harness checks:

* Contiguous, interleaved and unmapped CPU/policy layouts; full ten-policy
  capacity and rejection above capacity; sorted tables with invalid entries.
* Every two-policy table-allocation and QoS-add failure; missing/empty tables,
  no policies, both absent vendor-alias parents, and all four mandatory proc
  publication failures (including both policy-pair aliases). Recursive proc
  teardown models a final in-flight legacy write/alias read, and request removal
  asserts that no driver proc node remains. Requests, tables, cached state and
  references fully unwind even after callbacks modify state during teardown.
* Native QoS add returning **1** for min installation still installs max.
* Native little-cluster `2000000` upper clamping, signed min/max releases and
  integer extremes; legacy shared-policy core mirrors and zero release.
* Each pair-update failure position and both decreasing-interval legacy
  failures restore earlier request values without publishing partial readback.
* External thermal max and min boost remain independent through own writes,
  release and external request removal.
* Per-process request aggregation: two writers' floors take the higher minimum
  and stricter maximum, one process's release never clears another's limits,
  a cap wins over another writer's conflicting floor, and a dead writer's
  request is reaped on the next read or write. Client-slot exhaustion returns
  `-EBUSY` and a freed slot is reusable.
* Malformed, overflow, embedded-NUL, oversized, extra/missing-token and inverted
  inputs; 50,000 deterministic random byte inputs sent to both write interfaces.
* Four independent simulated processes perform 40,000 mixed native/legacy
  writes with locked readbacks, followed by request/policy/core-mirror and PID
  reference consistency checks.

## Scope and limitations

This is a **userspace extraction harness**, not a target kernel build or runtime
test. `harness.c` explicitly supplies host-only kernel API doubles: allocations
and faults, topology/reference accounting, proc publication, simplified string
and frequency-table helpers, pthread-backed mutexes, simulated process/PID
identities, and a simplified plist/aggregate backend. There are no stubs in
production sources. Fault
injection models an update failing before mutation and a working rollback;
native QoS entry points themselves are the extracted real implementations.
The proc mock has distinct parent/child identities and recursive removal; it
models callback ordering but does not implement real procfs locking or VFS
active-operation accounting. The driver's two vendor aliases are now required,
not best-effort substitutes for its distinct legacy `cpu min max` protocol.

The doubles intentionally implement only the paths and inputs under test;
kernel list internals, actual procfs/user-copy faults, scheduler/notifier
execution, kernel locking/lockdep, policy destruction/late enrollment/hotplug,
and hardware frequency application are **not** validated. The concurrent test
checks this driver's mutex and state coherence, not cross-policy hardware
atomicity. Target object/integrated kernel compilation and device testing remain
separate requirements. A pass makes no claim about hardware performance,
smoothness, power or thermal behavior.

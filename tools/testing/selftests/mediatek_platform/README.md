# Platform host regressions

Run from the kernel root (outputs must be isolated):

```
python3 tools/testing/selftests/mediatek_platform/run.py \
  --output /tmp/opencode/eternal-platform-fixes-20261222/integration/asan-final \
  --negative-controls
python3 tools/testing/selftests/mediatek_platform/run.py \
  --output /tmp/opencode/eternal-platform-fixes-20261222/integration/tsan-final \
  --cc gcc --sanitize thread
```

The runner extracts current production C, rather than reimplementing its
algorithm. Host shims provide allocation, locks, policy/QoS calls and mailbox
events. ASan/UBSan is the default. TSan requires a working host runtime.

Focused native-backend gate check (EXT and non-EXT):

```
python3 tools/testing/selftests/mediatek_platform/run.py --cmdq-only \
  --negative-controls \
  --output /tmp/opencode/eternal-platform-fixes-20261222/backend-gate/asan
```

The backend capability helper's actual production body is extracted, not a
stubbed true/false answer. Secure/bridge/unknown ops (including identical ops
contents at different addresses), missing channel/controller/ops and NULL
clients reject before allocation, packet mutation, finalize, send or queue.
Both NULL/non-NULL callbacks and forced allocation failure are checked. Native
fault/race cases and raw-async behavior remain covered. Removing the backend
gate must fail each of the two configuration tests. This rejects unsupported
threaded pairings; it does not repair or certify their raw backends.

Coverage:

- Actual non-EXT CMDQ async/threaded functions, queue callback/worker, VCU
  submission/negative cleanup block, and mailbox execution's allocation/empty
  early exits. Deferred, early and racing completion; error propagation;
  allocation/finalize/mailbox rejection; exactly one cleanup. Work executes
  immediately in the shim to expose use-after-queue mistakes. The hardware
  execution tail and the VCU codec/packet cleanup implementation are mocked.
- Actual selected PPM QoS init/remove/registration functions: each allocation
  and add-request failure, missing policy, complete rollback, retry, zero and
  positive QoS success, 16 concurrent duplicate registrations, 6+2 policy-owner
  CPU selection. Host policy references and active requests are counted.
- Actual CM parser/common dispatcher, plus each of the three real platform
  dispatch functions (and weak fallback): malformed inputs, NUL/overflow/index
  rejection, enable-gate semantics, explicit force/update and platform commands.
  Optional common feature arms not enabled by the host shim are not exercised.
- Source assertions for selected ownership/config/platform conditions.
- Actual selected CPU probe/remove, regulator-map, procfs and table-allocation
  functions combined with the actual PPM transaction/detach code: signed
  registration errors, missing policies, all QoS fault points, all 21 host
  procfs creation points, PM/CPUHP failure, cleanup-before-unregister and retry.
  The core unregister shim asserts zero PPM policy references rather than
  hanging. A no-procfs host variant is included.
- Actual selected hotplug initialization: CPUHP/platform/PM/kthread/wakeup/PPM
  failures, exact unwind/retry and the existing explicit DTS debug bypass.
  A no-PM host variant is included.
- Raw non-EXT async NULL/non-NULL callback behavior and error logging, plus
  actual EXT threaded submit/wait-worker code with a shimmed async backend.
  The raw API retains its legacy callback-plus-negative-error possibility;
  only the managed threaded wrapper has the normalized ownership contract.

Optional negative controls must fail: original pre-fix CMDQ queue callback,
removed PPM unwind, re-enabled CM missing-argument acceptance, and omitted CPU
PPM detach before unregister. Their expected
failures are retained under the isolated output, not interpreted as suite
failures. No kernel builds, devices, configuration changes or packages are used.

These are functional regression tests across host boundary shims, not a proof
of kernel memory ordering, hardware behavior, or all-source correctness. The
selected CPU and hotplug callers now handle PPM registration errors. The
documented, ownership-matching PPM detach drains synchronous callbacks under
the PPM mutex and releases its policy references before CPU unregister. Kernel
core/devres/hardware operations remain checked host boundaries, not emulation.

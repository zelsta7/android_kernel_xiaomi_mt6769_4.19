# MediaTek schedutil host regressions

Run from any working directory:

```sh
python3 /path/to/kernel/tools/testing/selftests/mediatek_schedutil/run.py
# Or:
make -C /path/to/kernel/tools/testing/selftests/mediatek_schedutil HOSTCC=clang
```

Requires Python 3 and a **native** GCC/Clang host compiler with pthreads and
AddressSanitizer/UndefinedBehaviorSanitizer runtimes. `HOSTCC` or `--cc` selects
the compiler; no absolute compiler path, vendor tree, generated kernel headers,
kernel configuration, device, or prior build is required. Sanitizers are always
enabled; unsupported compilers/runtimes fail instead of silently weakening tests.

The script locates the checkout relative to its own path. It extracts current
production helper bodies from schedutil, its nonlinear mapper, the core CPUFreq
resolver/sorted lookup, and the active MediaTek lookup/submission wrapper into
temporary headers. It compiles `native_test.c` and `pipeline_test.c` against
them. No generated files enter the
checkout. Temporary files are removed by default; to retain source evidence,
the extracted header, compile command/log and sanitizer log, use:

```sh
python3 tools/testing/selftests/mediatek_schedutil/run.py \
    --output /tmp/schedutil-host-evidence-NEW
```

The output directory must not already exist and must be outside the checkout.
The standalone Makefile deliberately does not modify shared selftest
infrastructure or claim support for installing these source-dependent tests.

## Coverage

- Policy/direction isolation, inherited base defaults, explicit override
  precedence after global writes, base/effective sysfs shows.
- Invalid unsigned inputs, UINT_MAX microseconds -> 4294967295000 nanoseconds,
  zero delays, numeric restoration without inventing an override-reset ABI.
- Directional rate boundaries, rejected-update cache restoration, ordinary
  same-frequency suppression, minimum-delay gating and remote rejection.
- Registration failures at allocation, kobject-add and either file-creation
  stage. A pthread store is held active across second-file failure (and normal
  unregister); the removal double drains it before production cleanup/reset.
  This executes production register/store/reset/free bodies, not source-only
  assertions or a replacement registration implementation.
- One-shot forced limits through both gates and same-OPP commit/submission;
  repeated notifications, atomic consume/commit handoff, ordinary rate limiting
  after release, and 30,000 notifier/consumer handshakes.
- Exhaustive sampled min/max/target combinations, non-OPP maxima/minima,
  ascending/descending/invalid/unordered table entries, no OPP intersection,
  and mismatched vendor tables. No legal OPP means no submission/accounting
  change; the notification is consumed, not a permanent forced-update loop.
- Production single/shared callback pipelines for linear/nonlinear mapping and
  SSPM/generic dispatch. The production deferred worker re-resolves stale
  queued requests under its existing work lock; empty intersections skip
  submission and changed resolution requests staged-accounting reconciliation.
  Generic target API doubles, target-only and
  target-index core resolution, exact final cache index, the real vendor binary
  lookup and submission-wrapper bodies are covered. The stable 16-OPP fixture
  checks no second vendor round-up and correct interval-bounded accounting.
- Pthread stress: independent extension up/down writers and readers; serialized
  base writes concurrently with overridden and inherited readers.
- Source-shape assertions with line-numbered evidence for callback/sysfs locks,
  shared base access annotations, pre-publication initialization, dynamic sysfs
  lockdep-key initialization, removal-before-free, kernfs callback draining and
  bounded shared resolved-OPP submission. These checks intentionally fail if
  the implementation changes and needs review.

## Test doubles and limits

### Selected MT6768 SSPM/nonlinear resolution cache

Only this selected configuration memoizes the bounded resolution candidate.
The key is raw mapped target, current min/max and policy table identity; it is
independent of next_freq and the raw-cache rollback used by direction gating.
Force and quiescent stop/start invalidate it. Bounds are read/keyed before
notification, and only a successful resolution with unchanged keys is retained.
Hits still run the core resolver on the exact OPP to refresh driver cache and
fail closed on contradiction. The generic worker/shared resolver is uncached.

This relies on the selected v2 driver's fixed-frequency table lifetime: table
construction/DOE edits precede governor publication, EEM changes voltages, not
frequency entries, and policy teardown stops hooks first. This is not a cache
contract for arbitrary drivers or live in-place frequency-table mutation.

The selected actual-C pipeline additionally counts accesses in the extracted
resolver's table iterator and vendor frequency getter. It checks 1,000 eligible
unchanged non-OPP-cap hooks and 1,000 unchanged uncapped hooks without a policy
table walk or new vendor reads; pre-notification min/max changes, a minimum
between OPPs, force/same-OPP, core contradiction, table pointer replacement/NULL,
actual stop/start bodies, policy isolation, and repeated rejected up/down
candidates followed by acceptance at the original direction boundary.
These are deterministic lookup counts, not battery or latency benchmarks.

`host_shim.h` supplies reduced policy/list/kobject layouts, pthread mutexes in
place of raw spinlocks, atomic builtins for READ_ONCE/WRITE_ONCE, a controllable
driver-eligibility predicate, and a model of the relevant unsigned decimal
parser contract. `lifecycle_shim.h` supplies fault-injectable kobject/sysfs
allocation, publication, removal/drain and release doubles. No actual kernfs
code runs. `pipeline_test.c` supplies utilization/clock/IRQ/driver doubles; the
generic deferred worker C body runs, but its workqueue/mutex/target APIs are
doubles, not kernel-executed. The real core resolver
and sorted L lookup bodies run; custom resolver callbacks and hardware action
are doubles. The real vendor search/wrapper bodies run against fixed tables,
while CPU DVFS object getters and CSRAM actuation are doubles.
Production helper bodies are extracted, not copied or
rewritten. Lists are fixed before threads start; a single base-writer thread
models serialization by the kernel governor attribute-set mutex.

ASan/UBSan and pthread stress do **not** constitute race detection, hardware
validation, scheduler/rq execution, sysfs/kernfs runtime/UAF testing, IRQ/preempt
testing, firmware actuation, or lockdep/KCSAN. Source ordering checks establish
the reviewed structure, not a general proof of all concurrency interleavings.
Actual callback-removal/hotplug/governor-switch behavior needs kernel testing.
Rate/default/clock/boost parameters are not retuned by this suite. The production
resolver uses the final exact OPP for generic driver caches and for SSPM vendor
validation. Unsupported/missing SSPM tables or contradictory driver resolution
fail closed (no new request), rather than inventing an out-of-interval OPP.
Concurrent policy limits still require kernel hotplug/governor/thermal tests;
this host suite does not make policy min/max into an atomic snapshot.

## HAL finding: do not conflate microseconds with active legacy nanoseconds

The reviewed protected lib64 HAL exports these unchanged-integer writers:

| Function | Address |
| --- | --- |
| set_down_throttle_us_policy0 | 0x37b78 |
| set_up_throttle_us_policy0 | 0x37bd0 |
| set_down_throttle_us_policy4 | 0x37c28 |
| set_up_throttle_us_policy4 | 0x37c80 |

They call `write_data_to_file` with the original integer and sugov_ext paths.
However, the reviewed HAL binary has no dynamic relocation/direct call/code-page
reference registering those exports and no corresponding PERF_RES_*_US resource
name strings in its constructor resource table. `command.csv` names alone do not
establish registration. The protected XML instead names legacy schedplus **NS**
controls. No numeric or `-1` release default for the US writers was established;
external dynamic callers remain unknown.

**These schedutil US changes therefore must not be claimed to repair active
legacy NS boosting.** The two units/interfaces are not automatically aliases.
No NS alias or speculative `-1` reset is tested or added. The host suite has no
dependency on that local vendor binary and does not claim to revalidate its
registration status on arbitrary systems.

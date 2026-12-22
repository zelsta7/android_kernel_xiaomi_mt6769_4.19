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
production helper bodies from `kernel/sched/cpufreq_schedutil.c` into a temporary
header and compiles `native_test.c` against it. No generated files enter the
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
- Directional rate boundaries, rejected-update cache restoration, same-frequency
  suppression, minimum-delay gating, limits/work bypass and remote rejection.
- Pthread stress: independent extension up/down writers and readers; serialized
  base writes concurrently with overridden and inherited readers.
- Source-shape assertions with line-numbered evidence for callback/sysfs locks,
  shared base access annotations, pre-publication initialization, dynamic sysfs
  lockdep-key initialization, removal-before-free, kernfs callback draining and
  retained shared resolved-OPP submission. These checks intentionally fail if
  the implementation changes and needs review.

## Test doubles and limits

`host_shim.h` supplies reduced policy/list/kobject layouts, pthread mutexes in
place of raw spinlocks, atomic builtins for READ_ONCE/WRITE_ONCE, a controllable
driver-eligibility predicate, and a model of the relevant unsigned decimal
parser contract. Production helper bodies are extracted, not copied or
rewritten. Lists are fixed before threads start; a single base-writer thread
models serialization by the kernel governor attribute-set mutex.

ASan/UBSan and pthread stress do **not** constitute race detection, hardware
validation, scheduler/rq execution, sysfs/kernfs runtime/UAF testing, IRQ/preempt
testing, firmware actuation, or lockdep/KCSAN. Source ordering checks establish
the reviewed structure, not a general proof of all concurrency interleavings.
Actual callback-removal/hotplug/governor-switch behavior needs kernel testing.
Rate/default/clock/boost parameters are not retuned by this suite.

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

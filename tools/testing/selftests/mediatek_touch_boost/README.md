# MediaTek touch boost host selftest

Run from any working directory, with Python 3 and a host Clang supporting
AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
python3 tools/testing/selftests/mediatek_touch_boost/run.py
# Or:
make -C tools/testing/selftests/mediatek_touch_boost run_tests
```

Paths above assume the repository root. The runner itself locates that root
relative to its own location, not the current working directory. `CC` or
`--cc` selects another host compiler command; both sanitizers remain mandatory.
No kernel configuration, generated kernel headers, target compiler, root
permissions, device, or full kernel build is required.
The configuration concurrency binary also requires host pthreads. For optional
TSan (a clearly labelled capability skip is allowed, never a silent pass):

```sh
python3 tools/testing/selftests/mediatek_touch_boost/run.py --cc cc --tsan
```

ASan/UBSan stay mandatory for both the event and configuration-thread binaries.
TSan runs a separate compiler/runtime probe before the threaded binary; a real
test failure is fatal. This is a host-mutex test, not kernel race detection.

To reproduce the pre-fix regression results (a nonzero exit is expected):

```sh
python3 tools/testing/selftests/mediatek_touch_boost/run.py \
    --baseline 76d00ef7fe950db3ae7086f7a1c2de42c9107b27
```

`--baseline REF` reads only that revision's driver with `git show`; the harness
always comes from the working tree. It is intended for compatible revisions of
this driver, not arbitrary upstream touch-boost implementations. The additional
initialization cleanup/stress tests are enabled when `tb_free_policies` is
present; all baseline-compatible regression tests still run. Driver refactors
may require updating those internal-symbol tests.

The runner generates a translation unit containing the native driver's C bodies
with only its include directives removed. `mock.h` replaces kernel APIs and
proc wrapper macros, and `tests.h` exercises the native functions directly.
`thread_tests.h` runs native configuration writers/combined readback with real
pthread mutexes and no synthetic input/workqueue concurrency. The complete
counted user buffer, including bytes following any NUL, is copied by the mock
just as by the production copy helper; it is not truncated with `strndup`.
Generated source and binaries live in an automatically removed temporary
directory, honoring `TMPDIR` when set. Otherwise the runner prefers an existing
`/tmp/opencode` directory, falling back to Python's normal temporary directory.
Nothing is built
or logged inside the source tree. SHA-256 source hashes, compiler selection and
test results go to stdout/stderr; redirect them to an external evidence directory
if a durable record is required. This standalone directory does not modify the
shared selftests target list.

## Coverage

- Default BTN_TOUCH down/up selection, input matching, handle/open failure
  unwind, disconnect cleanup, bounded boost and expiry.
- Duration-writer injection between deadline calculation and timer arming;
  queued work before force-stop or disable/re-enable; later legitimate reboost;
  stale timeout work in both queue orders.
  Additional hooks queue input during an executing boost and model
  `hrtimer_try_to_cancel == -1`, with a finishing callback/new touch in both
  queue orders after force-stop or a disable/re-enable batch.
- Descending OPP sorting, per-policy clamping, common `touch_opp`, cluster
  `-2` disable/`-1` restore, duration ns-to-ms conversion and bounds, malformed
  parser inputs and numeric overflow.
- Embedded and counted-terminal NUL rejection in all legacy scalar controls and
  usrtch commands; copy faults and oversized writes; failed batches with valid
  prefixes leave configuration, active requests/deadline and pending input
  unchanged. Valid ordered batches retain normalization, common/per-cluster
  override order, and disable/re-enable cancellation effects.
- Four pthreads execute 40,000 valid batches, 40,000 late-invalid batches,
  120,000 legacy writes and 20,000 combined readbacks. Readbacks assert complete
  common-OPP/activity/duration combinations, allowing an independent serialized
  legacy duration overwrite. Malformed batches never leak their prefixes.
- Compatibility-only `active_time` storage/display/range. **These assertions
  do not mean active_time works:** native semantics require an FSTB rendering
  activity lookback provider which this backend does not have. The test neither
  invents input debounce semantics nor hides that limitation.
- Allocation, QoS add, proc creation and input-registration fault injection;
  QoS add returns 0 and 1; missing/empty/excess policies; interleaved CPU masks;
  100,000 deterministic event/scheduling operations.

## Missing/empty policy-table rejection

An existing policy with no usable frequency table must fail initialization with
`-EINVAL`, rather than silently compacting later policies into its `cluster_opp`
index. Separate fixtures cover missing and empty first/second policy tables.
They verify balanced policy references, removal of all previously added QoS
requests, freed tables/workqueue, no proc creation, and no boost when input is
presented after failure. The second-policy cases explicitly exercise unwind of
an already installed first-policy request. Healthy-topology tests retain the
original policy/OPP mapping. No physical cluster-ID mapping is fabricated, and
these host fault injections do not claim that such incomplete topology normally
occurs on the target device.

## Limitations

The deterministic single-threaded event scheduler, clock, locks, QoS requests and
fault injection are mocks. **This is not an SMP race detector or a device
test.** It does not reproduce every kernel workqueue/hrtimer cancellation
interleaving, policy hotplug/lifetime, actual QoS notifier behavior or latency,
userspace fault handling, runtime CFI, frame pacing, thermals, power or CPU idle
behavior. Host sanitizers check the exercised C memory/undefined behavior;
they do not prove synchronization correctness or on-device smoothness. Target
compilation, kernel integration and device-runtime validation remain separate.
The separate threaded configuration suite checks host serialization only; it
does not make those deterministic event mocks into an SMP input/timer model.

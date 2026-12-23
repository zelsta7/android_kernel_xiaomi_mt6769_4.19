> Historical review record: KernelSU and rooted saved configs were later
> removed from this branch. KSU-only build requirements, config paths and
> hashes below describe the earlier integration, not the current tip.
> Current candidate: `config/fpsgo-unrooted.config`; see
> `Documentation/admin-guide/selene-build-configs.rst` for validation limits.

# Merged working source ready for parent review — no full build

Exact branch: **`eternal-optimised-fpsgo`**. Parent owns all staging, merge commit
and push. Historical plans/reports retain earlier names intentionally.

Parent started merging `ceea5e002` into published snapshots `9aa819a1c` and
`aac222311`. Only three source paths conflicted; their working files are now
resolved, while Git index stages remain untouched for parent review:

- `perfmgr_main.c`: retain baseline platform/proc unwind; call the proc-only
  `init_perfctl` before boostctrl. Its allocation failure removes the owned root
  and unregisters driver/device before any topology/DDR lifetime is acquired.
  Later boostctrl failures retain its native unwind and remove the transport
  through root ownership. No async transport state is introduced.
- `touch_boost.c`: retain baseline counted-input/NUL rejection, aliases and
  all-or-nothing snapshot transaction. FPSGO `time_to_last_touch` is copied,
  validated and committed with the other fields under `boost_lock`. Preserve
  FSTB units/gating, last-touch events, expiry and cancellation behavior.
- `cpufreq_schedutil.c`: retain baseline bounded resolved OPPs, cache keys,
  invalidation, READ_ONCE, locking and init/reset/drain behavior. Preserve FPSGO
  rate votes/notifiers; extension stores recompute through the locked helper.
  Remove no baseline checks and do not add a second firmware rounding step.

## Focused acceptance on these actual working files

- All8 FPSGO host/extracted tests pass, including the pinned453-check historical
  touch fixture (not a substitute for the current tests below).
- CPU powerhal/QoS ASan+UBSan suite and current platform CPU/CPUHP/PPM/CM/CMDQ
  suites pass; deliberately regressed backend/cleanup controls are rejected.
- Current touch:594 checks FPSGO-off,612 on, zero failures. Both run required
  ASan+UBSan four-thread transaction/legacy/readback tests. FPSGO-on adds late
  invalid last-touch rollback, embedded-NUL and concurrent coherent-field tests.
- Schedutil: generic/SSPM, linear/nonlinear pipelines and rate/lifecycle stress
  pass with FPSGO off and on. On adds native vote precedence/withdrawal and
  checks notifications match committed bounded kHz and cluster; rejected,
  cached and rate-limited requests remain silent. Host API doubles are explicit.
- Perfmgr/topology fault injection:777 checks off,827 on; on extracts the real
  `init_perfctl` allocator and checks pre-boost publication and rollback.
- DRAM four backend variants and three deliberate regressions pass/reject.
- Two real merged-tree olddefconfig passes are byte-identical to the published
  config: `8f3474394c580650d14e72c3fe722c04242a0c2e1f2409ff2b35fc2b58e9427c`.
  All4414 baseline symbols retained; only MTK_FPSGO_V3/XGF_ROCK added. Existing
  BACKLIGHT_CLASS_DEVICE warning retained, not hidden by retuning.
- All111 current `drivers/kernelsu` files match pinned upstream `448a87405` and
  merge baseline; mapping SHA256
  `f24007724c030272d747b7bdd5e7021243f670a2f67413074cc907085ebc6cc5`.
  No KSU edit/import by this agent. Separate Next API5 work is NOT included.

The new `--fpsgo` option in current touch/schedutil/perfmgr `run.py` scripts
selects FPSGO branches without dropping any baseline assertion. Run these from
an ordinary full-history checkout, with Clang/ASan/UBSan and pthreads; they need
no raw evidence or estimator outputs. Schedutil takes an external `--output`;
DRAM/platform require one. Set TMPDIR to retain all scratch on persistent disk.
The initial schedutil extraction lacked the production notifier helper; the
adapter now includes its real on/off definitions. A later callback assertion
needed a signedness correction under -Werror. Both failed attempts are retained,
not represented as passes. No sanitizer/negative-control relaxation was made.

Durable raw evidence and machine-readable parent handoff:
`/home/adrish/eternal-final-config-review-20261222/fpsgo-merged-acceptance/`.
No new target-CFI/component run was requested for this short integration finish;
previous component evidence remains historical, not final merged native proof.
Optional TSan was not requested; required ASan/UBSan tests did run.

## Remaining parent gates

Review/stage the three resolutions and selftest/doc changes, then commit/push
only **`eternal-optimised-fpsgo`** and verify the remote commit. Apply/recheck the
separate authenticated Next API5 follow-up after merge review; official API7
contracts must remain intact. No final-source-complete or Next compatibility
claim is made here. Parent alone decides source completion and archives tmpfs
before authorizing reboot. No Git mutation, full build, package, vendor image,
boot repack or device action by this agent. Four full builds/two vendor outputs,
RAM/repack gates and actual producer/runtime/performance validation remain
parent-controlled pending work, not completed deliverables.

## Parent review after the frozen handoff

The parent independently verified all17 scoped file hashes and all10 successful
test-log hashes, reviewed the three combined conflict resolutions against the
final baseline, and reran FPSGO perfmgr fault injection and touch ASan/UBSan
transaction/thread tests successfully. The target component compile, relocatable
ThinLTO link, estimator-contract and CFI dispatch checks also passed on the merged
working source via `test-target-cfi-link.py`. This supersedes only the earlier
statement that no merged native component run had occurred. It is not a full
kernel link, boot test, producer-chain validation or runtime performance result.

Persistent parent results:
`/home/adrish/eternal-final-config-review-20261222/fpsgo-merged-acceptance/parent-review/`.
The separately authored Next compatibility delta is still a subsequent import;
this merge preserves the exact prior KSU pin. No legacy boost enablement or
thermal/policy retuning was added.

> Historical review record: KernelSU and rooted saved configs were later
> removed from this branch. KSU-only build requirements, config paths and
> hashes below describe the earlier integration, not the current tip.
> Current candidate: `config/fpsgo-unrooted.config`; see
> `Documentation/admin-guide/selene-build-configs.rst` for validation limits.

# Isolated FPSGO integration checklist

**Current authority:** targeted native compilation/component LTO and FPSGO-only
vendor proposals are now authorized. Full final kernel link still waits for
parent final patches+KSU import; no stale full link. No commits/push/package or
device actions before parent review. Eventual FPSGO image is **boot-ksu only**.
Templates must come only from `/home/adrish/Desktop/last/`; the boot-pipeline
worker owns their inspection/selection and pipeline edits. Do not use earlier
backup/December11/other Desktop images or run historical pack recipes here.
See `CURRENT-IMPLEMENTATION.md`, which supersedes historical freeze/CFI notes.
No shared vendor/main edits performed here.
One read-only parent snapshot: `eternal-optimisations` at `fd47cc6856b2`; it is
not final release and does not change this isolated worktree's path.

## FPSGO-specific functionality present for later validation

- Genuine queue/dequeue/connect/BQID/vsync/swap transport, 40-byte ARM32/64 ABI.
- Real FSTB FPS target output, soft/process/thread ranges and signed-PID
  max-FPS/no-control settings; parser errors no longer always report success.
- Real FSTB render-activity query20 and render-edge wait21, matching compiled
  producer ABI; wait handles readiness, signals and teardown without stubs.
- Native render-aware touch suppression using FSTB lookback us and separate
  last-touch interval ms. Parent's reviewed expiry/cancel/init/table fixes are
  reconciled; the non-FPSGO parent453-check suite passes on this source.
- Render-owned task/group capacity, CPU frequency-QoS ceilings, rescue and
  MT6768 DRAM/CM hooks exist; six-LITTLE/two-big masks and selective vote
  withdrawal have targeted tests, **not whole-controller runtime proof**.
- Existing GED GPU-time feedback into FSTB is separate from legacy GED CPU
  boost. No arbitrary maximum boost or GPU-frequency override added.
- 16 generic proper4 FPS resources /7 compiled FPS built-ins traced. Detailed
  paths, units, IDs, defaults, active uses and releases are in
  `static-followup/vendor-matrix.json` and `static-followup/COMPATIBILITY.md`.

## Unsupported / do not claim enabled

- Legacy `gx_force_cpu_boost -> FBT`: no matching provider/callback assignment;
  renderless legacy signature is not a safe alias for current render-owned FBT.
- Legacy EAS/schedtune/prefer-idle: no proven equivalence. FBT prefer-idle is
  now off and rejects enable; common scheduler/native adapters are untouched.
- Transport touch10, generic command polling18, GBE19, SBE rescue22, newer AI
  ABIs and newer HAL UI/video/FTEH/per-render controls: no fake implementations.
- 14 configured FPS command names do not resolve in proper4 HAL. A kernel
  endpoint does not create HAL dispatch. SPID file-loading is a distinct route.
  11 have canonical reference contracts. New separate overlay proposal supplies
  10 target-backed tuning registrations (6 only tune disabled GCC/QR); LLF full
  policy, idle and2 jump routes remain unsupported. Not yet installed/composed
  on the parent's final vendor stage. See `CURRENT-IMPLEMENTATION.md`.
- GCC/QR remain default-off and unsafe to enable until bounds, ring behavior,
  divisors, overflow and parameter-race work receives separate coverage.
  Raw enables now reject with EOPNOTSUPP; same for optional affinity.
- Optional affinity is off; complete prior-affinity ownership/restoration is
  not implemented.

## Parent/common boundary (new FPSGO-only overlay proposals owned here)

- Separate FPSGO variant must omit legacy `insmod .../fpsgo.ko`.
- `proposal-common-v1/` now composes the reviewed common-v2's20 payloads+rename
  with only3 FPSGO file deltas:21 replacements+same rename;18 common payloads
  byte-identical. Existing empty `etc/init/init.fpsgo.rc` receives DAC only,
  avoiding an unsupported new-file addition. No actual vendor stage/image.
- Candidate schema2 plan remains unapproved/unbound. See vendor `REVIEW.md`,
  `MANUAL-ACTIVATION.md` and `proposal-common-v1/activation-candidate.json`.
- Establish producer load/init timing, DAC/SELinux and actual callers/events.
  Perfctl can cache ENOENT and sleep60s on read/wait ioctl failures.
- Reference libgui requests `libperfctl.so`, vendor exports through
  `libperfctl_vendor.so`; final wrapper/namespace/caller chain is not established.
  This blocks activation-ready claims, not solved by a speculative alias.
- Manual `common/fpsgo_enable` request gates estimator/probes then FBT+FSTB;
  verify effective readback and actual votes. Normal disable does not cancel
  wait21 (lifetime readiness); bound observers and verify interruption.
- Missing HAL dispatch needs real canonical backend/default/arbitration
  evidence. Do not widen BHR_OPP XML: scenario31 clamps to15 in actual HAL;
  direct kernel31 remains distinct from donor sentinel15.
- Common GED remains parent-owned, not fixed by FPSGO. Canonical timer-margin
  and loading-step proposals exist (defaults-1 and target0 respectively);
  loading-mode node/backend are compiled out. US writer exports do not prove
  active named routing; legacy schedplus units are NS.
- Preserve native UniPerf layout/common CPU kHz and DDR OPP semantics, absent
  active dev override, segment-relative GPU discovery and narrowly scoped
  policy candidate. No new common fixes here; the flattened proposal includes
  inherited common payloads unchanged except the exact FPSGO delta.

## Before later testing

1. Component CFI failure is resolved by testing real native publication context:
   targeted glue and native-consumer LTO links pass strict CFI/SCS/no-FP checks
   and105 generated-checker dispatch-model cases each. Old donor-only ELF still
   correctly fails. Final-kernel CFI/runtime remain unverified; keep controller
   disabled at boot. See `CURRENT-IMPLEMENTATION.md`.
2. After FINAL release, incorporate **all** parent commits; redo ancestry,
   config, CPU-QoS/schedutil/touch/backend/interface parity. Touch source hunk
   reconciliation is not commit-ancestry parity. Preserve all local fixes.
   Parent alone owns commits/branches/merge/push. Read-only plan and path inventory
   are in `reconciliation-plan-20261222/`: propose `eternal-fpsgo-test` after
   preservation, then merge pinned final baseline, keeping both FPSGO commits.
   Never force-push/rewrite the divergent old FPSGO remote or apply inflight fixes.
3. Only then consider the isolated r596125 KSU-only build with CFI/ThinLTO/SCS/
   MODVERSIONS retained, SUSFS off; verify real object/module records and link.
4. Authorized runtime tests must prove frame arrival, estimator readiness,
   disable/idle/render-exit withdrawal, and frame-time/power/thermal behavior.
   No "perfect", complete HAL interoperability or runtime improvement claim.

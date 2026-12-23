> Historical review record: KernelSU and rooted saved configs were later
> removed from this branch. KSU-only build requirements, config paths and
> hashes below describe the earlier integration, not the current tip.
> Current candidate: `config/fpsgo-unrooted.config`; see
> `Documentation/admin-guide/selene-build-configs.rst` for validation limits.

# FPSGO implementation handoff — component link authorized, final link gated

**Source-publication status: NO FULL BUILD YET.** The exact parent-owned branch
is now `eternal-optimised-fpsgo` (renamed by parent). Parent committed the core
snapshot `9aa819a1c` and tests/config/docs `aac222311`, then started the merge of
`ceea5e002` (KSU `89fdb5c7e`, scheduler `10444bb3b`, backend gate). Explicit
delegation authorized resolving only the three conflicted source files plus
necessary FPSGO selftests/docs; this agent does not stage/commit/merge/push.
The three working files are resolved and focused tests pass; the index remains
unmerged deliberately for parent review. See `MERGED-ACCEPTANCE.md`.
Two new real olddefconfig passes retain all4414 baseline symbols, with the same
two FPSGO additions/config hash. See `CONFIG-PREPARATION.md`.
`REMOTE-TESTS.md` defines the8 checkout-runnable host tests and separately labels
unpublished/local native-proof prerequisites. Historical local artifact links
below are citations, not required shipped files or final-link/activation claims.

This supersedes the earlier blanket build freeze and standalone-CFI blocker
in the preserved review notes. User now authorizes targeted compilation/LTO
and a separate FPSGO vendor proposal. **No full kernel link**: a separate author
owns the pending authenticated Next API5 compatibility follow-up; parent alone
will apply it after merge review. The current111-file KSU import is unchanged.
No agent commits/push, packaging or device actions. Eventual FPSGO artifact is
**boot-ksu only**; no alternative root/non-KSU FPSGO image.
The merge retains baseline perfmgr/boostctrl/topology/DRAM unwind, CPU/touch
parser-batch/pair aliases, scheduler bounds/cache/lifecycle and VCU/PPM/CM/backend
fixes alongside FPSGO. Later approved full outputs remain serial variants with
`-j2`; no full build has started and no prior output is deleted to make room.
Boot templates are exclusively under `/home/adrish/Desktop/last/`; the
boot-pipeline worker owns inspection/selection/pipeline updates. No older
backup/December11/other Desktop image may be used. This work does not choose
or edit templates; the later FPSGO `boot-ksu` must use the worker's matching
template from `last/`.
Parent alone owns commits/branches/merges/push unless later explicitly delegated.
The read-only plan in `reconciliation-plan-20261222/` is a historical snapshot,
including its old proposed branch name and two overlaps at `fd47cc6856b2`.
The actual merge had three conflicted paths (perfmgr, touch, schedutil).
The current KSU111-file mapping matches pinned `448a87405` and the merge baseline
byte-for-byte; the pending Next follow-up will require a separate parent check.
Never rewrite the divergent old remote. Reviewed engineering-property templates remain unchanged test
candidates only; no AVB/SELinux disable or production-certification claim.

## Actual target CFI result

`test-target-cfi-link.py` compiles the **real** `fpsgo_estimator.c` and changed
selected translation units using saved native target flags. Clang22 CFI,
cross-DSO noncanonical checks, ThinLTO, SCS and reserve-x18 remain enabled.
The config retains MODVERSIONS, but these component tests do not run genksyms
or prove final export CRC parity.

The donor-only relocatable link reproduces the old failure-only checker. Adding
the real native glue's seven callback address publications produces proper CFI
jump tables and accepting checker cases. The existing strict checker passes
without modification to protection flags, callback types, production address
takers or estimator bitcode. Linking the actual XGF/FSTB/FBT/frame transport
consumers likewise passes CFI/SCS/no-FP checks. Native declaration comparison
still matches all seven callbacks/six distinct types.

`test-cfi-target-dispatch.py` checks105 accept/reject cases in each linked
checker, using actual generated AArch64 disassembly and ELF symbol relocations.
It accepts matching callback jump-table targets (including the two callbacks
sharing a type) and rejects different types, raw body addresses, misalignment,
null/arbitrary targets and an invalid type ID. This is an explicit bounded
instruction model, **not native ARM execution**, a full kernel link or runtime
validation. Unknown instructions/relocations fail closed.

Latest successful full selected-source component run:
`target-cfi-yv57yxep/commands.json` and `sha256.json`. All selected FPSGO native,
base, composer, FBT/platform/XGF/minitop/uboost and FSTB sources compile; the
component link includes them plus transport and estimator. Fifteen distinct
translation units/sixteen configurations pass target compilation overall,
including changed schedutil and touch FPSGO-on/off. Symbols include emitted
parameter records under the manually supplied selected-object module names;
this is stronger than syntax-only, but still not final Kbuild `.cmd` proof.

Evidence directories are NEW `target-cfi-*` children; the original
`estimator-codegen.o`, input/adapted bitcode, partial `out-ksu` and interrupted
build log remain preserved. `target-cfi-dxc4i7kg` records the first harness
failure on the synthetic disabled-touch filename. Subsequent successful runs
compile the saved stdin source for that configuration correctly. No make/full
kernel target is invoked. `.cmd`/final Kbuild module naming remains a later gate.

## Source correctness additions

- BHR, loading threshold, QR positive-quota coefficient and five canonical GCC
  tuning parameters now validate native bounds and serialize writes/readback
  with `fbt_mlock`. No tuning default/threshold is retuned.
- GCC/QR and raw `boost_affinity` enables reject with EOPNOTSUPP; zero remains
  accepted. This prevents unsafe optional algorithms through the test setup,
  **not an algorithm repair**. Unmapped raw optional tuning parameters remain
  unsuitable for enabling those algorithms.
- Light-loading percentage store now validates input, propagates real errors
  and takes `fbt_mlock`, preserving its existing descriptive show format.
- LLF policy input is validated before changing state; unsupported CPU-prefer
  and affinity modes reject, including while FBT is disabled. Reset0 is applied
  rather than silently discarded while disabled. No scheduler equivalence added.
- Real canonical `xgf/xgf_cfg_spid`0/1 attribute controls the existing target
  configured-SPID switch. Module parameter and attribute share validation and
  `xgf_main_lock`; switch changes clear the working list and invalidate the
  scan timestamp. It is not an alias for the process/thread/action list input.
  No config entries or successful list effects are fabricated.

`test-canonical-tuning.py`:1810 extracted native-C ASan/UBSan checks for ranges,
parse failures, unchanged state on failure, explicit optional rejection, LLF
reset and SPID invalidation, with mocked mutex/list/work services. Not KCSAN,
lockdep, whole-controller release or actual task-affinity validation.
`test-controller-lifecycle.py` adds48 extracted enable/disable/force/provider-
error transition checks. It verifies native transaction ordering and no FBT/FSTB
publication after provider failure, but its provider/resource hooks are doubles;
it cannot prove actual QoS release, teardown synchronization or init unwind.

## All14 missing HAL routes and vendor proposal

Separate authorized directory:
`/home/adrish/Documents/Default Project/zelsta-tweaks-fix/work/vendor419-fpsgo-final-composition-20261222/`.
Current `proposal-common-v1/composition-manifest.json` reconstructs the three-file
FPSGO delta over parent `composed-v2`'s20 payloads+rename with pinned common
manifest `1163636119e5`. It retains18 common payloads byte-identical, adds only the
FPSGO XML insertion/legacy-load removal to2, and replaces the existing empty
`etc/init/init.fpsgo.rc` for DAC. Result:21 replacement payloads+same rename,
not a vendor stage/image. Common HALs/policy/power_app_cfg remain byte-identical.
The schema2 draft remains unapproved and unbound; shared packaging validation
rejects it. `test-common-proposal.py` verifies hashes/common bytes/narrow deltas
and rejects virtually changed inputs before output creation.

Historical `proposal-proper4-v2/manifest.json` specifies the original overlay,
ten real canonical target-backed tuning registrations and200 generic
clamp/overlap/release-order model cases. Six registrations only tune gated-off
GCC/QR algorithms; **not six newly working algorithms**. Defaults preserve
target values; QR explicitly restores target100 because donor XML omits one.
All old rows, IDs, scenario values and BHR_OPP clamp remain untouched.

Eleven canonical references do not mean eleven implementable feature contracts:
LLF policy0..2 is still unsupported in full. That route, idle-preference and
the two unproven jump registrations stay absent. No fake canonical backend,
missing scheduler provider, global ABI-ID swap or arbitrary default is invented.
The proposal's REVIEW.md lists all14 results individually/by exact group.

Only built-in variant removes the legacy fpsgo.ko action. New init DAC covers
the real tuning paths and preserves proc0664/O_RDONLY app senders. Existing
compiled policy permits MTK HAL activity20/wait21; exact app/SurfaceFlinger
ioctl xperms are inventoried. No policy widening/permissive mode is proposed.
Actual loading/callers, final init sequence, AVC-free access, frame events,
estimator input and disable/idle/render-exit withdrawal are runtime gates.
Legacy GED CPU boost remains unconnected; real GPU-time feedback is separate.

**Do not overlay historical proper4 complete files onto final parent files**.
Use the NEW common-v1 proposal for the handed-off common-v2 snapshot. Any later
parent common revision needs a new reviewed hash-bound composition, not overwrite.
No shared baseline or packaging tool edits made.

`MANUAL-ACTIVATION.md` and `proposal-common-v1/activation-candidate.json` in that
vendor review directory define guarded later user activation/rollback/probes.
The asynchronous `common/fpsgo_enable` worker coordinates XGF estimator/probes,
then FBT and FSTB; effective readback, not write count, is required. Boot remains
off. Wait21 readiness is FSTB lifetime: normal disable/idle does not wake a waiter;
bound observers and verify signal interruption, not fictional disable cancellation.
**Actual frame callers are not yet configured/proven**: available reference
libgui loads `libperfctl.so`, vendor supplies `libperfctl_vendor.so`; selected
system wrapper/delegation/namespace remains a gate, with no invented loader alias.
Common HAL query loading is known separately but cannot substitute for frames.
The candidate is review-ready, not final-linked or activation-ready.

## What remains before a full test kernel

1. Receive parent final patches and KSU import, preserve local changes and
   let parent reconcile all commits/hunks. One read-only parent snapshot
   `eternal-optimisations` at `fd47cc6856b2` is not a final release. Only prior
   touch source was reconciled; no in-flight baseline apply/branch/commit/merge.
2. Redo complete source ancestry, config, CPU QoS/schedutil/touch/native backend
   parity, then target tests against the actual final tree. Do not assert
   copied-source hunks equal commit ancestry or final KSU compatibility.
3. Parent-review common-v1 narrow composition against handed-off common-v2;
   recompose only if those common inputs change. Verify final security/init/
   property behavior and bind matched system wrapper/caller chain before activation.
4. Parent review before eventual full **KSU-only** build/link and packaging.
   Verify real compiled units/parameter records, all CFI target types, SCS,
   module CRC/layout, image identity and rollback. No stale full link now.
5. Separately authorized device tests prove real sender/frame/estimator flow
   and complete vote withdrawal, then frame-time/power/thermal A/B outcomes.
   Controller stays disabled at boot; no automatic success/activation claim.

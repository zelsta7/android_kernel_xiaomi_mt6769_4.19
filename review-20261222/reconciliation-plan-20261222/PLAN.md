> Historical review record: KernelSU and rooted saved configs were later
> removed from this branch. KSU-only build requirements, config paths and
> hashes below describe the earlier integration, not the current tip.
> Current candidate: `config/fpsgo-unrooted.config`; see
> `Documentation/admin-guide/selene-build-configs.rst` for validation limits.

# Parent-only reconciliation plan — READ-ONLY preparation

No branch, commit, merge, index change, fetch/push, source copy or baseline apply
performed. Wait for the explicit **final** parent commit/patch and KSU handoff;
do not poll the moving branch. Parent alone performs git mutations unless later
explicitly delegated. Proposed name: **`eternal-fpsgo-test`**, not yet created.

## Snapshot, not final ancestry parity

`path-conflicts.json` records one observed parent snapshot `fd47cc6856b2`, not a
release. Merge base is `76d00ef7fe95`; isolated HEAD is `61301e0c449d` with only
two commits since that base: `262521a34046` FPSGO import and `61301e0c449d` native
adapters/estimator. Preserve both plus complete baseline ancestry by merging the
**final** baseline, not squashing/rebasing/cherry-picking over it.

There are13 locally modified tracked paths,0 staged paths and258 untracked files
at snapshot time (the reports themselves/post-snapshot docs add more). The remote
tracking ref shows18 ahead/12 behind, not18 unique FPSGO changes. Patch-equivalent
history is not permission to force-push or treat remote commits as disposable.
Do not push the old `main-eternal-fpsgo` ref or use force-with-lease.

## Exact current path-overlap inventory

Only two same-path overlaps against the **currently observed** parent changes:

* `drivers/misc/mediatek/performance/touch_boost/touch_boost.c`: retain final
  `e7a507a3` lifetime/unwind and `fd47cc685` complete-batch validation/required
  native CPU aliases while preserving real FPSGO activity/touch integration,
  units and no-FPSGO build. The previously copied older touch hunks are not
  ancestry equivalence and cannot replace the new parser fixes.
* `kernel/sched/cpufreq_schedutil.c`: retain final scheduler S1-S3, locking/rate
  controls, ownership and baseline behavior, plus FPSGO notifier/withdrawal
  requirements. No blanket ours/theirs resolution or stale file replacement.

These are potential **semantic/text overlaps**, not proof of merge conflicts.
The JSON lists every parent-changed/FPSGO-committed/local/untracked path, flags
membership and hashes local content; it does not run a merge or alter the index.
Regenerate the inventory once after final handoff; pending workers can add paths.

Cross-path review remains mandatory even with a clean textual merge:

* CPU QoS/native API headers and `fpsgo_native.c`/FBT platform: transactional
  provider publication,6+2 topology, alias pairs, native kHz/percent and release.
* perfmgr_main/boostctrl_main/include/boost_ctrl.h/topo_ctrl/dram_ctrl: final
  allocation-before-publication, no NULL-parent fallback and full QoS/driver/
  proc unwind; no duplicate provider ownership or FPSGO-init regression.
* VCU/PPM/CM final platform providers, DRAM votes and teardown semantics.
* Final111-file KSU import manifest: independently verify path/hash/config and
  import commit; file count alone does not prove correct integration.
* Kconfig/Makefiles/defconfig, CFI/ThinLTO/SCS/MODVERSIONS, parameter naming,
  estimator ABI and baseline no-FPSGO behavior. SUSFS off for FPSGO boot-ksu.

## Deferred parent actions, in order (not executed here)

1. Receive and pin final source commit, reviewed patch set and KSU manifest.
   Record current HEAD/status/index plus external vendor proposal hashes.
2. Preserve **all** work before any checkout/merge: full-index binary tracked
   diff (staged and unstaged separately), untracked path/content inventory and
   a reviewed archive of untracked source/tests/docs/evidence. Hash and verify
   the saved records against the working files before proceeding. Keep original
   logs/ELF/bitcode, ignored partial `out-ksu`, previous interrupted build and
   rollback in place with hashes; do not duplicate a source/output tree or stash,
   clean, reset, delete or overwrite to save space. Keep the new reports outside
   their own archival input traversal to avoid a recursive snapshot.
3. Parent may create `eternal-fpsgo-test` **in the existing isolated worktree**
   while dirty, after checking the name still does not exist and that this moves
   no unrelated user work. This leaves the old branch pointer intact. Review the
   explicit source/test/doc path list, then commit the preserved implementation
   snapshot on the new branch. No `git add .`/`-A` including build outputs or
   unrelated work. Retain hash-verified raw evidence separately if intentionally
   omitted from the source commit; list every omission and its preserved path.
   Parent decides final commit boundaries/message; this agent has no delegation.
4. Only after a verified clean index/worktree for the merge's tracked paths,
   parent merges the pinned final baseline commit into that new branch. Keep a
   real merge commit (no rebase/squash/reset). Examine each conflict using base,
   both committed sides and the saved pre-merge patch. Reconcile semantic pairs
   above even if Git auto-merges. If unsafe, stop; preserve conflict/index state
   and resolve with parent, not destructive checkout/reset.
5. Verify original FPSGO commits, optimized base and final parent commit are
   ancestors of the new HEAD; review the merge diff against **both** parents.
   Confirm all source changes/untracked files survive or have explicit reviewed
   preservation records. Re-run ancestry/patch-equivalence reporting; don't
   confuse copied hunks or a branch rename with ancestry proof.
6. Repeat target/host suites on the actual final tree: CPU/touch batch+aliases,
   scheduler S1-S3, platform init/fault unwind, both FPSGO touch configurations,
   typed estimator component CFI, frame/activity/wait, canonical tuning gates,
   coordinated lifecycle and vendor common-preservation tests. Check defaults
   and actual native release paths, not only modeled calls. Update evidence
   hashes without overwriting historical logs. No stale final link.
7. Rebind vendor/activation proposals to final common/source/config and obtain
   parent approval **before** any full build. Later serial variants with `-j2`,
   FPSGO only `boot-ksu`; no new full tree/copy or GiB-scale outputs now. The
   boot worker alone selects the matching unchanged template from
   `/home/adrish/Desktop/last/`. Engineering-property review means test candidate,
   not production approval; no AVB/SELinux disable. No package/device step here.
8. Publication, if separately approved later, is a parent-controlled **new**
   branch/ref after remote/history review. Never rewrite the divergent old ref.

No patch capture/commit/application in this planning task; only read-only Git
observations and new scoped report files. Current small reports do not reserve
disk for a full build or authorize it.

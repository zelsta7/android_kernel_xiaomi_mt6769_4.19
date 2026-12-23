> Historical review record: KernelSU and rooted saved configs were later
> removed from this branch. KSU-only build requirements, config paths and
> hashes below describe the earlier integration, not the current tip.
> Current candidate: `config/fpsgo-unrooted.config`; see
> `Documentation/admin-guide/selene-build-configs.rst` for validation limits.

# Publishable tests and dependencies — no full build yet

The working source is reconciled against parent baseline `ceea5e002`, with merge
review/commit still owned by parent on exact branch `eternal-optimised-fpsgo`.
It is **not fully linked**; a separate Next API5 KSU follow-up remains pending.
See `MERGED-ACCEPTANCE.md`. Parent alone preserves/commits/merges/pushes. Publication
does not authorize a full build, package or device action. Preserve both original
FPSGO commits and merge final baseline; never rewrite the old divergent remote.

## Checkout-runnable host/extracted suite

Use a writable Git checkout **with the documented history**, Python3.9+, Clang
with ARM32/AArch64 frontends, normal C development headers, pthreads, and working
ASan/UBSan compiler runtimes. No Python third-party modules, vendor/system images,
prepared out-ksu, estimator blobs, old logs or raw review artifacts are needed.

```
python3 review-20261222/run-targeted-followup.py
```

Compiler selection is `FPSGO_TEST_CLANG=/absolute/path/to/clang` or `clang` from
PATH. Local verification used pinned Android r596125/Clang22. Optional
`FPSGO_TEST_TMPDIR` selects a writable scratch directory; otherwise `/tmp/opencode`
if present or the platform temp directory is used. Outputs are new local test
artifacts, not files to stage. No dependency is auto-downloaded or fabricated.

The default runner now explicitly runs **8 host/extracted scripts** and reports
native-context tests **NOT RUN**, not PASS. Historical10-script local runs also
included syntax/native-IR tests; those preserved results are different scope.

| Included test | Inputs beyond current source + test_support.py |
|---|---|
| test-interfaces.py | none;40-byte ARM32/64 syntax layout and extracted schedutil helper |
| test-static-followup.py | committed FBT source at61301e0c449d (full hash in script); not mutable HEAD |
| test-touch-fstb.py | none; two FPSGO preprocessor cases with explicit doubles |
| test-frame-transport.py | none; ioctl/user-copy/callback doubles |
| test-fstb-wait.py | pthreads; extracted waitqueue model, not kernel execution |
| test-parent-touch.py | run.py/mock.h/tests.h from e7a507a3af18c7915600cbf77197370850033227:tools/testing/selftests/mediatek_touch_boost/ |
| test-canonical-tuning.py | ASan/UBSan; mutex/list/work doubles |
| test-controller-lifecycle.py | ASan/UBSan; provider/resource doubles |

`test-static-followup.py` deliberately pins
`61301e0c449d1b297928e07582aa3b922897756b` as its pre-fix allocation reference;
using HEAD would silently change/break its oracle after the publication commit.
The parent-touch fixture is an older453-check regression suite, **not** a
substitute for final parent parser-batch/alias and scheduler/platform suites.

The final branch must retain those commits/history. A shallow clone may lack
the required objects: the scripts fail with the exact missing revision/path,
never silently skip or fetch. Obtain the reviewed full history before running.
No unpublished absolute-path file is required by the default8-test suite.
`test_support.py` is an actual required shipped helper, not optional evidence.

## Included but NOT clean-checkout native/evidence harnesses

These sources are publishable for review, but require separately prepared inputs.
Do not present them as checkout-runnable or use absent raw logs as a success.
They currently retain local paths/commands from the original scoped experiment;
review/rebind them when preparing final native evidence. No raw artifacts belong
in the source commit just to satisfy these prerequisites.

| Script | Required unpublished/generated context |
|---|---|
| test-syntax-only.py | r596125 at its configured path; current checkout's prepared out-ksu/.config, generated headers and kernel/sched/.cpufreq_schedutil.o.cmd with expected ccache/clang form |
| probe-estimator-cfi.py | syntax-only-with-parents.json from prior script; matching generated headers/flags; creates native-contract.ll |
| test-estimator-metadata.py | preceding probe; estimator-ir/input.0+adapted.0; pinned input/adapted bitcode in out-ksu/inputs; preserved failure-only estimator-codegen.o and build-ksu.log used as a historical negative fixture |
| test-target-cfi-link.py | syntax/contract context, real adapted Rock bitcode and input, r596125 LLVM sibling tools; creates component-only objects/relocatable links, not a kernel |
| test-cfi-target-dispatch.py | explicitly supplied linked component ELF, native-contract.ll, LLVM tools; bounded disassembly model, not native ARM execution |

`run-targeted-followup.py --with-local-native-context` explicitly requests syntax
and historical IR/negative-fixture tests; it does not run target component links.
Missing context fails that request. It is not appropriate for a clean clone.
The target link/dispatch harnesses are separate explicit invocations after inputs
are prepared. Fresh final `.cmd`/headers/IR must be generated for the actual
checkout, never copied old absolute commands claimed as final validation.
Follow `Documentation/fpsgo-port.rst` for pinned estimator provenance/adapter/
checker requirements; external bitcode is not made safe by renaming it `.o`.

## Config/docs versus local evidence

`config/fpsgo-ksu.config` is the small two-pass **isolated-tree candidate**, not
final source approval. `CONFIG-PREPARATION.md` records its hash/dependencies and
remaining gates; it is not read by the default host suite. All4414 non-FPSGO
baseline symbols are retained. No full build yet. The common FPSGO vendor
proposal/activation record live in a separate parent-reviewed workspace, not this
kernel checkout; no vendor stage/image is included or implied here.

Historical references in CURRENT-IMPLEMENTATION/INTEGRATION-CHECKLIST (target-cfi,
raw logs, vendor proposals and absolute local evidence paths) are **local review
citations, not distributed test inputs**. Preserve/archive them on disk; do not
stage `.o`, bitcode/IR dumps, logs, build outputs, old config copies, pack-ksu.py
or build-ksu.sh. No pack script is needed to test source. Only the boot worker
owns matching unchanged `/home/adrish/Desktop/last/` template selection later.

GCC/QR/affinity remain off; six tuning routes do not repair algorithms. Four
unsupported routes remain explicit. Host passes do not prove final CFI linkage,
actual producer-wrapper loading, init/SELinux success or native vote withdrawal.

Selene FPSGO development branch
==============================

.. important::

   KernelSU and rooted saved configs have since been removed from this branch.
   Use ``review-20261222/config/fpsgo-unrooted.config`` as the derived candidate;
   see ``admin-guide/selene-build-configs.rst`` for its validation limits.
   The KSU-only image/config instructions and acceptance evidence below are
   historical, not current build requirements. No existing image was changed
   or newly validated by the removal.

Current review is **not activation-ready**. Targeted component compilation/LTO
and native-publication CFI checks pass, including the parent rerun on the merged
working source. The verified baseline merge is committed; current acceptance
and limitations are in ``review-20261222/MERGED-ACCEPTANCE.md``. Full kernel
link, matching vendor packaging and device tests remain separate gates.
The FPSGO artifact is **boot-ksu only**, on ``eternal-optimised-fpsgo``.
The parent baseline branch is ``eternal-optimisations``; publication is not a
claim of bootability, activation readiness or measured performance improvement.
The earlier isolated build was stopped and its partial output preserved.
The old donor-only checker still fails, but component links containing the
real native callback-publication glue and consumers pass without bypasses.
Final-kernel CFI and runtime remain unverified. Current evidence and the exact
unsupported-feature checklist are in ``review-20261222/``. Build recipes
below are historical/reproduction documentation, not authorization for a stale
full kernel link. See ``review-20261222/CURRENT-IMPLEMENTATION.md`` for the
later targeted-link results, source safeguards and separate vendor proposal.

**No final full build yet.** The parent has published the reviewed test branch
without rewriting the historical remote branch. The fourth FPSGO+KSU config is
two-pass idempotent with only two added FPSGO symbols; every actual build must
still retain those approved resolved bytes. See
``review-20261222/CONFIG-PREPARATION.md`` and
``review-20261222/REMOTE-TESTS.md`` for exact config and runnable-test scope.

The reviewed branch retains the complete optimized baseline at
76d00ef7fe950db3ae7086f7a1c2de42c9107b27, then replays the two FPSGO
commits. The older port branched at
3f2cafa10cc89148cfdc80065ff65ba4f157afa6. The donor is Xiaomi's Earth
Android S release, MiCode/Xiaomi_Kernel_OpenSource commit
42825e29c289447816d10d53f07220ba2833b39d (Linux 4.19.191).

The imported fpsgo_v3_topology directory is the implementation selected by
the donor's CONFIG_MACH_MT6768 build. Original MediaTek copyright and license
headers are retained. The matching ioctl transport and public FPSGO header
are imported alongside it.

This branch is experimental. Importing the sources does not establish a
working or safe controller. The port supplies native adapters for the newer
CPU frequency QoS, scheduler uclamp and PM QoS interfaces. It can recompile
the separately supplied Rock XGF bitcode with target CFI and SCS enabled.
The working KSU-only #22 image remains the daily-use baseline.

Earth vendor reference
----------------------

The user supplied vendor.img has SHA256
ebf7d0c31350f9fe6ca03c40fbc0d289e09c2dec35af06ce096fc3cf247e8984.
Its fingerprint is
Redmi/vnd_earth/earth:12/UP1A.231005.007/V816.0.16.0.UCVMIXM:user/release-keys.
Its proprietary fpsgo.ko is the XGF estimator, with vermagic
4.19.191-perf-ga3711314e5c2. A matching major/minor version alone does not
establish module structure, data layout or callback compatibility.

No vendor image, framework file, SurfaceFlinger library, SELinux mode,
frequency/voltage table or thermal/charging protection is replaced by this
source import. The existing performance changes and attribution are retained.

Native resource controls
------------------------

CPU floor and ceiling votes use the existing cpufreq frequency-QoS mechanism.
PPM's thermal and power requests remain independent constraints. FBT observes
external ceilings without feeding its own ceiling back into its estimator.
The MT6768 OPP and capacity tables are validated before FBT starts.

Per-task minimum-utilization votes are tracked by render owner and referenced
task, then aggregated by maximum. Releasing one render does not erase another
render's vote. The scheduler stores these votes outside task_struct and
task_group, preserving their layouts and userspace-requested clamps. Dead tasks cannot
transfer a vote through PID reuse. The hash lookup uses RCU and a static key
which is off when there are no task votes.

Group votes select Android CPU groups by name rather than creation order and
hold CSS references until withdrawal, including when the group was removed.
Schedutil rate and sync-hint votes remain separate from userspace settings.
The existing native idle adapter is not proven equivalent to legacy
prefer-idle; FBT now defaults that feature off and rejects enable with
EOPNOTSUPP. No schedtune/EAS-to-uclamp equivalence is claimed.
Withdrawing rate votes recomputes the effective
limits from the current governor tunables. Neither this adapter nor FPSGO
changes frequency/voltage tables or disables thermal and charging controls.

Estimator provenance and adaptation
----------------------------------

The selected input is from MiCode/MTK_kernel_modules, rock-u-oss commit
15e1040231abfdfde496a188ba5faaef8e1ae5ff:

* Path: fpsgo_cus/src/xgf_v3_ko_arm64_cfi.o
* Git blob: 3b934d84514d1cef8c583a3a9055fc1ad93e2a53
* SHA256: bdd036932fb255c63f224020413f78d015e0751887dba0e752334da0cefcd480
* Size: 271776 bytes

This input contains two LLVM bitcode modules, including strict CFI metadata.
It is separately licensed MediaTek material. It is not included in this
source tree, and the new glue and build scripts do not relicense it. Consult
the original fpsgo_cus copyright/license notices in the pinned repository.

The inspected Rock input matches the seven callback types and the shared
Earth structure layouts. Both sides use a 1840-byte xgf_render, with the
three dependency-tree roots starting at offset 104. Earth's hwui_flag sits
at offset 1836, in unused trailing padding in this Rock input. The older
Selene object and the SCS-enabled quark objects have different private ABIs
and must not be substituted.

scripts/fpsgo-prepare-estimator.py verifies the input hash, then builds and
runs scripts/fpsgo-adapt-estimator.cpp using the target LLVM development
headers and library. The adapter:

* Preserves both split-LTO modules, callback types and CFI metadata.
* Adds shadowcallstack and reserves x18 on estimator function definitions.
* Disables FP/SIMD target features and rejects vector or inline-assembly IR.
* Replaces the two inlined 4.14 slab allocation sequences, of 672 and 472
  bytes, with a zeroed allocator compiled against this kernel's headers.
* Removes the donor module's ``Code Model`` flag. The Rock bitcode requests
  ``CodeModel::Large``, which otherwise propagates into the ThinLTO link and
  emits ``R_AARCH64_MOVW_UABS_*`` relocations that cannot be linked into the
  position-independent kernel image.
* Rebuilds ThinLTO summaries and hashes and verifies the adapted modules.

The original embedded GFP bit values are incompatible with this kernel.
Passing target flags only to a C wrapper would leave these allocations and
the prebuilt functions' SCS attributes unchanged; the explicit IR adaptation
is required. Strict CFI remains enabled throughout normal kernel LTO.

The provider is built into the kernel and initialized after XGF's native
trace engine. This avoids the donor module's empty unload routine and the
supplied Earth module's loader-layout, CRC, CFI and x18 incompatibilities.
No vendor fpsgo.ko or vendor partition replacement is needed for this path.

Reproducing the experimental build
----------------------------------

Both CONFIG_MTK_FPSGO_V3 and CONFIG_MTK_FPSGO_XGF_ROCK default to n.
Existing release defconfigs remain unchanged. The controller starts off
even when both options are selected, and refuses activation if the
estimator, event buffers or trace registration are not ready.

Use the normal Selene build environment, Python 3, and a matching LLVM
installation with clang++, llvm-config, development headers and libLLVM.
The conversion has been tested with Android Clang r614150 (LLVM 23).
For an already configured out-fpsgo directory::

    python3 scripts/fpsgo-fetch-estimator.py \
        --output out-fpsgo/inputs/xgf_v3_ko_arm64_cfi.o
    scripts/config --file out-fpsgo/.config \
        -e MTK_FPSGO_V3 -e MTK_FPSGO_XGF_ROCK
    export FPSGO_ROCK_ESTIMATOR="$PWD/out-fpsgo/inputs/xgf_v3_ko_arm64_cfi.o"
    make O=out-fpsgo ARCH=arm64 LLVM=1 LLVM_IAS=1 olddefconfig

Then run the normal kernel build with FPSGO_ROCK_ESTIMATOR available in
the environment. Limit both make jobs and ThinLTO backend jobs on hosts
with limited memory. The build does not download inputs automatically.
Do not copy an arbitrary fpsgo.ko or disable CFI, SCS or module versioning.

Historical standalone code-generation recipe (still frozen): run
scripts/fpsgo-check-estimator.py with
--input naming the pinned input, --adapted naming estimator/rock_xgf.o,
--codegen naming the resulting ELF object, and --llvm-bin naming the
target toolchain's bin directory. A valid later test must include live native
callback-publication/caller context; an estimator-only object without the glue
is insufficient for noncanonical CFI. The saved standalone ELF currently has
no accepting checker cases and fails verification. Do not repeat a link before
FINAL release or weaken the checker. See
``review-20261222/static-followup/estimator-cfi/DIAGNOSIS.md``.

The separate ``--metadata-only`` mode emits an explicitly IR-only result.
With ``--native-contract-ir`` it compares all seven target callback contracts;
these currently match, but code-generation, linked target acceptance, SCS/x18
instructions and runtime behavior remain unverified by that mode. Native IR
probe/tests emit LLVM text, not target objects or a link.

Transport and validation status
-------------------------------

The frame ioctl preserves the 40-byte ARM64/ARM32 package and supports
queue/dequeue, API connection, buffer IDs, vsync, swap-buffer and FPS reads.
Activity-query20 now reports the real FSTB render lookback in microseconds.
Render-edge-wait21 sleeps interruptibly until a new enabled render update,
with readiness and teardown errors. Both match the inspected32/64-bit native
producer ABI statically, not a loaded-library/device verification.

With FPSGO configured, touch suppression uses the native FSTB activity
lookback plus the separate last-touch interval in milliseconds. Input
callbacks read an atomic timestamp without taking FSTB's sleeping mutex.
With FPSGO absent this gate is compiled out. The parent's reviewed touch
expiry/cancel/init/table fixes remain intact.

Unsupported touch, command-polling, GBE, SBE rescue and AI operations return
an error rather than a success stub. Optional logical-render/timer and xgff dependency helpers
inherited from Earth remain limitations; this is not a port of every
MediaTek performance service.

The following build results describe the earlier port before the optimized
baseline replay; they are not validation of the current merged branch.
Current review/build evidence is recorded separately in
``review-20261222/``.

Historical pre-replay report: component compilation with strict CFI, SCS and MODVERSIONS passes, including
the FPSGO subtree and changed scheduler/QoS objects. A standalone ARM64 LTO
link of the adapted estimator also passes. Inspection finds the expected
estimator CFI type, no FP/SIMD registers, and x18 accesses only for SCS.

That earlier port reported a complete kernel build with both options enabled: ThinLTO
``vmlinux.o``, ``MODPOST``, ``LD vmlinux``, ``SORTEX``, ``Image`` and
``Image.gz`` all complete, and the resulting image contains
``fpsgo_estimator_init``, ``xgf_ko_init`` and ``__cfi_check``. The scheduler
export CRCs and generated task offsets match the reference build.

No on-device activation, frame-time A/B comparison or battery measurement
has been performed. A successful build does not establish smoother frame
delivery or acceptable power use. Device testing must compare against #22
and verify that disabling FPSGO withdraws all votes and trace probes.

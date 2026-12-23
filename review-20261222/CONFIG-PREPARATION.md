> Historical review record: KernelSU and rooted saved configs were later
> removed from this branch. KSU-only build requirements, config paths and
> hashes below describe the earlier integration, not the current tip.
> Current candidate: `config/fpsgo-unrooted.config`; see
> `Documentation/admin-guide/selene-build-configs.rst` for validation limits.

# FPSGO+KSU fourth config candidate — no full build yet

Published candidate: `config/fpsgo-ksu.config`, SHA256
`8f3474394c580650d14e72c3fe722c04242a0c2e1f2409ff2b35fc2b58e9427c`.
Based on the exact approved KSU candidate SHA256
`0e31b46c4c089999bde0a8971790ddc7b64288ebdf54f9b128da7eec5346dedc`.

Two **real** isolated-tree olddefconfig passes produced identical bytes. Only
`CONFIG_MTK_FPSGO_V3=y` and `CONFIG_MTK_FPSGO_XGF_ROCK=y` were added; all4414
baseline symbols unchanged. KSU settings, SUSFS=n, CFI/ThinLTO/SCS/MODVERSIONS,
SELinux/security/thermal/platform features, NR_CPUS8 and LOCALVERSION retained.
Only host Kconfig tools built; no kernel objects/link/source apply or Git mutation.

| Added symbol | All resolved prerequisites |
|---|---|
| MTK_FPSGO_V3 | MTK_PERFORMANCE_MODULE=y, MACH_MT6768=y, CPU_FREQ=y, CPU_FREQ_GOV_SCHEDUTIL=y, UCLAMP_TASK_GROUP=y, SMP=y, TRACING=y |
| MTK_FPSGO_XGF_ROCK | MTK_FPSGO_V3=y, ARM64=y, CFI_CLANG=y, SHADOW_CALL_STACK=y, LTO_CLANG=y |

No new non-FPSGO dependency/select delta. No optional AI/syslimiter/thermal
feature fabricated. Kconfig permits compilation, not runtime activation: the
coordinated controller still starts off, optional GCC/QR/affinity stay off.
Pinned Rock estimator build input remains separately required and hash-checked.

The existing baseline BACKLIGHT_CLASS_DEVICE warning remains: LM3697_SUPPORT=y
selects it with BACKLIGHT_LCD_SUPPORT=n (twice per pass here). No attempt to hide
the warning by disabling a baseline feature or altering dependencies.

Evidence is preserved locally under
`/home/adrish/eternal-final-config-review-20261222/fpsgo-preparation/`: complete
symbol/dependency comparison, input hashes, exact commands and both pass logs.
Those raw local reports are not dependencies of the shipped host-test suite.
The small published fragment/config suffice to review the config delta; final
resolution requires normal make/host tools and pinned compiler, not these logs.

**Merged-source recheck:** after parent started merging `ceea5e002` on the renamed
`eternal-optimised-fpsgo`, two new real olddefconfig passes again produced the
same published SHA256, with exactly the same two additions and all4414 baseline
symbols unchanged. All original Kconfig inputs are byte-identical; the existing
backlight warning persists. Disk-backed evidence is in
`/home/adrish/eternal-final-config-review-20261222/fpsgo-merged-acceptance/config/`.
KSU111-file mapping matches pinned448a87405 and the merge baseline byte-for-byte.
Parent merge review/commit and the separate Next API5 KSU follow-up remain
pending. Recheck after that follow-up; no full-build or activation readiness is
claimed. No full build/package/device here.
Later FPSGO output is boot-ksu only, SUSFS off; serial -j2 only after gates.

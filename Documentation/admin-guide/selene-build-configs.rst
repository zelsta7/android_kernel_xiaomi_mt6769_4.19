Selene pinned test-build configurations
=====================================

KernelSU integration and rooted saved configurations have been removed from
the published branch tips. Their source, configuration and review history remain
available in earlier commits; no history was rewritten. SUSFS and NoMount source
support is retained, but the saved unrooted configuration does not enable SUSFS.

The preserved baseline input is ``review-20261222/config/unrooted.config``:
no KernelSU or SUSFS. Its original bytes and SHA-256 are unchanged::

  ce33bca431870fa2fdacc37b358a86ec00323d4cb1189851d3a42e96029cd409

Use the pinned Android r596125 Clang 22.0.2 toolchain, ThinLTO, enforcing CFI,
shadow call stack and cortex-a55 tuning. Retain thermal limits, SELinux
enforcement and existing frequency tables. Do not enable legacy scheduler/GED
routes merely to satisfy vendor path names.

FPSGO is separate on ``eternal-optimised-fpsgo``. That branch carries an
``fpsgo-unrooted.config`` and matching fragment under ``review-20261222/config``.
The config adds only MTK_FPSGO_V3 and MTK_FPSGO_XGF_ROCK to the preserved
unrooted baseline. It is a derived candidate, not a newly resolved or tested
final build input; rerun olddefconfig with the pinned toolchain before building.
Earlier FPSGO KSU-only configs and their hashes in the review records are
historical and do not describe the current branch tip.

Boot repacks must use only the user's preserved ``Desktop/last`` templates.
Final kernel builds, matching vendor packaging, boot verification and runtime
smoothness/battery/thermal checks remain separate gates. These sources/configs
are test candidates, not a claim of production security, minimum overhead,
bootability or measured performance improvement.

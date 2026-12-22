Selene pinned test-build configurations
=====================================

The three resolved baseline configurations in ``review-20261222/config`` are
preserved build inputs, not evidence of successful final builds or device tests:

* ``unrooted.config``: no KernelSU or SUSFS.
* ``ksu.config``: KernelSU, without SUSFS.
* ``ksu-susfs-retained-profile.config``: KernelSU and the retained Desktop/last
  SUSFS feature selection, with SUSFS logging disabled.

Their SHA-256 hashes, respectively, are::

  ce33bca431870fa2fdacc37b358a86ec00323d4cb1189851d3a42e96029cd409
  0e31b46c4c089999bde0a8971790ddc7b64288ebdf54f9b128da7eec5346dedc
  c252e62d2fba1a5fc428df6a1e5fc4e42ce42e41b5cc5c8028df3703fcfc6dd0

Use the pinned Android r596125 Clang 22.0.2 toolchain, ThinLTO, enforcing CFI,
shadow call stack and cortex-a55 tuning. Do not replace the selected SUSFS
configuration with the earlier minimal-feature candidate or enable legacy
scheduler/GED routes merely to satisfy vendor path names. Retain thermal limits,
SELinux enforcement and existing frequency tables.

FPSGO is separate, KSU-only, on ``eternal-optimised-fpsgo``. Its additional
``review-20261222/config/fpsgo-ksu.config`` enables only MTK_FPSGO_V3 and
MTK_FPSGO_XGF_ROCK relative to the baseline KSU configuration. Compilation does
not prove that its vendor frame-producer chain works or that FPSGO is activated.

Boot repacks must use only the user's preserved ``Desktop/last`` templates.
Final kernel builds, matching vendor packaging, boot verification and runtime
smoothness/battery/thermal checks remain separate gates. These sources/configs
are test candidates, not a claim of production security, minimum overhead,
bootability or measured performance improvement.

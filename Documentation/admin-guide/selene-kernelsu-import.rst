Selene KernelSU source import
============================

The copied ``drivers/kernelsu`` directory matches all 111 files of ``kernel``
at commit ``448a87405593579009d8c8bebc543f7da1d8d469`` from
``https://github.com/zelsta7/KernelSU-manip``, branch ``uapi7-3managers``.
It is not an import of that repository's unrelated ``main`` tip.

The SHA-256 of the complete relative-path-to-file-SHA-256 mapping, encoded as
sorted-key compact JSON without a trailing newline, is::

  f24007724c030272d747b7bdd5e7021243f670a2f67413074cc907085ebc6cc5

The same corrected source is required for baseline KSU, baseline KSU+SUSFS
and the separate FPSGO KSU-only test variant. Configuration differences do
not authorize changing manager trust, actual UID/SELinux checks or UAPI 7.

Validation and limitations
--------------------------

The detached source includes actual-C host regressions for response bounds,
native/compat widths, authorization, manager counts and complete-scan
publication. Its manager-reader tests cover late header/filename short reads
without publishing an incomplete result. These are not device boot tests.

Pointer-only mount-list GETLIST modes 108/201 return ``-EOPNOTSUPP`` because
the existing request has no capacity or snapshot generation. This affects
Baka UAPI-7 optional live mount-list display; add/delete/wipe remain separate.
No unsupported bounded replacement is silently assigned to the existing ABI.

The inspected official signed manager 32767 uses UAPI 7. Inspected released
Next 33355 and Baka 35309 APKs use older APIs and are not made compatible by
their recognized certificates. Unsupported hook-readiness flags remain clear;
actual installation, root access and manager behavior require runtime testing.

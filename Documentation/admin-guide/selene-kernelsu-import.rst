Selene KernelSU source import
============================

The copied ``drivers/kernelsu`` directory matches all 111 files of ``kernel``
at commit ``2c1e95bb7bff5a169494aab7c15499c807959a32`` from
``https://github.com/zelsta7/KernelSU-manip``, branch ``uapi7-3managers``.
It is not an import of that repository's unrelated ``main`` tip.

The SHA-256 of the complete relative-path-to-file-SHA-256 mapping, encoded as
sorted-key compact JSON without a trailing newline, is::

  c67281b175fea1199d29d2cf5ec280318acc72ea45711a9cca853160816cc15c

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

The inspected official signed manager 32767, BakaSU v1.0.0/35341 and KazeSU
v1.0.2/35418 all use UAPI 7 for their compatible common operations. Actual
released APKs and pinned source headers were checked, not just version labels.
Baka35341 retains package ``com.resukisu.resukisu``; its ``org.bakasu.bakasu``
JNI namespace is not its installed applicationId.

Kaze enrollment adds only its exact ``com.kazesu.manager`` package paired with
the verified release certificate, assigned distinct local signature index 3.
Wrong package/certificate pairs reject. Shared profile-v4 layouts, dispatcher,
boot-event and authorization behavior pass targeted host/compiler checks. Root
and manager API responses remain 7; no global version or readiness override.

Kaze-only stealth, extension controls, spoofing, KPM, guard-module and Zygisk
parity are not provided. Unknown requests return honest unsupported errors,
without aliasing UID snapshot/fastbootd requests. Pointer-only GETLIST stays
unsupported. Do not load release GKI guard modules into this non-GKI kernel.

Older Next33355 uses API5 and Baka35309 uses API6. Next compatibility is deferred
by user decision; retained certificate recognition is not compatibility.
Unsupported hook-readiness flags remain clear. Full builds, actual installation,
root access, manager coexistence/removal and behavior still need device tests.

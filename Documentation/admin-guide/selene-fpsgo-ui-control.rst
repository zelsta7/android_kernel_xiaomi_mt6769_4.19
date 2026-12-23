Selene FPSGO PowerHAL UI control
===============================

The optional built-in FPSGO configuration exposes the native signed-TID
command endpoint ``/sys/kernel/fpsgo/fstb/set_ui_ctrl``. Positive TIDs enable
normal FSTB control for that render thread; negative TIDs bypass control.
Enabling normal control preserves an already-active maximum-FPS setting.
This does not enable the global controller, impose a frequency floor or
fabricate frame/activity notifications.

The installed ARM64 PowerHAL calls ``fpsgo_ctrl_render_thread`` with signed
RenderThread IDs and writes this exact path. The reference native FSTB
contract, including a pending zero-buffer record before first render, is in::

  https://github.com/LineageOS/android_kernel_xelex_mt6789/blob/lineage-24.0/drivers/misc/mediatek/performance/fpsgo_v3/fstb/fstb.c

Pending commands bind to the next real queue event for that TID. New records
use the same initialization as normal frames, observer registration waits
for actual queue activity, and normal FSTB idle/global-disable deletion
applies. Existing default control policy is unchanged for other renders.
Zero, INT_MIN, out-of-range TIDs and malformed input are rejected; absent
tasks return ESRCH and allocation failure returns ENOMEM.

The matching FPSGO vendor init must set this endpoint to system:system 0660.
The reviewed loaded vendor policy already permits PowerHAL sysfs_fpsgo
open/write and vendor_init setattr/write; no policy broadening is needed.
Neither root-only test writes nor a policy query prove PowerHAL device
integration, so final boot and live HAL validation remain separate gates.

``review-20261222/test-fstb-ui-ctrl.py`` compiles the actual allocation,
command and queue code with host sanitizer/service doubles. It checks
signed-TID behavior, early commands, next-frame binding, existing max-FPS
preservation, default behavior and failure paths. It is not a kernel
concurrency or hardware test.

SBE rescue ioctl 22 is a different interface. The supplied 6.6 kernel
implements it with additional FBT rescue ownership, normal-boost restore,
frame tracking and timer-rescue exclusion state absent from this topology
port. This UI endpoint does not claim SBE support and does not change ioctl
permissions or silently accept unsupported boost commands.

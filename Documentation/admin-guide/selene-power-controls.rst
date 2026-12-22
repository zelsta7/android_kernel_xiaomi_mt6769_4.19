Selene native power-control interfaces
======================================

These notes describe the reviewed non-FPSGO implementation, not measurements
of a running device. Host tests, target compilation and a successful kernel
link do not establish bootability, frame pacing, energy use or firmware action.

CPU frequency requests
----------------------

``/proc/perfmgr/boost_ctrl/cpu_ctrl/perfserv_freq`` and
``/proc/perfmgr/legacy/perfserv_freq`` accept one ``min max`` pair per
discovered policy. Values are kHz. On Selene the expected order is the
six-little-CPU policy followed by the two-big-CPU policy (policy0/policy6).
Policy indices in this stream are not Linux CPU/policy numbers.

Negative minima release this client's minimum to zero. Nonpositive maxima
release its maximum to the highest table frequency; excessive positive values
are clamped to the table maximum. Inverted effective intervals are rejected
before any request is updated. Writes are serialized, with rollback on failed
updates. This is not an atomic transaction across policies. Other QoS clients,
including thermal constraints, remain independent.

``/proc/powerhal_cpu_ctrl/perfserv_freq`` is a different legacy protocol:
``cpu min max``. Its readback contains one pair per possible core. It does
not accept the policy-pair stream. Vendor access to one alias does not imply
SELinux access to another.

Request setup accepts both nonnegative success results from freq_qos. Failed
initialization unwinds requests and tables before exposing controls. Dynamic
policy removal/enrollment is outside this driver's supported lifetime model.

Touch boost
-----------

The input handler accepts BTN_TOUCH events according to boost_down/boost_up.
QoS operations run on an ordered workqueue, not in the input callback.
One absolute monotonic deadline controls timer expiry and release. Changing
duration affects the next boost, not an already-armed deadline. Disable and
one-shot force-stop discard pending old input without blocking later touches.

The usrtch interface's ``duration`` value is nanoseconds, converted to bounded
milliseconds. The standalone boost_duration control is already milliseconds.
OPP index zero selects the highest table frequency. Per-cluster ``-2`` disables
the target and ``-1`` restores the common touch OPP. Missing/empty discovered
policy tables fail initialization rather than shifting later cluster indices.

``active_time`` is retained for ABI compatibility only in this baseline.
Historical native implementations query FSTB render activity over a lookback
window in microseconds. This baseline has no FSTB provider. Storing/showing the
field is not functional activity gating, and substituting input debounce or
boost duration would not implement that contract.

Schedutil rate limits
---------------------

Each active policy exposes ``sugov_ext/up_rate_limit_us`` and
``sugov_ext/down_rate_limit_us``. Values are unsigned microseconds; zero is
valid. Each direction initially inherits the base governor tunable. Writing
an extension creates an explicit override for only that policy/direction.
Later base writes leave overrides intact. A numeric restoration remains an
override; governor exit/reinitialization clears it. There is no negative reset
ABI. Sysfs removal drains callbacks before policy/tunables are freed.

Legacy schedplus nanosecond controls, schedtune boost and perfmgr prefer-idle
requests are not aliases for these rate limits or for uclamp. The existence
of an exported vendor writer or a command.csv entry does not prove a HAL
resource is registered or invoked. FPSGO support alone does not provide those
legacy scheduler interfaces.

Regression tests
----------------

Standalone host suites live under tools/testing/selftests in
``mediatek_powerhal``, ``mediatek_touch_boost`` and ``mediatek_schedutil``.
They extract production C bodies at test time and use explicitly documented
host API doubles. ASan/UBSan are required; the CPU suite offers optional TSan.
These tests do not replace kernel lockdep/KCSAN, runtime SELinux/DAC checks,
hotplug/governor-switch tests, firmware observation or device frame-time tests.

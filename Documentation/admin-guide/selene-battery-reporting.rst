Selene battery capacity reporting correction
============================================

Evidence (2026-12-23)
---------------------

The owner confirms a physical 6000 mAh pack. Root-authorized reads saved at
``/home/adrish/eternal-live-audit-20261223/granted-root-battery-reads.txt`` show:

* BMS ``resistance_id``: 737000 (the driver's ADC voltage in microvolts,
  despite the sysfs name; not a resistance in ohms).
* Battery and BMS ``charge_full_design``: 5000000 uAh.
* Battery and BMS ``charge_full``: 4927000 uAh; capacity: 47 percent.
* Battery ``charge_counter``: 2350000 uAh.

Existing profile selection maps NVT 492000..544500 uV to ID 0, COSMX
848730..938070 uV to ID 1, and everything else to ID 2. The SWD ID window
686945..759255 uV contains the measured 737000 uV, consistent with the
owner's 6000 mAh pack and the existing fallback profile. This is evidence
for this unit, not independent validation of every fallback/unknown pack.

Commit f696b3408 inverted the reporting mapping. Restore IDs 0/1 to
5000000 uAh and other IDs to 6000000 uAh, using one Selene-only helper for
both design reporters and the nominal SOC-based counter. Counter scaling
is 50000 or 60000 uAh per percent respectively. At 47 percent the corrected
6000 mAh estimate is 2820000 uAh (at 39 percent, 2340000 uAh).

Scope and reproducible test
---------------------------

Run from the source root with Python 3 and a host C compiler::

  python3 scripts/test_selene_battery_reporting.py

``CC`` can select the compiler. An optional source-file argument supports
testing an exported ``mtk_battery.c`` without a full checkout. The test
extracts and compiles the actual helper and all three property case bodies,
including their preprocessor branches, rather than a duplicate formula.
It checks IDs 0..5 and -1 at 0, 1, 39, 47 and 100 percent. Both design
reporters must agree; non-Selene design remains 5020000 uAh and its existing
counter expression is also tested. Unexpected case counts fail extraction.

ADC conversion, profile selection/tables, learned/aged ``charge_full``,
thermal policy and charging behavior are unchanged. The counter remains
a nominal estimate, not a hardware coulomb measurement. This correction
does not establish pack health or promise battery life improvements.
Host fragment tests do not prove a full kernel build, boot, or runtime
success. No corrected image has been flashed or runtime-validated yet;
repeat the sysfs reads after a separately authorized build/boot. Existing
local builds and standalone KernelSU sources are outside this change.

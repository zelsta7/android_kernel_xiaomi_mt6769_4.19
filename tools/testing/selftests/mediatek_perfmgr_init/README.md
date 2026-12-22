# MediaTek perfmgr initialization regression

Run `python3 run.py`. This compiles the current, complete topology/perfmgr/
boost-controller C files with only their include directives replaced by host
mocks. ASan and UBSan are required. Temporary output stays outside the checkout.

Coverage includes every proc creation and topology allocation failure, platform
registration failures (including the initialized reference on failed device add
and a release callback for static device storage), DDR initializer failure
propagation, no NULL-parent ABI
fallback, topology initialization before publication, complete rollback, empty/
invalid clusters, and the actual six-LITTLE/two-big versus interleaved membership.
All five topology show functions run at publication and simulated callback drain;
formatted arguments are evaluated, not discarded by a no-op print macro.
DDR internals have a separate selftest; the DDR initializer here is fault-injected.

The mocks do not prove kernel proc callback draining, driver probe timing,
lockdep, device boot, policy lifecycle, or runtime energy/frame-time behavior.

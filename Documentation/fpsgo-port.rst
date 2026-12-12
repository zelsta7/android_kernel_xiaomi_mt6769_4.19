Selene FPSGO development branch
==============================

The port starts from main-eternal commit
3f2cafa10cc89148cfdc80065ff65ba4f157afa6. The donor is Xiaomi's Earth
Android S release, MiCode/Xiaomi_Kernel_OpenSource commit
42825e29c289447816d10d53f07220ba2833b39d (Linux 4.19.191).

The imported fpsgo_v3_topology directory is the implementation selected by
the donor's CONFIG_MACH_MT6768 build. Original MediaTek copyright and license
headers are retained. The matching ioctl transport and public FPSGO header
are imported alongside it.

This branch is experimental. Importing the sources does not establish a
working or safe controller. The current kernel uses newer CPU frequency QoS,
scheduler uclamp and PM QoS interfaces; those require explicit adapters.
The vendor XGF estimator also requires a separately validated binary ABI.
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

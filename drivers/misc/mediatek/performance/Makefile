# Copyright (C) 2017 MediaTek Inc.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#

subdir-ccflags-y += -I$(srctree)/drivers/misc/mediatek/performance/perf_ioctl/ \
		    -I$(srctree)/drivers/misc/mediatek/performance/include/ \
		    -I$(srctree)/drivers/misc/mediatek/base/power/include/ \
		    -I$(srctree)/drivers/misc/mediatek/include/

ifeq ($(CONFIG_MTK_FPSGO_V3),y)
subdir-ccflags-y += -I$(srctree)/drivers/misc/mediatek/include/mt-plat/
endif

ifeq ($(CONFIG_MACH_MT6739),y)
subdir-ccflags-y += -DMTK_MT6739_MTK_CPU_FREQ
endif

obj-y += perfmgr_main.o
obj-y += base/
obj-y += touch_boost/
obj-y += powerhal_cpu_ctrl/

#ifeq (,$(findstring mt8,$(CONFIG_MTK_PLATFORM)))
obj-y += boost_ctrl/
#endif

obj-$(CONFIG_MTK_FPSGO_V3) += perf_ioctl/
obj-$(CONFIG_MTK_FPSGO_V3) += fpsgo_v3_topology/

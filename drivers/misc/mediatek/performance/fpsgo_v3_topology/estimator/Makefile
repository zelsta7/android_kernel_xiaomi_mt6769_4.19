# SPDX-License-Identifier: GPL-2.0
# Original input stays outside the source tree; the preparation step pins its hash.
ifeq ($(strip $(FPSGO_ROCK_ESTIMATOR)),)
$(error CONFIG_MTK_FPSGO_XGF_ROCK needs FPSGO_ROCK_ESTIMATOR; see Documentation/fpsgo-port.rst)
endif

obj-y += fpsgo_estimator.o rock_xgf.o
ccflags-y += -I$(src)/../fbt/include/

quiet_cmd_fpsgo_estimator = XGF-IR  $@
      cmd_fpsgo_estimator = python3 $(srctree)/scripts/fpsgo-prepare-estimator.py \
	--input $(FPSGO_ROCK_ESTIMATOR) --output $@

$(obj)/rock_xgf.o: $(FPSGO_ROCK_ESTIMATOR) \
	$(srctree)/scripts/fpsgo-prepare-estimator.py \
	$(srctree)/scripts/fpsgo-adapt-estimator.cpp FORCE
	$(call if_changed,fpsgo_estimator)

targets += rock_xgf.o

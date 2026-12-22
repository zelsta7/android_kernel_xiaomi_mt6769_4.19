# SPDX-License-Identifier: GPL-2.0
# Standalone host tests: no kernel build tree or cross compiler required.
PYTHON ?= python3
HOSTCC ?= cc

.PHONY: all run_tests
all: run_tests

run_tests:
	$(PYTHON) run.py --cc "$(HOSTCC)"

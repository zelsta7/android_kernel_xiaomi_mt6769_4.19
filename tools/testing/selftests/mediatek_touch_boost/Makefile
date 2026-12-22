# SPDX-License-Identifier: GPL-2.0
PYTHON ?= python3

.PHONY: all run_tests tsan clean

# The runner compiles its host executable in a temporary directory.
all:

run_tests:
	$(PYTHON) $(CURDIR)/run.py $(if $(BASELINE),--baseline $(BASELINE))

tsan:
	$(PYTHON) $(CURDIR)/run.py --tsan $(if $(BASELINE),--baseline $(BASELINE))

clean:

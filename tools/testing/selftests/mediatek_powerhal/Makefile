# SPDX-License-Identifier: GPL-2.0
# Standalone host tests: deliberately not part of the global selftests build.
.PHONY: all run_tests tsan

all: run_tests

run_tests:
	bash ./run.sh

tsan:
	bash ./run.sh --tsan

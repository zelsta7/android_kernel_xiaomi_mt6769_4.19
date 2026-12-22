#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
keep=0
tsan=0
for arg in "$@"; do
	case "$arg" in
		--keep) keep=1 ;;
		--tsan) tsan=1 ;;
		--help)
			printf 'Usage: bash %s [--keep] [--tsan]\n' "$0"
			exit 0 ;;
		*) printf 'Unknown option: %s\n' "$arg" >&2; exit 2 ;;
	esac
done

temp_parent=${TMPDIR-/tmp}
if [[ ! ${TMPDIR+x} && -d /tmp/opencode ]]; then
	temp_parent=/tmp/opencode
fi
out=$(mktemp -d "$temp_parent/mediatek-powerhal.XXXXXXXX")
cleanup()
{
	status=$?
	if (( keep || status )); then
		printf 'Host test output retained: %s\n' "$out"
	else
		rm -rf -- "$out"
	fi
}
trap cleanup EXIT
results="$out/results.txt"
log()
{
	printf '%s\n' "$*" | tee -a "$results"
}
run_logged()
{
	"$@" 2>&1 | tee -a "$results"
}

hostcc=${HOSTCC:-cc}
flags=(-std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter
	-Wno-sign-compare -Wno-unused-function -fno-omit-frame-pointer -pthread)
log 'MediaTek powerhal host extraction regression (not a kernel/hardware test)'
run_logged uname -srmo
run_logged "$hostcc" --version
run_logged python3 "$here/extract.py" --output "$out"
run_logged cat "$out/source-sha256.txt"

# Sanitizer failures must exit nonzero; UBSan otherwise recovers by default.
export ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}halt_on_error=1:detect_leaks=1:exitcode=1"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:+$UBSAN_OPTIONS:}halt_on_error=1:print_stacktrace=1:exitcode=1"
export LSAN_OPTIONS="${LSAN_OPTIONS:+$LSAN_OPTIONS:}exitcode=1"
log 'Building required ASan/UBSan harness'
run_logged "$hostcc" "${flags[@]}" -fsanitize=address,undefined \
	-fno-sanitize-recover=all -I "$out" "$here/harness.c" -o "$out/phcc-asan"
run_logged "$out/phcc-asan"
log 'PASS required ASan/UBSan suite'

if (( !tsan )); then
	log 'SKIP optional TSan: not requested (use --tsan)'
	exit 0
fi

# Probe the optional compiler/runtime before interpreting a harness failure.
printf 'int main(void) { return 0; }\n' > "$out/tsan-probe.c"
if ! "$hostcc" "${flags[@]}" -fsanitize=thread "$out/tsan-probe.c" \
	-o "$out/tsan-probe" > "$out/tsan-probe.log" 2>&1; then
	run_logged cat "$out/tsan-probe.log"
	log 'SKIP optional TSan: compiler does not support the required runtime'
	exit 0
fi
if ! "$out/tsan-probe" >> "$out/tsan-probe.log" 2>&1; then
	run_logged cat "$out/tsan-probe.log"
	log 'SKIP optional TSan: runtime probe cannot run on this host'
	exit 0
fi
export TSAN_OPTIONS="${TSAN_OPTIONS:+$TSAN_OPTIONS:}halt_on_error=1:exitcode=66"
log 'Building optional TSan harness'
run_logged "$hostcc" "${flags[@]}" -fsanitize=thread \
	-I "$out" "$here/harness.c" -o "$out/phcc-tsan"
if "$out/phcc-tsan" > "$out/tsan-results.txt" 2>&1; then
	run_logged cat "$out/tsan-results.txt"
	log 'PASS optional TSan suite'
else
	status=$?
	run_logged cat "$out/tsan-results.txt"
	if grep -q '^FATAL: ThreadSanitizer: unexpected memory mapping' "$out/tsan-results.txt"; then
		log 'SKIP optional TSan: runtime address-space mapping unsupported on this host'
	else
		log "FAIL optional TSan harness (exit $status)"
		exit "$status"
	fi
fi

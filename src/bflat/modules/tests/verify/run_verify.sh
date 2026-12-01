#!/bin/bash
# CBMC proofs: the bump-allocator bounds properties (verify_alloc.c), and the
# bit facts that the modules' WP proofs take as given (verify_bits.c).
#
# --bounds-check/--pointer-check turn the header write into a checked
# operation: the historic pointer-underflow shows up as a bounds violation
# here, not just a failed functional assert. Unsigned wrap checks stay OFF
# on purpose - the allocator detects overflow BY wrapping (guards like
# `req + 8 < req`), which is defined C the proof must not flag.
#
# Copyright (C) 2026 Demerzel Solutions Limited (Nethermind)

set -u

VERIFY_DIR="$(cd "$(dirname "$0")" ; pwd -P)"
CBMC="${CBMC:-cbmc}"

command -v "${CBMC}" > /dev/null 2>&1 || {
	echo "error: cbmc not found (apt install cbmc)" >&2
	exit 1
}

CHECKS="--bounds-check --pointer-check --pointer-overflow-check --div-by-zero-check"

failures=0
for proof in verify_alloc.c:harness_malloc verify_alloc.c:harness_aligned \
		verify_bits.c:harness_round_down_8_32 verify_bits.c:harness_round_down_8_64 \
		verify_bits.c:harness_round_up_8_32 verify_bits.c:harness_round_up_8_64 \
		verify_bits.c:harness_pow2_round_down_32 verify_bits.c:harness_pow2_round_down_64 ; do
	file=${proof%%:*}
	fn=${proof##*:}
	echo "== cbmc ${file} ${fn}"
	# Capture, then print: piping into tail would hide cbmc's exit code
	# behind tail's, turning proof failures into green runs.
	log="$(mktemp)"
	if ${CBMC} "${VERIFY_DIR}/${file}" --function "${fn}" \
			${CHECKS} > "${log}" 2>&1 ; then
		grep -E "VERIFICATION" "${log}" || tail -3 "${log}"
	else
		echo "PROOF FAILED (${fn}):"
		grep -E "FAILURE|VERIFICATION|error" "${log}" | head -20
		failures=$((failures + 1))
	fi
	rm -f "${log}"
done

if [ "${failures}" != "0" ] ; then
	echo "cbmc: ${failures} harness(es) FAILED"
	exit 1
fi
echo "cbmc: all proofs hold"
exit 0

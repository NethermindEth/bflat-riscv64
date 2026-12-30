#!/bin/sh
# Starts compiler-tests of bflat-ts with a bflat image and waits for it.
# The run is in bflat-ts, with its own secrets: this repository gives only the
# image. GH_TOKEN must be allowed to start workflows of bflat-ts.
#
# Usage: run-bflat-ts.sh <image> [<test>]
# With a test, every test of the run must pass (require_pass).
# BFLAT_RISCV32_IMAGE, when set, is the image for the riscv32 target.
# BFLAT_TS_PART, when set, is the part of the suite to run instead of all of it.
set -eu

image=$1
test=${2:-}

set -- -f ref=main -F return_run_details=true -f "inputs[bflat_image]=$image"
# The riscv32 image, for the Airbender target; bflat-ts takes its own default
# without it.
if [ -n "${BFLAT_RISCV32_IMAGE:-}" ]; then
    set -- "$@" -f "inputs[bflat_riscv32_image]=$BFLAT_RISCV32_IMAGE"
fi
if [ -n "$test" ]; then
    set -- "$@" -f "inputs[test]=$test" -f "inputs[require_pass]=true"
fi
part=${BFLAT_TS_PART:-}
if [ -n "$part" ]; then
    set -- "$@" -f "inputs[part]=$part"
fi
what=${test:-${part:+part $part}}
run=$(gh api -X POST repos/NethermindEth/bflat-ts/actions/workflows/compiler-tests.yml/dispatches \
    "$@" --jq .workflow_run_id)
[ -n "$run" ]

url=https://github.com/NethermindEth/bflat-ts/actions/runs/$run
echo "bflat-ts${what:+ ($what)}: $url"
echo "bflat-ts${what:+ ($what)}: $url" >> "$GITHUB_STEP_SUMMARY"

# The run's API pages lag behind the dispatch: right after it, and now and
# then later, they answer 404 or fail for a while. Every query is retried
# until the run answers, and the watch is restarted until the run is over,
# so that only the run's own conclusion decides the result.
query() {
    tries=0
    until gh run view "$run" -R NethermindEth/bflat-ts --json "$1" --jq ".$1" 2> /dev/null; do
        tries=$((tries + 1))
        if [ "$tries" -ge 30 ]; then
            echo "bflat-ts run $run did not answer for 15 minutes" >&2
            return 1
        fi
        sleep 30
    done
}

query status > /dev/null
watches=0
while [ "$(query status)" != completed ]; do
    watches=$((watches + 1))
    if [ "$watches" -gt 20 ]; then
        echo "gh run watch of bflat-ts run $run failed 20 times" >&2
        exit 1
    fi
    gh run watch "$run" -R NethermindEth/bflat-ts --interval 60 > /dev/null || sleep 30
done

conclusion=$(query conclusion)
echo "conclusion: $conclusion"
[ "$conclusion" = success ]

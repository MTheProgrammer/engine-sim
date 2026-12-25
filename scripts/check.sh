#!/usr/bin/env bash
# The checks a change has to pass, on macOS or Linux: builds and runs every test in release (the application's hidden
# run and the licence check among them), and the simulator's and the standalone tests under AddressSanitizer and
# UndefinedBehaviorSanitizer. The parts run at the same time; what fails is printed, whole logs are in build/check/.
# Exit 0 when all pass. (CI also builds with g++ and MSVC, which this does not.)
# It checks the repository it is run in, which need not be the one it is in: a copy can check any branch.
# The application's test opens a hidden window: on Linux without a display (SSH, a container), run
#   xvfb-run -a -s "-screen 0 1920x1080x24" scripts/check.sh
set -u
cd "$(git rev-parse --show-toplevel)" || exit 1
LOGS=$PWD/build/check
mkdir -p "$LOGS"
CORES=$(getconf _NPROCESSORS_ONLN)
JOBS=$(( CORES / 2 > 0 ? CORES / 2 : 1 ))

PARSERS=()
if [ "$(uname)" = Darwin ]; then  # the system's Bison and flex are too old; Homebrew's are not on the PATH
    PARSERS=("-DBISON_EXECUTABLE=$(brew --prefix bison)/bin/bison" "-DFLEX_EXECUTABLE=$(brew --prefix flex)/bin/flex"
             "-DFLEX_INCLUDE_DIR=$(brew --prefix flex)/include")
elif [ -z "${CXX:-}" ]; then
    export CXX=clang++  # the script compiler does not compile with GCC
fi

# part NAME FOLDER PRESET JOBS [CMAKE_ARGUMENT...]
part() {
    local name=$1 folder=$2 preset=$3 jobs=$4 log=$LOGS/$1.log
    shift 4
    if (cd "$folder" && cmake --preset "$preset" "$@" && cmake --build --preset "$preset" -j "$jobs" \
            && ctest --preset "$preset" --no-tests=error -j "$jobs") > "$log" 2>&1; then
        echo "pass  $name: $(grep 'tests passed' "$log")"
    else
        echo "FAIL  $name (build/check/$name.log)"
        grep -E "error:|Error|No tests were found|FAILED|Failure|\*\*\*|runtime error|Sanitizer" "$log" | head -20
        return 1
    fi
}

pids=()
part application . release "$JOBS" ${PARSERS[@]+"${PARSERS[@]}"} & pids+=($!)
part simulator-asan tools/engine_render asan "$JOBS" -DENGINE_SIM_WERROR=ON ${PARSERS[@]+"${PARSERS[@]}"} & pids+=($!)
part turbo-asan tools/turbo_test asan 1 -DENGINE_SIM_WERROR=ON & pids+=($!)
part convolution-asan tools/convolution_test asan 1 -DENGINE_SIM_WERROR=ON & pids+=($!)
failed=0
for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
exit $failed

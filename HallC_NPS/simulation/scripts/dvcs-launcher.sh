#!/bin/sh
set -eu

# Resolve symlinks and PATH invocation without depending on the caller's cwd.
launcher=$(readlink -f -- "$0")
prefix=${launcher%/bin/DVCS}
assets="$prefix/share/geant4_simc"

# NPS_SOFT reads its data path during shared-library initialization.
export NPS_SOFT="${NPS_SOFT:-$assets}"
export DVCS_MACRO_DIR="$assets/macros"
export LD_LIBRARY_PATH="$prefix/lib/geant4_simc${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$prefix/libexec/DVCS" "$@"

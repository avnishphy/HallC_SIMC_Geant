#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SELF="${SCRIPT_DIR}/$(basename "${BASH_SOURCE[0]}")"
NPS_SOFT_DIR="${SCRIPT_DIR}/NPS_SOFT"
CONFIG_NAME="simc_configuration.csv"
DEFAULT_CONFIG="/work/hallc/nps/singhav/nps_analysis/pi0_analysis/root_analysis_env_main/config/${CONFIG_NAME}"

load_environment() {
  if ! type module >/dev/null 2>&1; then
    # Batch shells may not initialize Environment Modules automatically.
    source /usr/share/Modules/init/bash
  fi
  module purge
  module use /group/halla/modulefiles
  module load geant4/11.2.1
  module load root/6.30.04
}

print_replay_scope() {
  cat <<'EOF'
Replay mode selects clustering and centroid reconstruction.
  wf    : W0=3.6 and the 2.15 cm waveform grid.
  pass2 : W0=4.0 and the 2.16 cm HCANA grid.
  avnish_wf_calibrated : WF seed and growth rules, W0=3.6, scale=1.022, 2.15 cm grid.
All modes use zero-time deposits, the same energy multiplier and the
surveyed physical NPS face distance from simc_configuration.csv.
EOF
}

# Worker mode: SWIF stages one SIMC file, one runtime tar, and the frozen script.
if [[ "${1:-}" == "--run-one" ]]; then
  [[ $# -eq 9 || $# -eq 11 || $# -eq 12 ]] || {
    echo "Expected eight worker arguments, optional SIMC/ROOT provenance paths and optional shared PDF path" >&2; exit 2;
  }
  runtime_tar="${PWD}/$2"
  simc_file="${PWD}/$3"
  run_number="$4"
  events="$5"
  tree_name="$6"
  output_file="${PWD}/$7"
  report_file="${output_file%.root}.pdf"
  replay_mode="$8"
  geometry="$9"
  provenance=()
  checkpoint=()
  if [[ $# -ge 11 ]]; then
    provenance=(--simc-origin "${10}" --output-label "${11}")
  fi
  if [[ $# -eq 12 ]]; then
    planned_root="${11}"
    shared_pdf="${12}"
    [[ "${planned_root}" == /*.root && "${shared_pdf}" == "${planned_root%.root}.in-progress.pdf" ]] || {
      echo "Worker shared checkpoint must be the planned same-stem .in-progress.pdf" >&2; exit 2;
    }
    checkpoint=(--checkpoint-output "${shared_pdf}")
  fi
  [[ "${replay_mode}" == wf || "${replay_mode}" == pass2 || "${replay_mode}" == avnish_wf_calibrated ]] || {
    echo "Worker requires a valid replay mode" >&2; exit 2;
  }

  tar -xzf "${runtime_tar}" -C "${PWD}"
  runtime="${PWD}/geant4_runtime"
  [[ -x "${runtime}/bin/DVCS" ]] || { echo "Runtime missing DVCS executable" >&2; exit 20; }
  [[ -s "${simc_file}" ]] || { echo "Missing SIMC input: ${simc_file}" >&2; exit 21; }
  IFS= read -r original_config < "${runtime}/config/SOURCE_PATH.txt"
  staged_config="${runtime}/config/${CONFIG_NAME}"
  echo "Geant settings source (simc_configuration.csv): ${original_config}"
  echo "Staged simc_configuration.csv used by DVCS: ${staged_config}"
  (cd "${runtime}/config" && sha256sum -c SHA256SUMS)

  load_environment
  export NPS_SOFT="${runtime}/NPS_SOFT"
  export LD_LIBRARY_PATH="${NPS_SOFT}:${LD_LIBRARY_PATH:-}"

  "${runtime}/bin/DVCS" "${simc_file}" "${tree_name}" "${events}" "${output_file}" \
    --batch --replay-mode "${replay_mode}" --config-file "${staged_config}" \
    --config-origin "${original_config}" --run "${run_number}" --geometry "${geometry}" \
    "${provenance[@]}" "${checkpoint[@]}"

  [[ -s "${output_file}" ]] || { echo "DVCS produced no ROOT output" >&2; exit 22; }
  root_listing="$(rootls -t "${output_file}")"
  grep -qE '^TTree .* nerd;' <<< "${root_listing}" || {
    echo "ROOT output missing tree nerd" >&2; exit 23;
  }
  [[ -s "${report_file}" && "$(head -c 5 -- "${report_file}")" == "%PDF-" ]] || {
    echo "DVCS produced no valid companion PDF: ${report_file}" >&2; exit 24;
  }
  exit 0
fi

usage() {
  cat <<'EOF'
Usage: submit_geant4_swif2.sh [options]

  --kin all|KIN          Master setting (all its geometries), or an exact geometry
                         token if it is not a master setting (default: all)
  --geometry NAME        Select exactly one simc_geometry, e.g. KinC_x36_2p
  --run RUN              Select exact run in an inclusive CSV range
  --channel all|CHANNEL  all, excl, delta, or sidis (default: all)
  --replay-mode MODE     wf, pass2 or avnish_wf_calibrated (required off-terminal)
  --avnish_wf_calibrated Shortcut for --replay-mode avnish_wf_calibrated
  --workflow NAME        SWIF workflow name (default: timestamped)
  --input-dir DIR        Override directory of CSV-listed SIMC ROOT files
  --config FILE          simc_configuration.csv path (default printed below)
  --output-dir DIR       Final output base; channel subdirectories are created
  --events N             Events per input; -1 means all (default: -1)
  --tree NAME            SIMC tree name (default: h10)
  --tar FILE             Runtime tar destination
  --ram SIZE             Per-job RAM (default: 4g)
  --disk SIZE            Per-job scratch (default: 12g)
  --time TIME            Per-job limit (default: 24h)
  --dry-run              Reserve a workflow name and build snapshots without SWIF submission
EOF
  printf 'Default Geant settings CSV: %s\n' "${DEFAULT_CONFIG}"
  print_replay_scope
}

workflow="nps_geant4_$(date +%Y%m%d_%H%M%S)"
kin_arg="all"
geometry_arg=""
run_arg=""
channel_arg="all"
replay_mode=""
input_dir=""
config_file="${DEFAULT_CONFIG}"
output_dir=""
runtime_tar=""
events="-1"
tree_name="h10"
ram="4g"
disk="12g"
time_limit="24h"
dry_run=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --workflow|--kin|--geometry|--run|--channel|--replay-mode|--input-dir|--config|--output-dir|--events|--tree|--tar|--ram|--disk|--time)
      [[ $# -ge 2 && -n "$2" && "$2" != --* ]] || { echo "$1 requires a value" >&2; exit 2; } ;;
  esac
  case "$1" in
    --workflow) workflow="$2"; shift 2 ;;
    --kin) kin_arg="$2"; shift 2 ;;
    --geometry) geometry_arg="$2"; shift 2 ;;
    --run) run_arg="$2"; shift 2 ;;
    --channel) channel_arg="${2,,}"; shift 2 ;;
    --replay-mode|--avnish_wf_calibrated)
      [[ -z "${replay_mode}" ]] || { echo "Select only one replay mode" >&2; exit 2; }
      if [[ "$1" == --replay-mode ]]; then
        replay_mode="$2"; shift 2
      else
        replay_mode=avnish_wf_calibrated; shift
      fi ;;
    --input-dir) input_dir="$2"; shift 2 ;;
    --config) config_file="$2"; shift 2 ;;
    --output-dir) output_dir="$2"; shift 2 ;;
    --events) events="$2"; shift 2 ;;
    --tree) tree_name="$2"; shift 2 ;;
    --tar) runtime_tar="$2"; shift 2 ;;
    --ram) ram="$2"; shift 2 ;;
    --disk) disk="$2"; shift 2 ;;
    --time) time_limit="$2"; shift 2 ;;
    --dry-run) dry_run=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
  esac
done

if [[ -z "${replay_mode}" && -t 0 ]]; then
  echo "Geant settings (simc_configuration.csv): ${config_file}"
  print_replay_scope
  read -r -p "Select NPS replay mode [wf/pass2/avnish_wf_calibrated]: " replay_mode || exit 2
fi
case "${replay_mode}" in
  wf|pass2|avnish_wf_calibrated) ;;
  *) echo "Select wf, pass2 or avnish_wf_calibrated" >&2; exit 2 ;;
esac
[[ "${workflow}" =~ ^[A-Za-z0-9][A-Za-z0-9_-]*$ ]] || {
  echo "Invalid workflow name: ${workflow}" >&2; exit 2;
}
[[ "${events}" =~ ^(-1|[1-9][0-9]*)$ ]] || {
  echo "--events must be -1 or a positive integer" >&2; exit 2;
}
if [[ -n "${run_arg}" ]]; then
  [[ "${run_arg}" =~ ^[1-9][0-9]{0,9}$ ]] && (( run_arg <= 2147483647 )) || {
    echo "--run must be a positive run number" >&2; exit 2;
  }
fi
[[ "${kin_arg}" =~ ^[A-Za-z0-9][A-Za-z0-9_-]*$ &&
   ( -z "${geometry_arg}" || "${geometry_arg}" =~ ^[A-Za-z0-9][A-Za-z0-9_-]*$ ) ]] || {
  echo "--kin and --geometry require kinematic tokens" >&2; exit 2;
}
if [[ -n "${input_dir}" ]]; then
  [[ -d "${input_dir}" ]] || { echo "Missing input directory: ${input_dir}" >&2; exit 3; }
  input_dir="$(readlink -f "${input_dir}")"
fi
[[ "${config_file}" == /* ]] || config_file="${PWD}/${config_file}"
[[ -f "${config_file}" ]] || {
  echo "Missing Geant settings (simc_configuration.csv): ${config_file}" >&2; exit 3;
}
[[ "${config_file}" != *$'\n'* && "${config_file}" != *$'\r'* ]] || {
  echo "Invalid settings CSV path" >&2; exit 3;
}
output_dir="$(readlink -m "${output_dir:-/volatile/hallc/nps/${USER}/geant4_simc/${workflow}}")"
runtime_tar="${runtime_tar:-/group/nps/${USER}/swif_inputs/${workflow}_geant4_runtime.tar.gz}"
log_dir="${NPS_GEANT4_LOG_BASE:-/farm_out/${USER}/geant4_simc}/${workflow}"
state_dir="${NPS_GEANT4_PLAN_STATE:-/group/nps/${USER}/swif_inputs/.geant4-plan-state}"

case "${channel_arg}" in
  all|excl|delta|sidis) ;;
  *) echo "Unknown channel: ${channel_arg}" >&2; exit 2 ;;
esac

# A private scratch copy freezes settings and the worker script before planning.
tmp_dir="$(mktemp -d /tmp/nps_geant4_swif.XXXXXX)"
receipt="${tmp_dir}/reservations"
archive_stage=""
published=()
keep_workflow=0
keep_paths=0
cleanup() {
  if (( ! keep_workflow )); then
    if (( ${#published[@]} )); then rm -f -- "${published[@]}"; fi
  fi
  if [[ -s "${receipt}" ]]; then
    mapfile -t reservations < "${receipt}"
    if (( ! keep_paths )); then rm -f -- "${reservations[@]:1}"; fi
    if (( ! keep_workflow )); then rmdir -- "${reservations[0]}"; fi
  fi
  if [[ -n "${archive_stage}" ]]; then rm -rf -- "${archive_stage}"; fi
  rm -rf -- "${tmp_dir}"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

runtime="${tmp_dir}/geant4_runtime"
staged_soft="${tmp_dir}/NPS_SOFT"
mkdir -p "${runtime}/bin" "${runtime}/NPS_SOFT/initdata" "${runtime}/config" "${staged_soft}/initdata" "${staged_soft}/trigger"
staged_config="${runtime}/config/${CONFIG_NAME}"
cp -- "${config_file}" "${staged_config}"
cp -- "${SELF}" "${tmp_dir}/worker.sh"
printf '%s\n' "${config_file}" > "${runtime}/config/SOURCE_PATH.txt"
(cd "${runtime}/config" && sha256sum "${CONFIG_NAME}" > SHA256SUMS)

job_plan="${runtime}/JOBS.tsv"
ranges="${tmp_dir}/assigned_ranges.tsv"
selection_args=()
if [[ -n "${input_dir}" ]]; then selection_args+=(--input-dir "${input_dir}"); fi
if [[ -n "${run_arg}" ]]; then selection_args+=(--run "${run_arg}"); fi
runtime_tar="$(python3 "${SCRIPT_DIR}/HallC_NPS/simulation/scripts/swif_plan.py" \
  --config "${config_file}" --frozen-config "${staged_config}" --script "${SELF}" \
  --archive "${runtime_tar}" --logs "${log_dir}" --state "${state_dir}" \
  --output-dir "${output_dir}" --workflow "${workflow}" --job-plan "${job_plan}" \
  --ranges "${ranges}" --receipt "${receipt}" --kin "${kin_arg}" \
  --geometry "${geometry_arg}" --channel "${channel_arg}" "${selection_args[@]}")"
log_dir="$(realpath -m -- "${log_dir}")"
worker_snapshot="${runtime_tar}.worker.sh"
mkdir -p -- "$(dirname "${runtime_tar}")"
archive_stage="$(mktemp -d "$(dirname "${runtime_tar}")/.geant-runtime.XXXXXXXX")"
tar_tmp="${archive_stage}/runtime.tar.gz"

job_names=()
job_inputs=()
job_runs=()
job_geometries=()
job_outputs=()
job_reports=()
while IFS=$'\t' read -r job run geometry channel input output report; do
  job_names+=("${job}")
  job_inputs+=("${input}")
  job_runs+=("${run}")
  job_geometries+=("${geometry}")
  job_outputs+=("${output}")
  job_reports+=("${report}")
done < <(tail -n +2 "${job_plan}")

echo "Geant settings source (simc_configuration.csv): ${config_file}"
# Build all reconstruction products in scratch. Copy only build inputs and
# the explicit runtime data list to avoid old binaries and local credentials.
for source in "${NPS_SOFT_DIR}"/*.h "${NPS_SOFT_DIR}"/*.cxx \
              "${NPS_SOFT_DIR}"/{Makefile,rules.make,TDVCSGlobal2h}; do
  case "${source}" in *Dict.cxx|*Dict.h) continue ;; esac
  cp -- "${source}" "${staged_soft}/"
done
cp -- "${NPS_SOFT_DIR}/trigger/triggermap.h" "${staged_soft}/trigger/"
while IFS= read -r data; do
  source="${NPS_SOFT_DIR}/initdata/${data}"
  [[ "${data}" =~ ^[A-Za-z0-9_.-]+$ && -f "${source}" && ! -L "${source}" ]] || {
    echo "Invalid NPS_SOFT runtime data file: ${source}" >&2; exit 6;
  }
  cp -- "${source}" "${staged_soft}/initdata/"
  cp -- "${source}" "${runtime}/NPS_SOFT/initdata/"
done < "${NPS_SOFT_DIR}/runtime-initdata.txt"

load_environment
make -C "${staged_soft}" -j "${NPS_GEANT4_BUILD_JOBS:-8}" biglib
cmake -S "${SCRIPT_DIR}" -B "${tmp_dir}/build" \
  -DNPS_SOFT_ROOT="${staged_soft}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${tmp_dir}/build" --parallel "${NPS_GEANT4_BUILD_JOBS:-8}"
cp "${tmp_dir}/build/DVCS" "${runtime}/bin/"

# Confirm the preflight CSV interpretation against the production parser.
NPS_SOFT="${staged_soft}" LD_LIBRARY_PATH="${staged_soft}:${LD_LIBRARY_PATH:-}" \
  "${runtime}/bin/DVCS" --list-config --config-file "${staged_config}" > "${tmp_dir}/dvcs_ranges.tsv"
cmp -- "${ranges}" "${tmp_dir}/dvcs_ranges.tsv" || {
  echo "SWIF preflight and DVCS parsed different settings; no runtime published." >&2; exit 6;
}

cp "${staged_soft}"/{libDVCS.so,libTDVCSGlobal2.so} "${runtime}/NPS_SOFT/"
cp "${staged_soft}"/*_rdict.pcm "${runtime}/NPS_SOFT/"

git_dirty=no
[[ -z "$(git -C "${SCRIPT_DIR}" status --porcelain)" ]] || git_dirty=yes
printf 'built_utc=%s\ngit_commit=%s\ngit_dirty=%s\n' \
  "$(date -u +%Y-%m-%dT%H:%M:%SZ)" \
  "$(git -C "${SCRIPT_DIR}" rev-parse HEAD)" \
  "${git_dirty}" \
  > "${runtime}/BUILD_INFO.txt"

runtime_libs="$(LD_LIBRARY_PATH="${runtime}/NPS_SOFT:${LD_LIBRARY_PATH:-}" ldd "${runtime}/bin/DVCS")"
if grep -q 'not found' <<< "${runtime_libs}"; then
  echo "Runtime executable has unresolved shared libraries" >&2
  printf '%s\n' "${runtime_libs}" >&2
  exit 6
fi

tar -C "${tmp_dir}" -czf "${tar_tmp}" geant4_runtime
gzip -t "${tar_tmp}"
tar_contents="$(tar -tzf "${tar_tmp}")"
for required in \
  geant4_runtime/bin/DVCS \
  geant4_runtime/NPS_SOFT/libDVCS.so \
  geant4_runtime/NPS_SOFT/libTDVCSGlobal2.so \
  geant4_runtime/NPS_SOFT/initdata/calogeom.txt \
  geant4_runtime/JOBS.tsv \
  geant4_runtime/config/SOURCE_PATH.txt \
  geant4_runtime/config/SHA256SUMS \
  "geant4_runtime/config/${CONFIG_NAME}"; do
  grep -Fxq "${required}" <<< "${tar_contents}" || {
    echo "Runtime tar missing ${required}" >&2; exit 6;
  }
done
tar -xOf "${tar_tmp}" "geant4_runtime/config/${CONFIG_NAME}" | cmp - "${staged_config}"
cp -- "${tmp_dir}/worker.sh" "${archive_stage}/worker.sh"
hash="$(sha256sum "${tar_tmp}")"
printf '%s  %s\n' "${hash%% *}" "${runtime_tar}" > "${archive_stage}/runtime.sha256"
chmod 0444 "${tar_tmp}" "${archive_stage}/worker.sh" "${archive_stage}/runtime.sha256"
# Hard link on the destination filesystem atomically publishes a complete
# artifact and fails if another file appeared at the name.
ln -T -- "${archive_stage}/worker.sh" "${worker_snapshot}"
published+=("${worker_snapshot}")
ln -T -- "${archive_stage}/runtime.sha256" "${runtime_tar}.sha256"
published+=("${runtime_tar}.sha256")
ln -T -- "${tar_tmp}" "${runtime_tar}"
published+=("${runtime_tar}")
keep_workflow=1

echo "Runtime: ${runtime_tar}"
echo "Frozen worker: ${worker_snapshot}"
echo "Staged settings: geant4_runtime/config/${CONFIG_NAME} (inside runtime archive)"
print_replay_scope
echo "Replay mode: ${replay_mode}"
echo "Jobs: ${#job_names[@]}"
echo "Outputs: ${output_dir}"
if (( ${#job_names[@]} <= 12 )); then cat "${job_plan}"; fi
if (( dry_run )); then
  echo "Dry run complete; workflow not created."
  exit 0
fi

mkdir -p "${log_dir}"
for output in "${job_outputs[@]}"; do mkdir -p -- "$(dirname "${output}")"; done
keep_paths=1
swif2 create "${workflow}"
for i in "${!job_names[@]}"; do
  swif2 add-job "${workflow}" \
    -name "${job_names[$i]}" -account hallc -partition production \
    -cores 1 -ram "${ram}" -disk "${disk}" -time "${time_limit}" \
    -stdout "${log_dir}/${job_names[$i]}.out" \
    -stderr "${log_dir}/${job_names[$i]}.err" \
    -input geant4_runtime.tar.gz "file:${runtime_tar}" \
    -input simc_input.root "file:${job_inputs[$i]}" \
    -input submit_geant4_swif2.sh "file:${worker_snapshot}" \
    -output geant_output.root "file:${job_outputs[$i]}" \
    -output geant_output.pdf "file:${job_reports[$i]}" \
    /bin/bash submit_geant4_swif2.sh --run-one \
      geant4_runtime.tar.gz simc_input.root "${job_runs[$i]}" \
      "${events}" "${tree_name}" geant_output.root "${replay_mode}" "${job_geometries[$i]}" \
      "${job_inputs[$i]}" "${job_outputs[$i]}" "${job_outputs[$i]%.root}.in-progress.pdf"
done

swif2 run "${workflow}"
echo "Submitted ${#job_names[@]} jobs: ${workflow}"
echo "Logs: ${log_dir}"

# Hall C NPS simulation with Geant4 and SIMC

## Project overview

This framework models the Hall C Neutral Particle Spectrometer (NPS) response
to SIMC-generated photon pairs. Geant4 transports the photons. DVCS
reconstructs calorimeter clusters and writes a ROOT tree (`nerd`) and a
companion detector PDF. The executable is named `DVCS`; the input sample selects
exclusive, delta, or semi-inclusive deep-inelastic scattering (SIDIS) pi0 events.
SIMC generation and downstream analysis belong to separate checkouts.

| Component | Input and responsibility | Product |
| --- | --- | --- |
| SIMC, in a separate checkout | Generate the reaction and its weights, vertices, photon momenta and spectrometer quantities; convert its event output to ROOT | Normally an `h10` tree |
| `install/bin/DVCS`, here | Read that tree and transport **two primary photons per event** through Geant4 materials | Crystal energy deposits and photon-ancestry truth |
| DVCS reconstruction, here | Form clusters using NPS_SOFT or the calibrated WF spatial algorithm and compute centroids | A `nerd` ROOT tree and a same-stem detector PDF |
| Downstream pi0 analysis, outside this checkout | Select photon pairs, apply analysis cuts/masks and smearing, and perform yield or cross-section normalization | Analysis-specific products |

## Contents

- [Installation and environment](#installation-and-environment)
- [Running directly on ifarm](#running-directly-on-ifarm)
- [SWIF2 farm submission](#swif2-farm-submission)
- [Configuration and execution reference](#configuration-and-execution-reference)
- [Physics and reconstruction conventions](#physics-and-reconstruction-conventions)
- [Coordinates and detector geometry](#coordinates-and-detector-geometry)
- [Outputs and ROOT branch reference](#outputs-and-root-branch-reference)
- [Troubleshooting](#troubleshooting)
- [Credits and contact](#credits-and-contact)

## Installation and environment

### Source and dependencies

The v2 redesign is tagged `v2.0`. `v1.0` records the original legacy snapshot.
Use `legacy/v1` for the legacy layout with maintained run-database authentication.
Create separate checkouts for the two versions from a local repository containing
these refs. New GitHub clones can obtain the refs after they are published.

```bash
git worktree add --detach ../geant4-simc-v1 legacy/v1
git worktree add --detach ../geant4-simc-v2 v2.0
```

Build reconstruction libraries, configure and build DVCS, and install under
each checkout independently. Follow the legacy README when building `legacy/v1`.
This repository includes `NPS_SOFT/`.

| Dependency | Requirement |
| --- | --- |
| Build tools | Git, GNU Make >= 4.3, CMake >= 3.16, a C++17 compiler and POSIX/Linux tools |
| Geant4 and ROOT | Geant4 11.2.1 with UI/visualization and runtime data; ROOT 6.30.04 with Core, RIO, Tree, Hist, Physics, dictionary tools and SQL support |
| Cairo | Cairo PDF development files >= 1.16 and pkg-config (`cairo-pdf`) |
| Reconstruction | Site analyzer header `/work/hallc/nps/hosan/analyzer-1.5.22/src/THaEvent.h` with its required includes |
| Standalone database utilities | ROOT MySQL runtime plugin and authorized database access |
| Farm submission | Python >= 3.9, SWIF2 client, Hall C production-account access, and shared input/output paths accessible to farm hosts |

The analyzer include is hardcoded in [TDVCSGlobal.h](NPS_SOFT/TDVCSGlobal.h).
Arrange access to that dependency with the maintainer if it is unavailable.

### Environment setup

Repeat this block in each new Bash shell, including before rebuilding.
Replace `/path/to/geant4_simc` with your checkout. Subsequent commands run from
that repository root with these modules loaded:

```bash
cd /path/to/geant4_simc
source /usr/share/Modules/init/bash
module use /group/halla/modulefiles
module load geant4/11.2.1 root/6.30.04
```

### Build and installation

Run once after obtaining the complete source and dependencies, and again after
relevant source changes. Proceed only when each command succeeds:

```bash
make -C NPS_SOFT biglib
cmake -S . -B build
cmake --build build --parallel 3
cmake --install build
```

The root [CMakeLists.txt](CMakeLists.txt) defaults to a Release build and root
`install/` prefix. Use root `build/` and `install/`, or external directories;
in-source and other nested in-checkout build/install locations are rejected.
An unchanged installation needs only environment setup in a new shell.

### Essential runtime resources

Build `NPS_SOFT` with the same ROOT version as DVCS. The
[dependency checks](cmake/NpsSoft.cmake) require `libDVCS.so`,
`libTDVCSGlobal2.so`, matching `*_rdict.pcm` dictionaries and the files in
[the runtime data list](NPS_SOFT/runtime-initdata.txt).

The [installed launcher](HallC_NPS/simulation/scripts/dvcs-launcher.sh) locates
libraries, dictionaries, initialization data and macros relative to its prefix.
Move the whole `install/` prefix when relocating it. An existing `NPS_SOFT`
environment value overrides bundled data; use `unset NPS_SOFT` to select the
bundled data. ROOT, Geant4 and Cairo remain external runtime dependencies.

All replay modes run in Geant4 without NPS database access or a credentials
file, including on SWIF workers. The run and physical detector placement still
come from the run-settings CSV. Standalone NPS_SOFT database utilities still
require authorized database access.

The legacy `wf` centroid uses the Hall C 30-by-36 geometry defined by
`/group/nps/hhuang/analysis/DVCS_NPS2023/DVCS_analysis/database/fillDB_blockpos.C`
for runs 1500–999999, with 2.15 cm pitch and raw grid center (32.25, 38.70) cm.
The configured production runs are within that range. Geant4 rejects legacy `wf`
runs outside it. The bundled `calocalib.txt` supplies a unity factor for each
of the 1080 simulated crystals. Geant4 supplies block energies directly.

The default settings CSV is external to the installation:

```text
/work/hallc/nps/singhav/nps_analysis/pi0_analysis/root_analysis_env_main/config/simc_configuration.csv
```

Ensure it is readable and obtain a matching SIMC ROOT sample from its producer.
For run 4253, the exclusive input is `nps_excl_pi0_x60_4b.root`, named by the
row's `exclusive_2m_rootfile`. Neither the CSV nor an input sample is installed
with DVCS. For your own settings, append
`--config-file /path/to/simc_configuration.csv` to a direct command, or
`--config /path/to/simc_configuration.csv` to the SWIF2 command.

## Running directly on ifarm

At an interactive ifarm terminal, start in the repository root after setup and
installation. Replace the input path with the matching exclusive SIMC file and
the output directory with an existing writable directory:

```bash
install/bin/DVCS /path/to/simc-inputs/nps_excl_pi0_x60_4b.root \
  h10 4 /path/to/geant-outputs/run4253_wf.root \
  --batch --run 4253 --replay-mode wf
```

This runs immediately in the foreground. `--batch` suppresses configuration
prompts because the run and replay mode are supplied explicitly.

- `h10` is the input tree; `4` selects its first four entries. Zero selects
  the entire tree.
- `--run 4253` selects its exact run and CSV setting.
- Use `--avnish_wf_calibrated` in place of `--replay-mode wf` for the
  [calibrated WF clustering, centroid and shower path](#energy-scale-threshold-and-clustering).
  Use a separate output path when comparing modes.

The outputs are `/path/to/geant-outputs/run4253_wf.root` and
`/path/to/geant-outputs/run4253_wf.pdf`. A successful rerun replaces the same
output names. Success returns status 0 and prints `DONE. Output:` and
`Companion PDF:`. Inspect the ROOT file with:

```bash
rootls -t /path/to/geant-outputs/run4253_wf.root
```

Look for tree `nerd`. The four-event PDF has a detector/settings overview and
one event page; an event with zero reconstructed clusters is valid.

## SWIF2 farm submission

From the repository root with the environment loaded, this command creates
and starts a workflow for 1,000 events of the same run, channel and mode.
Replace both directories with accessible farm paths:

```bash
./submit_geant4_swif2.sh \
  --input-dir /path/to/simc-inputs \
  --output-dir /path/to/geant-outputs \
  --run 4253 --channel excl --events 1000 --replay-mode wf
```

The wrapper reads `nps_excl_pi0_x60_4b.root` inside `--input-dir`, which takes
a directory. Final products are:

- `/path/to/geant-outputs/excl/nps_excl_pi0_x60_4b_geant4.root`
- `/path/to/geant-outputs/excl/nps_excl_pi0_x60_4b_geant4.pdf`

The wrapper prints the workflow name (default `nps_geant4_YYYYMMDD_HHMMSS`)
and log directory. Use `swif2 status <workflow>` with that name; stdout/stderr
are `/farm_out/$USER/geant4_simc/<workflow>/<job-name>.out` and `.err`.
The reference job is `geant4_excl_x60_4b`. Require successful job status and
both final products.

The wrapper checks all planned paths before building and refuses existing or
reserved destinations. It publishes a unique read-only archive, checksum and
`.worker.sh` snapshot for the workflow. A dry run performs the checks and
builds these snapshots while reserving its workflow name locally. Choose a
new workflow name and archive for a subsequent submission.

## Configuration and execution reference

### Settings CSV and run selection

The shared CSV above is the default; logs and prompts identify the file read.
[Local snapshots](config/snapshots/) and `KinC_list.txt` are reference material,
not fallback settings. The [CSV reader](HallC_NPS/simulation/src/RunConfigParser.cc)
requires these columns and supports trimmed whitespace and quoted fields:

| Columns | Meaning |
| --- | --- |
| `run_min`, `run_max` | Inclusive positive run-number range |
| `master_setting`, `simc_geometry`, `status` | Grouping, exact geometry identifier, and assignment state; only `assigned` rows can select a setting |
| `target` | `LH2` or `LD2`; selects the corresponding target material/type |
| `geant_beam_energy_gev` | Beam energy in GeV |
| `geant_hms_momentum_gev` | HMS central momentum, in GeV/c despite the column suffix |
| `geant_hms_angle_deg`, `geant_nps_angle_deg` | Setting angles in degrees; converted to radians internally |
| `geant_nps_face_distance_cm` | Physical NPS transport distance in cm |
| `exclusive_2m_rootfile`, `delta_2m_rootfile`, `sidis_2m_rootfile` | Channel input paths used by the SWIF planner; direct DVCS still reads its explicit positional input file |

Run 4253 belongs to `KinC_x60_4b`, range **4253-4256**, target `LH2`: beam
**10.54369588 GeV**, HMS momentum **5.038 GeV/c**, HMS angle **19.36 deg**,
NPS angle **17.509 deg**, and physical face distance **399.861 cm**. Selecting
this row does not establish the generation provenance of an arbitrary ROOT
file; supply events with matching reaction, kinematics and coordinate conventions.

`--run` selects an exact run. `--geometry` alone uses the earliest assigned
run for that geometry if its assigned ranges agree; conflicting settings
require `--run`. Supplying both checks agreement. Only `assigned` rows can
run; overlapping ranges, missing columns and invalid values are rejected.
Target dimensions, clustering constants and field activation are not CSV settings.

### SIMC input requirements

The [primary reader](HallC_NPS/simulation/src/PrimaryGeneratorAction.cc) requires
eleven same-name scalar `Float_t` branches, normally in `h10`:

| Input fields | Units and interpretation used by this reader |
| --- | --- |
| `Pgamma1x/y/z`, `Pgamma2x/y/z` | Photon momentum components in MeV/c |
| `Egamma1`, `Egamma2` | Positive photon energies in MeV. Must agree with the transported momentum magnitudes within `Float_t` rounding. |
| `vtx_x`, `vtx_y`, `vtx_z` | Generation vertex in cm |

Photon energies and momentum magnitudes must be finite, positive and agree to
eight `Float_t` epsilons relative to the larger value; vertices must be finite.
Required schema errors and collisions with Geant output names are rejected.
Ancillary unsupported arrays, strings and composite branches are skipped;
supported numeric/Boolean scalars with matching simple branch/leaf names are
mirrored. SIMC generation and ROOT conversion happen in a separate checkout;
this repository does not generate reaction samples.

### Direct-execution options

The input file, tree, event count and output file are positional; there are
no named input/output/event-count flags:

```text
install/bin/DVCS SIMC.root [tree] [nEvents] [output.root] [options]
```

| Argument or option | Behavior |
| --- | --- |
| `SIMC.root` | Input ROOT file; its reaction sample determines the channel |
| `tree` | Default `h10` |
| `nEvents` | Default all; zero, negative values or values above the tree size select the whole input |
| `output.root` | Default `geant_output.root`; parent directory must exist |
| `--batch` | Requires a replay selection and either `--run` or `--geometry` |
| `--run RUN`, `--geometry NAME` | Select/check the CSV setting; exact geometry example: `KinC_x60_4b` |
| `--replay-mode MODE` | Select `wf`, `pass2` or `avnish_wf_calibrated` |
| `--avnish_wf_calibrated` | Equivalent to `--replay-mode avnish_wf_calibrated` |
| `--config-file FILE` | Override the settings CSV |
| `--list-config` | List settings without input or transport |
| `--vis`, `--vis-single`, `--vis-seq` | Optional detector overview, automatic single-event face, or manually stepped face |
| `--help`, `-h` | Print usage |

Without `--batch`, missing run/mode choices are prompted; a viewer opens only
with a visualization flag. Invoking DVCS with no arguments prompts for the input filename.
Use distinct input, CSV, ROOT-output and PDF-output paths.

### SWIF2 options

The [wrapper](submit_geant4_swif2.sh) groups assigned CSV ranges into jobs per
geometry and channel. Repeated identical ranges share a job; conflicting
settings require an exact run. Unlike direct DVCS's file argument,
`--input-dir` replaces the directory of each CSV channel path while retaining
its basename.

| Option | Behavior or default |
| --- | --- |
| `--run RUN`, `--geometry NAME` | Restrict the setting; geometry tokens may omit `KinC_` |
| `--kin TOKEN` | Master setting or exact geometry token; default `all` |
| `--channel` | `all` (default), `excl`, `delta`, or `sidis` |
| `--replay-mode MODE` or `--avnish_wf_calibrated` | Same modes as DVCS. Choose one off-terminal. |
| `--input-dir DIR`, `--output-dir DIR` | Input-directory override and output base; outputs have channel subdirectories |
| `--events N`, `--tree NAME` | Default `-1` (all) and `h10`; events accepts only `-1` or a positive integer |
| `--config FILE` | Override the CSV; direct DVCS instead calls this `--config-file` |
| `--workflow NAME` | Override the timestamped workflow name |
| `--ram`, `--disk`, `--time` | Defaults `4g`, `12g`, `24h`; one core per job |
| `--help` | Show the complete wrapper interface |

### Optional visualization and maintenance

For a Geant4 visualization session, use a working display and a separate output:

```bash
install/bin/DVCS /path/to/simc-inputs/nps_excl_pi0_x60_4b.root \
  h10 4 /path/to/geant-outputs/run4253_vis.root \
  --vis --run 4253 --replay-mode wf
```

In the Geant4 UI, `/run/beamOn 1` advances one input entry;
`/control/execute vis_face.mac` and `/control/execute vis_overview.mac` switch
views. Manual stepping is not capped by the positional event count. Exit the
UI normally to finish the ROOT/PDF files. The beam line drawn in the overview
is a coordinate guide, not a beam-pipe volume.

Rebuild and reinstall after source changes. Custom dependencies/prefixes use
CMake `-DNPS_SOFT_ROOT=/path/to/NPS_SOFT` and
`-DCMAKE_INSTALL_PREFIX=/path/to/install`. Optional [detector studies](HallC_NPS/studies/)
use `-DGEANT4_SIMC_BUILD_STUDIES=ON`; [plotting utilities](HallC_NPS/plotting/)
are separate from the automatic detector PDF.

## Physics and reconstruction conventions

### Transport and material response

The [primary generator](HallC_NPS/simulation/src/PrimaryGeneratorAction.cc)
launches two photons from a common vertex; their momentum magnitudes determine
their energies. It does not transport the scattered electron through a complete
HMS or launch the other generated reaction particles. SIMC supplies the reaction,
phase space, upstream radiative effects and generation acceptance.

The default [physics list](HallC_NPS/simulation/src/PhysicsList.cc) includes
standard electromagnetic and decay physics, with a **0.7 mm** production range
cut. Optical and hadronic physics constructors are not enabled by default.
Material optical tables alone do not enable scintillation transport. The model
records energy deposits, without measured waveforms, photostatistical response
or pileup. Physics/UI overrides require separate assessment; the PDF physics
summary describes application defaults.

[DetectorConstruction](HallC_NPS/simulation/src/DetectorConstruction.cc) defines
the placed materials, including PbWO4 crystals. The CSV selects the target.
The [LH2 cell](docs/survey/target_geometry/README.md) spans 100 mm along
the beam, including the 33.4 mm radius downstream hemisphere. LD2 retains
its legacy 100 mm cylinder and 25 mm hemisphere. Legacy target/detector
material override commands are disabled.

The PMT glass model uses SiO2 at 2.648 g/cm^3. Both VM2000 wrap volumes
use a C10H8O4 approximation at 1.38 g/cm^3. Geant4 derives mass fractions
from atom counts. Earlier simulations used atomic fractions as mass
fractions, which overstated the hydrogen content of the wrap.

### Energy scale, threshold and clustering

[ReplayReconstruction.hh](HallC_NPS/simulation/include/ReplayReconstruction.hh)
sets the mode-specific multiplier. Apply it once to raw MeV per crystal
before the inclusive 0.2 GeV 2x2 test. Both `edep` and `clust_E` already
include it. SIMC quantities, depth profiles and photon ancestry deposits
remain unscaled.

- `avnish_wf_calibrated` uses **1.022** and an energy-dependent W0. The seed
  threshold corresponds to about 195.69 MeV raw. See the
  [calibration decision](plan.md#calibrated-wf-energy-scale).
- Legacy `wf` and `pass2` retain **1.04** (about 192.31 MeV raw).
  No calibration derivation for this legacy factor is stored here.
- Historical `avnish_wf_calibrated` files recorded a constant
  `nps_cluster_centroid_w0`. Those with 4.0 used 1.04 and those with 3.6
  used 1.022. Reconstruct from raw deposits to change threshold acceptance
  and centroids.

[EventAction](HallC_NPS/simulation/src/EventAction.cc) uses one integrated
deposit per crystal at zero time. In `wf` and `pass2`, NPS_SOFT filters the
blocks with `TriggerSim(0.2)` and calls `DoClustering` with a [-5,+5] ns
window. All modes use weights `max(0, W0 + ln(E_block/E_cluster))`.

| Mode | W0 | Position reference |
| --- | ---: | --- |
| `wf` | 3.6 | `TCaloCluster::Analyze` with the Hall C waveform grid and 2.15 cm pitch |
| `pass2` | 4.0 | Centered HCANA (Hall C analyzer) 2.16 cm grid |
| `avnish_wf_calibrated` | `3.74482 - ln(1 + 0.22360/E)` | Centered 2.15 cm grid with calibrated WF spatial clustering |

In calibrated WF v3, E is the final cluster's reconstructed energy in GeV
after summing its 1.022-scaled member deposits. The same E determines the
effective shower path `L(E) = 0.8903 * (ln(E/0.00964) + 0.5) + 2.2844` cm.
The output records this path once per cluster in `clust_shower_path_cm`.
The X/Y centroids and their ancestry-matched copies are unprojected. Use
the shower path with the centroid and vertex when reconstructing the
photon direction downstream.

[AvnishWfClustering.hh](HallC_NPS/simulation/include/AvnishWfClustering.hh)
implements the simultaneous-pulse case of `src/pi0_calibration/wf_clustering.h`.
Only local maxima reaching the inclusive 2x2 threshold seed showers. Growth
uses all positive deposits in the eight-neighbor graph. Synchronous claims
favor the larger seed energy, then the earlier WF row-major ID. Growth
beyond 15 rounds or an undefined centroid fails the run. All clusters are
saved in stable descending energy order, with member IDs mapped back to
Geant for depth moments, photon matching and the report.

The calibrated WF option selects the energy scale, clustering, centroid and shower path. Geant
does not apply experimental gain tables, photon response fits or timing cuts
to its deposits. Truth deposits and direct entries are independent of mode.

### SIMC weights and downstream analysis

Geant transports the supplied events without sampling by `Weight` or changing
`Weight`, `siglab` or `sigcm`. It computes no luminosity, SIMC generation
normalization, efficiencies or cross section. Photon-pair selection, analysis
cuts, dead-channel exclusions, smearing and normalization belong to the
separate downstream analysis; retain the SIMC normalization products for it.

## Coordinates and detector geometry

### Coordinate mappings and crystal indexing

In the [primary reader](HallC_NPS/simulation/src/PrimaryGeneratorAction.cc),
SIMC photon-momentum axes are X down, Y beam-left, Z downstream, mapped to Hall
`(px, py, pz) = (PgammaY, -PgammaX, PgammaZ)`. SIMC vertex axes instead use
X beam-right, Y up, Z downstream, mapped as
`(x, y, z) = (-vtx_x, vtx_y, vtx_z)` with cm converted to Geant4 mm. Hall axes
are +X beam-left, +Y up, +Z downstream. There is **no additional NPS-angle
rotation** of input momenta.

The detector has **30 columns by 36 rows**. Viewed from the target, detector
+X is left and +Y is up. For zero-based Geant block ID `b`, integer indices
`c = b/36`, `r = b%36` give physical block centers:

```text
X = (14.5 - c) * pitchX
Y = (r - 17.5) * pitchY
pitch = 20.5 mm crystal + 2 * 0.095 mm wrapper + 0.81 mm clearance = 21.50 mm
```

Direct truth-hit X/Y uses this physical placement. Pass2 centroids use
**2.16 cm** in the same centered formulas, with HCANA column `29-c` and row
`r`; WF centroids use the Hall C waveform grid with a **2.15 cm** pitch. A reconstruction or analysis-mask
pitch must not replace the transport pitch.

### Face distance, entry and shower depth

All modes transport at the CSV's **physical face distance**, e.g. **399.861 cm**
for run 4253. Photon reconstruction applies the energy-dependent depth
correction downstream to measured centroids. Geant develops showers
in material, but its depth observables do not apply an angular correction or
identify a fitted shower maximum.

Direct-entry coordinates describe the original photon at its first sensitive
crystal boundary. X/Y is about the detector center; Z is depth from the actual
sensitive front behind the wrapper, not Hall Z. Front entry is zero within
tolerance; side/back entry can have nonzero depth. Descendants can deposit
energy without a direct original-photon entry.

Depth moments use raw deposits: `clust_z` combines a cluster's member crystals,
`phot{1,2}_edep_depth_*` combines each photon's ancestry across all crystals,
and `edep_depth_*` combines the whole event. These are simulated deposition
observables, not longitudinal detector measurements. The
[branch tables](#geant-defined-branches) give their shapes and missing values.

### Sweeper geometry and field

The [main program](HallC_NPS/simulation/src/main.cc) forces the field **OFF**;
magnet material remains present, and neither CSV nor CLI enables the field.
The geometry uses a **3.85-degree** orientation offset toward beam relative to
NPS, with yaw about the target's vertical Y axis. An inherited lateral offset
makes the CAD-origin bearing differ from the local longitudinal direction.
The installed pivot/aperture transform is not established by the published
surveys; see the [survey geometry findings](docs/survey/nps_geometry/FINDINGS.md).
The legacy [field map implementation](HallC_NPS/simulation/src/SimpleField.cc)
has a site-specific path and transform requiring assessment before field-on use.

## Outputs and ROOT branch reference

`output.root` produces `output.pdf`; other filename suffixes have `.pdf`
appended. ROOT combines generated SIMC quantities, transported deposits and
truth, reconstructed cluster vectors, and ancestry-matched photon quantities.
A matched cluster is not a downstream selected photon pair.

### Detector PDF

The report contains simulation settings, detector geometry from three angles,
and the first **2,000 written events** in 10x10 face grids, including empty
events and outlines of **all reconstructed clusters**. Colors are raw,
longitudinally integrated **MeV/crystal**, before the replay multiplier or analysis
masks. Full crystal member-ID lists are not saved in ROOT, so the exact outlines
cannot be recreated from the tree alone.

At 2,000 written events a preview becomes available at the same-stem
`.in-progress.pdf`. The final `.pdf` shows the completed event count. Shorter
runs produce only a final report. A full atlas has 21 pages. When replacing
an existing pair, DVCS retains the prior completed PDF until ROOT publication.
If the final PDF fails, DVCS reports a nonzero status and the location of
any quarantined prior PDF. The new ROOT remains at its final path.

### ROOT schema scope and energy conventions

The [writer](HallC_NPS/simulation/src/HistoManager.cc) creates **39 Geant-defined
branches** in `nerd`, or **40** in calibrated WF v3. Canonical inputs add 72
exclusive/delta or 75 SIDIS scalar branches, giving **111** or **114**
respectively (**112** or **115** in v3). Other inputs may differ.
Supported SIMC scalars retain their type/value; arbitrary objects and arrays
are not mirrored. File metadata is separate from event branches.

`edep` is corrected **MeV per crystal**, before clustering;
`phot{1,2}_Ecal` is raw **GeV per photon ancestry** across all crystals;
`clust_E` is corrected reconstructed **GeV per cluster**. A cluster may mix
both showers. These collections and scales must not be interchanged.

### Geant-defined branches

`{1,2}` expands to two branches in original SIMC photon-slot order, not energy
or arrival order. Direct hits refer to the original photon; descendants can
contribute energy without setting its hit flag.

| Branches | ROOT type and shape | Units and reference | Meaning and missing values |
| --- | --- | --- | --- |
| `evtNb` | `Int_t` scalar | Geant event index | Zero-based within each Geant run. Can repeat across runs in a Geant4 visualization session. |
| `edep` | `Double_t[1080]` | MeV per Geant block ID | Crystal energy integrated over depth, scaled once for the selected replay mode before clustering. A block with no deposit has zero. |
| `geant_vtx_x_cm`, `geant_vtx_y_cm`, `geant_vtx_z_cm` | `Double_t` scalars | cm, signed Hall coordinates | Shared generated vertex on every valid event, regardless of either direct hit. +X is beam-left, +Y up and +Z downstream. The input-to-Hall mapping is `(-vtx_x, vtx_y, vtx_z)`. |
| `phot{1,2}_hit` | `Bool_t` scalars | — | True if the original photon entered a sensitive crystal at any boundary. A secondary does not set this flag. |
| `phot{1,2}_hit_x`, `phot{1,2}_hit_y` | `Double_t` scalars | cm, detector-local X/Y about the array center | First direct-entry coordinates from physical block placement and the crystal-local point. `-999` without a direct entry. |
| `phot{1,2}_hit_z` | `Double_t` scalars | cm from the actual sensitive front | Depth of that same first direct entry. The upstream face is snapped to zero within navigator tolerance, a side entry away from front/back has interior depth, and a back-face entry is at the active length. `-999` without a direct entry. Not Hall Z or shower depth. |
| `phot{1,2}_Ecal` | `Double_t` scalars | Raw GeV in all crystals | Deposit tagged to this photon ancestry, before the replay multiplier. `-999` only if there is neither direct entry nor positive tagged deposit. A direct hit without deposit has zero. |
| `nClusters` | `Int_t` scalar | Count | Number of returned clusters, zero when none. The cluster vectors below are aligned in the same order and are empty when the count is zero. |
| `clust_E` | `vector<Double_t>` | GeV | Reconstructed energy per cluster, using the scaled block inputs. |
| `clust_shower_path_cm` | `vector<Double_t>` | cm along the shower ray | Effective shower path from `clust_E`, in the same order. Present only in calibrated WF v3. |
| `clust_X`, `clust_Y` | `vector<Double_t>` | cm, reconstructed detector X/Y | Both WF modes use 2.15 cm and Pass2 uses 2.16 cm. Undefined centroids fail calibrated WF reconstruction. Legacy `wf` and `pass2` use `-100000` and `-100` respectively. |
| `clust_Size` | `vector<Int_t>` | Blocks | Number of members per returned cluster. |
| `clust_z`, `clust_z_rms` | `vector<Double_t>` | cm from the sensitive front | Mean depth and RMS spread weighted by raw deposits across all blocks of each cluster. An undefined moment is `-999`. |
| `phot{1,2}_clust_x`, `phot{1,2}_clust_y` | `Double_t` scalars | cm, same X/Y as the cluster vectors | X/Y of the ancestry-matched reconstructed cluster, or `-999` if unmatched. A matched value inherits its cluster's centroid convention and fallback. |
| `phot{1,2}_clust_z` | `Double_t` scalars | cm from the sensitive front | `clust_z` of the matched cluster, using all its member deposits, not just this photon's tagged part. `-999` if unmatched or undefined. |
| `phot{1,2}_clustSize` | `Int_t` scalars | Blocks | Size of the matched cluster, or `-1` if unmatched. |
| `edep_depth_mean_cm`, `edep_depth_rms_cm` | `Double_t` scalars | cm from the sensitive front | Raw energy-weighted mean depth and RMS spread over all crystal deposits. `-999` if none. |
| `edep_depth_profile_mev` | `Float_t[40]` | Raw MeV per depth bin | Sum of all raw crystal deposits per bin, without the replay multiplier. All zeros if none. |
| `phot{1,2}_edep_depth_mean_cm`, `phot{1,2}_edep_depth_rms_cm` | `Double_t` scalars | cm from the sensitive front | Raw energy-weighted mean depth and RMS spread for each photon ancestry, independent of its direct hit. `-999` if no tagged deposit. |
| `phot{1,2}_edep_depth_profile_mev` | `Float_t[40]` | Raw MeV per depth bin | Raw deposits per bin for each photon ancestry, without the replay multiplier. All zeros if no tagged deposit. |

The depth estimator assigns positive step deposits to the midpoint of their
pre/post endpoints in the pre-step crystal frame. Excursions within navigator
tolerance are bounded to the solid; larger inconsistencies are rejected.
The **40** uniform bins span **20.05 cm**, with width **0.50125 cm**. Bins are
left-closed/right-open, except the last includes the back plane. This is an
approximation of deposit location, not a fitted shower maximum or angle correction.

Cluster matching compares the showers' raw contributions in actual member
blocks. A cluster is eligible only for the photon slot with a strictly dominant
positive contribution. Each slot keeps its largest-contribution cluster,
favoring the first on an exact tie. Cluster-vector order is unchanged.

### Canonical mirrored SIMC branches (all scalar `Float_t`)

DVCS preserves native SIMC values and upstream sentinels; it adds no new sentinel
to mirrored fields. In these tables, reconstruction means SIMC unless explicitly
called Geant. `hs` is the canonical electron HMS arm and `ss` the configured
hadron/calorimeter arm; these transport coordinates do not imply Geant hits or
hadron tracking through SHMS. Units follow the modified SIMC exporter
(`NtupleInit.f`, `results_write.f`) and its active model.

**62 common fields**

| Exact field names | Units and reference | Meaning and known upstream sentinels |
| --- | --- | --- |
| `hsdelta`, `ssdelta` | percent, relative to each nominal arm momentum | Reconstructed arm momentum deviation. |
| `hsdeltai`, `ssdeltai` | percent, relative to each nominal arm momentum | Original transport momentum deviation, before the reconstructed arm result. |
| `hsxptar`, `hsyptar`, `ssxptar`, `ssyptar` | Dimensionless arm-local slopes | Reconstructed target-plane `dx/dz` and `dy/dz`, not mrad. |
| `hsxptari`, `hsyptari`, `ssxptari`, `ssyptari` | Dimensionless arm-local slopes | Original transport target-plane `dx/dz` and `dy/dz`, not mrad. |
| `hsytar`, `ssytar` | cm in the arm transport convention | Reconstructed target Y in each arm, not Hall vertex Z. |
| `hsytari`, `ssytari` | cm in the arm transport convention | Original target-Y projections. In the canonical assignment the exporter uses `+target_z*sin(theta_e)` and `-target_z*sin(theta_h)`. |
| `hsxfp`, `hsyfp`, `ssxfp`, `ssyfp` | cm, arm focal plane | Local focal-plane X and Y positions. |
| `hsxpfp`, `hsypfp`, `ssxpfp`, `ssypfp` | Dimensionless, arm focal plane | Local focal-plane `dx/dz` and `dy/dz`, not mrad. |
| `q` | GeV/c | Magnitude of reconstructed momentum transfer to the hadronic system. |
| `nu` | GeV | Reconstructed energy transfer. |
| `Q2` | GeV² (`c=1`) | Reconstructed negative squared four-momentum transfer. |
| `W` | GeV/c² | Reconstructed invariant mass of the virtual-photon/target system. |
| `epsilon` | Dimensionless | Reconstructed virtual-photon polarization parameter. |
| `Em`, `Pm` | GeV and GeV/c, respectively | Reconstructed missing energy and missing-momentum magnitude. |
| `thetapq`, `phipq` | radians, relative to the reconstructed `q` coordinate system | Hadron polar and azimuthal angles. |
| `missmass` | GeV/c² | Missing mass using the struck-nucleon hypothesis (also called `W'` in the SIDIS export). |
| `t` | GeV² (`c=1`) | Exported transfer in the SIMC `-(q-p_h)^2` sign convention. |
| `fry` | cm | Negative of the SIMC target raster Y. Not the full vertex coordinate. |
| `radphot` | GeV | SIMC radiative-photon quantity, not a third transported Geant photon. |
| `pfermi` | GeV/c | Fermi-momentum magnitude signed by its direction along the vertex `q` axis. Not the magnitude of the longitudinal projection. |
| `siglab` | Native SIMC laboratory differential cross section | `main%sigcc`. Exclusive/delta uses µb/(MeV sr²). The SIDIS model instead uses an electron energy/solid-angle and hadron energy/`cos(theta)`/azimuth density, not exclusive/delta units. |
| `Weight` | Native SIMC event-weight convention | `main%weight` combines generator, model/selection, Jacobian and cross-section factors. It is not a standalone cross section, probability or Geant normalization. |
| `decdist` | cm | Exported SIMC decay distance. |
| `Mhadron` | MeV/c² | Exported final hadron mass `sqrt(Mh2_final)`. The exporter does not divide it by 1000. |
| `phipqi` | radians, generated/main `q` frame | SIMC `main%phi_pq`, distinct from the reconstructed `phipq`. |
| `xcal_gamma1`, `ycal_gamma1`, `xcal_gamma2`, `ycal_gamma2` | cm, SIMC calorimeter plane | SIMC photon projections, not crystal entries. A failed projection uses `-1e10`. |
| `Egamma1`, `Egamma2` | MeV | Exported photon energies by SIMC slot. |
| `Pgamma1x`, `Pgamma1y`, `Pgamma1z`, `Pgamma2x`, `Pgamma2y`, `Pgamma2z` | MeV/c, native SIMC momentum axes | Exported photon momenta. The mirrored axes are X down, Y beam-left, Z downstream, before the Geant mapping `(Py,-Px,Pz)`. |
| `vtx_x`, `vtx_y`, `vtx_z` | cm, native SIMC target coordinates | Generated common vertex in X beam-right, Y up, Z downstream; unmodified on output. |
| `sc_e_E` | MeV | Reconstructed scattered-electron energy from SIMC. The electron is not transported by this Geant program. |
| `sc_e_Px`, `sc_e_Py`, `sc_e_Pz` | MeV/c, SIMC `recon%ue` components | Reconstructed electron momentum times the SIMC direction components, unmodified by Geant. |

**10 additional exclusive/delta fields**

| Exact field names | Units and reference | Meaning |
| --- | --- | --- |
| `mmnuc` | GeV/c² | Missing mass with the nuclear-target hypothesis, as distinct from `missmass`. |
| `phad` | GeV/c | Reconstructed hadron momentum magnitude. |
| `pmpar`, `pmper`, `pmoop` | GeV/c relative to reconstructed `q` and the reaction plane | Signed parallel component, perpendicular magnitude and signed out-of-plane component of missing momentum. |
| `sigcm` | µb/(MeV² rad) in the current exclusive/delta model | Model center-of-mass `d²sigma/(dt dphi)`, not `siglab`. |
| `pdotqhat` | GeV/c, vertex `q` axis | Projection of the Fermi momentum onto the vertex transfer direction. |
| `Q2i` | GeV² (`c=1`) | Interaction-vertex `Q2`. |
| `Wi` | GeV/c² | SIMC `main%W` (generated/main-system invariant mass). |
| `ti` | GeV² (`c=1`) | SIMC `main%t` (generated/main transfer in the same sign convention). |

**13 additional SIDIS fields**

| Exact field names | Units and reference | Meaning |
| --- | --- | --- |
| `ppi` | GeV/c | Reconstructed pion momentum magnitude. |
| `sigcent` | Same native SIDIS differential measure as `siglab` | `main%sigcent`, SIDIS model density evaluated at the central setting. |
| `z`, `zi` | Dimensionless | Reconstructed and interaction-vertex hadron energy fractions, respectively. |
| `pt2`, `pt2i` | (GeV/c)², relative to `q` | Reconstructed and interaction-vertex hadron transverse momentum squared, respectively. |
| `xbj`, `xbji` | Dimensionless | Reconstructed and interaction-vertex Bjorken X, respectively. |
| `thqi` | radians, relative to beam Z | Interaction-vertex direction of the momentum transfer, `acos(vertex%uq%z)`. |
| `sighad` | GeV⁻² per rad in the current SIDIS model | Reduced fragmentation density, `dsigdz*b*exp(-b*pt2gev)/(2*pi)` in `semi_physics.f`. Not the laboratory or center-of-mass cross section. |
| `jacobian`, `centjac` | MeV in the exporter convention | Event and central SIDIS model Jacobians, respectively (`main%davejac` and `main%johnjac`, each 1000 times the model Jacobian in GeV). |
| `xfermi` | Dimensionless | Fermi-corrected Bjorken X from the active SIDIS model. Only its noncentral Fermi-enabled assignment has that physical interpretation. |

### File-level ROOT metadata (not event branches)

| Objects | ROOT type | Meaning |
| --- | --- | --- |
| `nps_replay_mode` | `TNamed` | `wf`, `pass2` or `avnish_wf_calibrated`. |
| `nps_cluster_centroid_w0` | `TParameter<double>` | Constant logarithmic centroid weight parameter in legacy files. |
| `nps_cluster_reconstruction_version` | `TNamed` | Title `avnish_wf_calibrated_v3` for calibrated WF v3. |
| `nps_offline_2x2_threshold_gev` | `TParameter<double>` | GeV threshold on corrected 2x2 inputs. |
| `geant_settings_csv`, `geant_simc_geometry` | `TNamed` | Original settings CSV path and selected exact geometry token. |
| `geant_run`, `geant_run_min`, `geant_run_max` | `TParameter<int>` | Selected run number and inclusive settings range. |
| `geant_nps_face_distance_cm` | `TParameter<double>` | Configured target-to-NPS physical face distance in cm, not an effective angle-reconstruction distance. |
| `nps_depth_nbins` | `TParameter<int>` | Number of depth bins (40). |
| `nps_depth_min_cm`, `nps_depth_max_cm`, `nps_depth_bin_width_cm` | `TParameter<double>` | Depth endpoints and uniform width in cm (0, 20.05, 0.50125 for the current crystals). |
| `nps_depth_definition` | `TNamed` | Depth origin, approximation, profile units and missing-moment convention. |

## Troubleshooting

| Problem | Remedy |
| --- | --- |
| Modules, ROOT tools or shared libraries are unavailable | Repeat [environment setup](#environment-setup) and use `install/bin/DVCS` with matching ROOT/Geant4 versions. |
| Build dependencies or reconstruction data are missing | Build `NPS_SOFT` first and resolve the reported analyzer, ROOT, Cairo, dictionary or data dependency under [Installation and environment](#installation-and-environment). |
| CMake rejects a directory | Configure from the root into `build/` and install into root `install/`, or use external directories. |
| CSV cannot be read, run is unassigned or geometry conflicts | Use an accessible compatible CSV and an assigned exact run; `install/bin/DVCS --list-config` lists settings. |
| Batch arguments are rejected | Supply replay mode and run/geometry; DVCS uses `--config-file`, SWIF2 uses `--config`. |
| Input tree or branch types are incompatible | Compare the input with [SIMC input requirements](#simc-input-requirements) and obtain the matching exporter output. |
| ROOT/PDF cannot be written | Use an existing writable output directory and distinct input/output names. A final PDF failure returns nonzero even if ROOT was saved; inspect the terminal or job log. |
| Visualization does not open | Use a working display for `--vis`; headless runs use `--batch` and the detector PDF. |

## Credits and contact

The application builds on [Hao Huang's NPS simulation](https://github.com/hhuang-hep/NPS2023_Simulation)
and uses the [Hall C SIMC framework](https://github.com/JeffersonLab/simc_gfortran)
with a modified ROOT exporter.

Avnish Singh, The Catholic University of America / Jefferson Lab Hall C NPS:
[singhav@cua.edu](mailto:singhav@cua.edu), [singhav@jlab.org](mailto:singhav@jlab.org).

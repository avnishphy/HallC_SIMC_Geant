# Repository Guidelines

## Project Structure & Module Organization
This repository combines Hall C NPS Geant4 simulation code with ROOT-based reconstruction utilities.

- `README.md` documents the main SIMC-to-Geant4 workflow and expected JLab/ifarm environment.
- `HallC_NPS/simulation/` is the primary DVCS Geant4 application, with C++ in `src/`, headers in `include/`, runtime macros in `macros/`, and tests in `tests/`.
- `HallC_NPS/studies/{glass_prototype,pbwo4,energy_resolution}/` contains the optional detector studies.
- `HallC_NPS/plotting/` contains shared ROOT analysis macros.
- `NPS_SOFT/` contains ROOT/C++ clustering, trigger, decoder, and calibration code used by the simulation.
- `KinC_list.txt` and CSV copies in `config/snapshots/` are reference files. The default is the shared Pass2 `simc_configuration.csv` documented in the root README.

## Build, Test, and Development Commands
Load the expected JLab modules before building:

```bash
module purge
module use /group/halla/modulefiles
module load geant4/11.2.1
module load root/6.30.04
```

Build the reconstruction libraries:

```bash
make -C NPS_SOFT biglib
```

Configure from the repository root. Use `build/` and `install/` for in-repository
products. Do not create builds next to application or study sources.

```bash
cmake -S . -B build
cmake --build build
cmake --install build
```

Run a batch smoke test with a SIMC ROOT file:

```bash
install/bin/DVCS /path/to/input.root h10 10 /path/to/test.root --batch --run 4253 --replay-mode wf
```

## Coding Style & Naming Conventions
Use C++17 for CMake-managed Geant4 code. Follow the existing Geant4 style: class names in `UpperCamelCase`, methods in `lowerCamelCase` or established Geant4 names, headers as `.hh`, and implementations as `.cc`. Keep ROOT/NPS_SOFT additions consistent with nearby `.cxx`/`.h` files. Preserve existing indentation and avoid broad reformatting.

## Testing Guidelines
Run `python3 HallC_NPS/simulation/tests/test_run_config.py install/bin/DVCS` for run selection tests. Validate transport changes with a minimal build and a short batch run using representative SIMC input. For visualization changes, check `--vis`, `--vis-single`, and `--vis-seq` when an interactive Geant4 UI is available. Keep simulation inputs and outputs outside the repository and do not commit generated `.root`, `.log`, `.o`, `.so`, `.a`, or build-directory outputs.

## Commit & Pull Request Guidelines
Recent commits use short, direct summaries such as `updated readme` and `fixed the phot... branches`. Keep commit messages concise and behavior-focused. Pull requests should describe the physics or reconstruction impact, list build/test commands run, identify required external inputs such as SIMC files or kinematic settings, and mention any changes to output ROOT branches or macro behavior.

## Configuration Notes
Prefer passing `-DNPS_SOFT_ROOT=/path/to/NPS_SOFT` instead of relying on implicit library discovery. Keep site-specific paths and large generated data out of tracked files; document reproducible environment assumptions in `README.md` or the relevant subdirectory README.

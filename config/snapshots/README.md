# Local configuration snapshots

These copies of `simc_configuration.csv` and `nps_dvcs_all_kins_main.csv` are
reference snapshots. Neither CMake nor the simulation looks here for a
runtime configuration. DVCS and SWIF2 default to the shared Pass2
`/work/hallc/nps/singhav/nps_analysis/pi0_analysis/root_analysis_env_main/config/simc_configuration.csv`.

For a deliberate DVCS snapshot run, pass
`--config-file config/snapshots/simc_configuration.csv`. SWIF2 uses
`--config config/snapshots/simc_configuration.csv` for the same override.

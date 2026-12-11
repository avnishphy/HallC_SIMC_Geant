# NPS geometry, alignment and sweeper references

Collected on 2026-12-09 to investigate the sweeper placement and rotation shown
in the Geant4 companion PDF. Originals are preserved byte-for-byte. No report
in this collection has been adopted as a new simulation setting.

See [findings](FINDINGS.md) for what these sources establish and the remaining
gap in the installed sweeper geometry. [sources.csv](sources.csv) records each
file's source URL or original local path, document date where established,
classification, size and SHA-256 checksum. `SHA256SUMS` covers the 24 collected
source files.

## Official survey transmittals

| Report | Issued | What it measures |
| --- | --- | --- |
| [C2069](surveys/C2069_NPS_detector_grid_2023.pdf) | 2023-05-16 | NPS crystal grid and detector fiducialization |
| [C2082](surveys/C2082_NPS_pointing_2023.pdf) | 2023-08-22 | June 2023 NPS pointing and face-center positions |
| [C2085](surveys/C2085_HallC_target_2023.pdf) | 2023-09-05 | Hall C target hardware reference positions |
| [C2097 - superseded](surveys/C2097_NPS_pointing_2024_SUPERSEDED.pdf) | 2024-04-02 | Initial March 2024 NPS pointing result; replaced by C2101 |
| [C2101](surveys/C2101_NPS_pointing_2023_2024.pdf) | 2024-05-13 | Corrected 2024 NPS pointing and comparison with 2023 |

C2101 explicitly replaces C2097. These detector/target reports do not supply an
as-installed sweeper fiducial table or a measured sweeper rotation pivot.

## Engineering drawings and requirements

| Reference | Useful content |
| --- | --- |
| [NPS survey requirements](engineering/NPS_survey_requirements_2023.pdf) | Bare crystal-face definition, detector reference axes, requested tolerances and planned magnet configurations; updated June 2023 |
| [Sweeper dimensions](engineering/Sweeper_dimensions.pdf) | Example beamline, aperture and detector layout; design dimensions |
| [Sweeper assembly 67508-00002](engineering/67508-00002_Sweeper_assembly.pdf) | Front and rear assembly views |
| [Sweeper yoke 67508-00004 Rev B](engineering/67508-00004_Sweeper_yoke_RevB.pdf) | Yoke construction drawings |
| [Engineering status, February 2022](engineering/NPS_Engineering_Status_2022.pdf) / [original presentation](engineering/NPS_Engineering_Status_2022.pptx) | Base/slide, setup changes and nominal layout configurations |
| [Engineering status, January 2023](engineering/NPS_Engineering_Status_2023.pdf) | Pages 19-21 define layout distances and list proposed configurations |
| [Initial installation plan](engineering/NPS_Initial_Installation.pdf) | Mounting and installation sequence |

Engineering dimensions and planned 4/5.5-degree alternatives are distinct from
as-found measurements for a particular production run.

## Operations and later reviews

- [Sweeper and corrector tuning](operations/SweeperNPS.pdf)
- [Nominal NPS angles and currents](operations/NPS_angles_currents.pdf)
- [July 2024 hardware discussion](reviews/NPS_Hardware_Notes_2024.html), saved
  HTML; the rotation-history remark explicitly calls for checking.
- [RG1a lessons learned, January 2026](reviews/NPS_RG1a_Lessons_Learned_2026.pdf),
  including the installation-position concern on slide 6.

These provide operating or historical context, not surveyed sweeper coordinates.

## Existing local analysis notes

- [Sweeper survey handoff](analysis_notes/pi0_february_sweeper_survey_handoff_20261129_v1/report.md),
  with its model-point figure, coordinates and unsent draft request.
- [February aperture review](analysis_notes/pi0_february_aperture_survey_20261128T155222Z/report.md)
  and its [source ledger](analysis_notes/pi0_february_aperture_survey_20261128T155222Z/sources.md).

These are secondary research snapshots from the shared analysis workspace.
Their model coordinates and +3.85-degree trial are not survey measurements.
Some relative links refer to other studies outside this collection; the
original paths are retained in `sources.csv`.

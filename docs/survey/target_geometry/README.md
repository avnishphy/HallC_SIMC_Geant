# Hall C NPS hydrogen target, 2023-24

## Records

| Local report | Source and use |
| --- | --- |
| [TGT-RPT-23-001 Rev 0](TGT-RPT-23-001.pdf#page=5) | [Target Group](https://wiki.jlab.org/cuawiki/images/7/70/TGT-RPT-23-001.pdf), sections 4.1-4.2. The cover heading says June 2022, but the document identification and scope specify September 2023 to spring 2024. Loop 2 carried hydrogen. |
| [NPS cell geometry](nps_cdusa_targetcfd_17jul2024.pdf#page=3) | [S. Covrig Dusa, 17 July 2024](https://indico.jlab.org/event/866/contributions/14977/subcontributions/255/attachments/11507/17809/nps_cdusa_targetcfd_17jul2024.pdf), slides 2-3. Cross-section and window diameters. |
| [C2085](../nps_geometry/surveys/C2085_HallC_target_2023.pdf) | [Alignment Group, 12 May 2023 survey](https://www.jlab.org/accel/survalign/documents%20%28k%29/dthallc/C2085.pdf). Loop 2 reference (x,y,z) = (-0.23,+0.24,-103.57) mm. |
| [C2110](C2110.pdf) | [Alignment Group, 4 September 2024 survey](https://www.jlab.org/accel/survalign/documents%20%28k%29/dthallc/C2110.pdf). Post-run Loop 2 reference (-0.13,-3.24,-102.71) mm. |

The survey coordinates locate hardware in the beam-following frame. Neither
report establishes the shift from the surveyed feature to the liquid center.
Do not use these z values as vertex offsets or extrapolate post-run motion.

## Material traversed by photons

| Quantity | Previous Geant construction | Loop 2 record |
| --- | --- | --- |
| On-axis length | 100 mm cylinder + 25 mm hemisphere = 125 mm | 100 +/- 0.26 mm overall |
| Diameter | 50 mm bore | 16 mm entrance window, 66.8 mm exit window |
| Entrance | 0.132 mm | 0.150 +/- 0.011 mm |
| Exit tip | 0.132 mm | 0.191 +/- 0.019 mm |
| Wall | 0.132 mm | 0.219 +/- 0.018 mm |
| Cover | elemental Al, 2.70 g/cm^3 | Al 7075. Analysis assumes 2.81 g/cm^3. |

The old liquid extended from z = -49.934 to +75.066 mm. The corrected
`DetectorConstruction.cc` centers Loop 2 on the SIMC origin. The liquid
cylinder extends from -50 to +16.6 mm. Its hemisphere ends at +50 mm.
The outer entrance and exit surfaces are at -50.150 and +50.191 mm.
The radial wall extends from 33.4 to 33.619 mm.

The idealized model takes the exit aperture as the inner diameter and
uses a half ellipsoid outside the spherical cap to interpolate between
the measured sidewall and tip thicknesses. It uses the beam-window
thickness across the flat entrance. The 16 mm entrance aperture,
off-axis flange, plumbing and detailed cap profile require the engineering
drawing for a more detailed model. The cover uses 2.81 g/cm^3 and
[nominal 7075 mass fractions](https://ntrs.nasa.gov/api/citations/19720022809/downloads/19720022809.pdf)
(90% Al, 5.6% Zn, 2.5% Mg, 1.6% Cu and 0.3% Cr).
The separate scattering chamber window and the LD2 cell remain unchanged.

Keep the corrected Dummy foil inputs. The analysis records Meekins' April 22
values of 0.348/0.347 g/cm^2 upstream/downstream in `src/analysis/nps_dummy_sub.h`
and `plan.md` (2026-11-16). Section 4.2 of Rev 0 gives older values.
Dummy subtraction estimates events produced in Al. Photon transport through
Al from a hydrogen vertex is a separate physical effect.

## Count density once

1. In `simc_gfortran_updated`, `simc.f` lines 94-101 and 366-398 include
   areal density in luminosity and normfac. The 264 analysis inputs under
   `config/simc_infiles_bug_fix_20261221` use 0.71780 g/cm^2 and 0.0723 g/cm^3.
   Their ratio gives 99.281 mm for vertex generation (`dbase.f:450-451`,
   `event.f:185`). Confirm the effective thickness convention before changing
   either input. Forcing 100 mm at fixed density would increase luminosity
   by 0.72%. Density also sets radiation length in cm and enters energy
   loss (`init.f:32-44`, `target.f`). Can 3 uses 0.130 mm entrance Al,
   33.401 mm cap radius and 0.18034 mm exit/wall for the cell.
2. SIMC decays the pion at the vertex (`event.f:899-900`). The arm 8
   projection uses those two four-vectors (`simc.f:1485-1540`,
   `calo/mc_calo.f:120-133`, `results_write.f:181-203`). Generic parent
   loss and scattering calculations do not convert the exported photons.
   Review the arm 8 path separately. The generic hadron branch in
   `target.f:188-225` leaves air, Kevlar and Mylar paths unset for arm 8.
3. `PrimaryGeneratorAction.cc` starts both photons at the SIMC vertex.
   Geant uses G4_lH2 (0.0708 g/cm^3) for transport. Keep the SIMC weight
   and avoid a second density ratio or photon survival weight. The analysis
   retains Weight * normfac / Ngen and accounts for relative hydrogen yield
   once in the prediction (`src/xsec_extract/xsec_prediction_density.h`).
   A fitted hydrogen yield factor alone cannot specify the H/He material
   along an outgoing ray.

## Scale check

For a photon from the origin at 17.501 degrees (run 4397), a hemispherical
cap centered at z = c with radius R gives a path
`L = c cos(theta) + sqrt(R^2 - c^2 sin^2(theta))` when the ray exits the cap.
Using the [PDG high-energy approximation](https://pdg.lbl.gov/2024/reviews/rpp2024-rev-passage-particles-matter.pdf)
`P = 1 - exp(-7 rho L / (9 X0))`, L in cm and
[LH2 X0 = 63.04 g/cm^2](https://pdg.lbl.gov/2019/AtomicNuclearProperties/HTML/liquid_hydrogen.html),
gives these single-photon pair conversion estimates in hydrogen alone.

| Model | Path (mm) | P at 0.0708 g/cm^3 | P at 0.0723 g/cm^3 |
| --- | ---: | ---: | ---: |
| Previous (c=50.066, R=25 mm) | 67.71 | 0.590% | 0.602% |
| Corrected (c=16.6, R=33.4 mm) | 48.86 | 0.426% | 0.435% |

The second row assumes the exit diameter sets the inner sphere diameter.
These estimates exclude Al and reconstruction. To measure acceptance,
replay identical SIMC events and weights varying geometry, alloy and density
separately. Compare conversion locations, two-cluster survival and weighted
selected yield versus vertex z and photon angle.

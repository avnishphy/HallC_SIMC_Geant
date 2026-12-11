# Finding the installed NPS sweeper aperture for February x60_4a

**The archive still leaves the sweeper’s February placement open. The two model points to check are now specified.** A straight sideways shift puts both points the same distance inward. The +3.85° target-centered trial moves the rear point about 3.64 mm farther inward than the front. Surveying or recovering both points distinguishes these two hypotheses without using the photon yields to infer the installation.

[One-page survey figure](survey_points.pdf) · [Coordinates for Survey and Alignment](survey_points.csv) · [Request for the archive](survey_request.md)

## What we checked

- The published June 2023 and March 2024 transmittal gives crystal-face centers and NPS pointing. Its raw survey job references, `230608A` and `240328A`, are the first files to ask about. The transmittal contains no sweeper points. An earlier survey could be useful if installation records establish that the same mount position held on February 8. [C2101](https://www.jlab.org/accel/survalign/documents%20(k)/dthallc/C2101.pdf) · [Hall C survey index](https://www.jlab.org/accel/survalign/documents%20%28k%29/dthallc.htm)
- The engineering plan lists moving the calorimeter and moving the sweeper as separate jobs, each with survey support. It documents the sweeper base slide. The March 12 pin-and-chain entry is explicitly for moving the **calorimeter** back to 4 m. That log identifies the detector position on the rails. The February 8 sweeper setup instructions cover current and beam steering. The two access entries identify equipment resets. None provides a measured sweeper aperture position. [February 2022 engineering plan, slides 9 and 17](https://wiki.jlab.org/cuawiki/images/4/45/NPS_Status_FEB_2022psm.pptx) · [March 12 move](https://logbooks.jlab.org/entry/4265499) · [Sweeper setup](https://hallcweb.jlab.org/wiki/index.php/NPS_sweeper_setup) · [Feb 7 access](https://logbooks.jlab.org/entry/4248887) · [Feb 8 access](https://logbooks.jlab.org/entry/4249688)
- The July collaboration notes flag a proposed magnet-rotation design and explicitly leave its use during RG1a to be checked. That is a lead for Engineering, with the installed angle still unverified. The supplied assembly establishes the nominal 4° relative angle and the mounted lead box’s relation to the iron. The exact as-installed transform of that assembly remains the missing quantity. [July hardware notes](https://wiki.jlab.org/cuawiki/index.php/Day_1_Summary_Notes2024) · [CAD placement and lead-box check](../pi0_sweeper_lead_step_20261128_v1/report.md)
- The accessible Hall C document index and shared workspace searches did not yield a dated sweeper point table. The existing source ledger records the searched installation drawings and shift log entries. Raw Alignment job files on the archive share were outside the accessible sources checked here. [Earlier archive search and source ledger](../pi0_february_aperture_survey_20261128T155222Z/sources.md)

## Where to measure

Use the **same beam-side iron opening edge** at the upstream entrance face of the front plate and the downstream exit face of the rear yoke. The points below are at nominal magnet mid-height. The front controls the direct shadow edge for downstream target vertices in the model. The rear controls it for upstream vertices. Both can contribute for a central vertex. [Ray and solid-contact evidence](../pi0_february_shadow_hardware_rays_20261128_v1/rays/report.md)

| Point | Reference Hall X [mm] | Reference Hall Z [mm] | +3.85° trial inward [mm] | +3 mm sideways trial inward [mm] |
|---|---:|---:|---:|---:|
| Front plate entrance | 123.68 | 696.29 | 1.85 | 3.00 |
| Rear yoke exit | 367.55 | 2069.26 | 5.49 | 3.00 |

The coordinates are **model predictions** relative to the nominal target center, with Hall +X beam left, +Y up and +Z downstream. The shifts are transverse to the NPS axis. The original geometry run used 14.072° NPS pointing and a 3998.61 mm physical crystal-wrapper plane. The two iron points are 1394.46 mm apart along the magnet. The coordinate calculation reproduces the reference geometry dump and independently checks both trial transforms. An uncertainty of about 0.5 mm in each transverse point, including the tie to the beam and calorimeter, would be useful given the size of the differences. Multiple landmarks are useful if the survey must transfer points from a tooling reference or resolve roll or pitch.

If the points become available, put them and their uncertainties into the existing ray calculation, then compare the predicted shadow onset and recovery in all three vertex slices. Keep the same candidate selection and use 4227 as the second-run check. The geometry-only +3.85° trial already showed a remaining excess in the next three columns, so the full profile matters. No new transport ran for this archive and coordinate check. [Run 4224 profile comparison](../pi0_february_magnet_pose_singles_20261129_v1/report.md) · [Coordinate calculation](survey_points.py)


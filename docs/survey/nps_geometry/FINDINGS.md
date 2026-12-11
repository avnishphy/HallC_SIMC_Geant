# Sweeper geometry investigation - 2026-12-09

## Established from the primary documents

- C2082 and C2101 define the survey frame relative to straight-ahead beam:
  +X is beam left, +Y is up, and +Z is downstream. The tabulated pointing
  angles are yaw angles. The SHMS reference line in an engineering sketch
  cannot be identified with the beamline without the relevant SHMS setting.
- C2101 explicitly replaces C2097. Its 2023 and 2024 tables locate the NPS
  detector and its pointing; they do not locate the sweeper aperture or its
  mechanical pivot. C2069 and C2085 supply detector/target references, not
  a registered transform of the sweeper assembly.
- The January 2023 engineering presentation, page 19, defines Dmag as the
  target-center to sweeper-center distance, and Dcalo as the target-center
  to detector-face distance. Pages 20-21 list nominal 1.6 m magnet placement
  and 4/5.5-degree magnet configurations. These are design/plan values.
- The survey-requirements document defines the detector reference as the
  bare crystal front face. Its alignment tolerances and magnet-setting
  alternatives are requirements, not as-installed sweeper measurements.
- July 2024 collaboration notes flag the use of a proposed magnet-rotation
  design as something to check. The 2026 lessons-learned presentation also
  raises an installation-position concern. Neither gives a fiducial point
  table from which to recover the installed transform.

## What the current Geant code implements

Read-only inspection of `HallC_NPS/simulation/src/DetectorConstruction.cc`
shows a horizontal-plane yaw about vertical Y. Define

    beta = theta_NPS - 3.85 degrees

The object rotation is Ry(beta). The pointer-form G4PVPlacement receives
the inverse frame rotation Ry(-beta). The translation formulas reduce to

    t = Ry(beta) * (204.1525, 0, 1457.76) mm
    p_world = Ry(beta) * (p_local + (204.1525, 0, 1457.76) mm)

Consequently, changing beta in this model rotates the complete assembly
about the vertical line through the target/world origin, because translation
and orientation change together. It does not implement an independently
surveyed rotation about a fixed point on the magnet base.

The CAD mother-volume origin and the magnet's local longitudinal direction
must be distinguished:

| Quantity | Run 4253 | Run 4636 |
| --- | ---: | ---: |
| NPS axis / beam | 17.5090 deg | 7.5292 deg |
| Magnet local +Z direction / beam | 13.6590 deg | 3.6792 deg |
| Target-to-CAD-origin direction / beam | 21.6312 deg | 11.6514 deg |
| CAD origin X | 542.618 mm | 297.276 mm |
| CAD origin Z | 1368.323 mm | 1441.655 mm |

The lateral CAD offset is 204.1525 mm. It produces an additional bearing
of 7.972158 degrees relative to the local longitudinal direction. The CAD
origin is therefore farther from the beam in angle than the NPS axis,
even though the magnet's local +Z direction is 3.85 degrees closer to beam.
This explains the apparent ordering in the PDF. The CAD origin is not
automatically the survey datum, aperture center, or center of mass.

The code's constructed 1.6 m reference lies at local coordinates
(-204.1525, 0, 142.24) mm, which transform to
(1600 sin(beta), 0, 1600 cos(beta)) mm. The collected survey reports do not
identify this particular CAD point as an installed magnet fiducial.

The PDF/native sweeper guide is a line parallel to local +Z through the CAD
mother-volume origin. Its beam-relative angle reports orientation, not
the target-to-CAD-origin bearing. It must not be interpreted as a surveyed
target-to-aperture ray or the engineering drawing's face datum without
establishing the datum conversion.

## Unresolved installed-geometry information

The accessible records reviewed here do not establish an as-installed
3.85-degree sweeper angle, the physical pivot, or the transformation from
surveyed magnet fiducials to the limiting aperture surfaces. This is not
evidence that such records do not exist.

C2101 identifies raw Alignment jobs `230608A` and `240328A` under
`M:\align\DATA\Step2B\HALLC\NPS`. The next useful records would be their
sweeper fiducials, a separate sweeper installation survey, or a dated
mount-stop/shim record with drawing references. Longitudinally separated
points on the same aperture edge are needed to distinguish translation
from relative yaw; the local handoff note describes such a request but
does not supply measured points.

No simulation geometry, field map, CSV setting, reconstruction or PDF
rendering code was changed for this investigation. Only this reference
collection was added. A correction to the plotted geometry must first
establish whether the underlying physical placement or the guide's datum
is wrong; changing only the drawing would not resolve that question.

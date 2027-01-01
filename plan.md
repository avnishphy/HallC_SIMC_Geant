# DVCS companion PDF output contract

## LH2 transport

Use the [Loop 2 geometry](docs/survey/target_geometry/README.md) for LH2.
The previous 100 mm cylinder plus a 25 mm cap extended the liquid beyond
the nominal downstream end. Center the full 100 mm liquid path on the
SIMC origin and include the cap in that length. Keep photon transport
through the cell separate from SIMC luminosity and analysis density factors.
LD2 retains its previous construction.

## Crystal pitch and calibrated WF reconstruction

Use the survey-supported 2.15 cm pitch for all transport modes. The former
21.69 mm placement counted wrapping in addition to the full 1 mm spacing.
Retain the legacy `wf` and `pass2` reconstruction conventions. The optional
`--avnish_wf_calibrated` selects [WF clustering and centroids](README.md#energy-scale-threshold-and-clustering)
for simulated crystal deposits. Use its energy-ordered membership consistently
for ROOT, ancestry matching, depth and PDF outlines. Shower depth enters
photon reconstruction downstream.

## Calibrated WF energy scale

On 2026-12-28 we selected **1.022** for `avnish_wf_calibrated` at
**W0 = 3.6**. Use a constant multiplier on raw crystal energies before
clustering and retain the 200 MeV 2x2 seed threshold. Keep the existing
downstream shower-depth correction. This replaces the 1.020 scan baseline and the
previous 1.04 and W0 = 4.0 calibrated WF implementation. See the
[replay settings](README.md#energy-scale-threshold-and-clustering).

The scan varied the factor from 1.000 to 1.030 in steps of 0.001.
We averaged the per-setting medians equally over 13 settings using
9,890 simulated pion pairs accepted at every factor. At 1.022 the
pi0 mass was closest to nominal (134.988 MeV versus 134.977 MeV).
This factor also minimized the RMS of median single-photon energy biases
(0.297% across 20 energies from 0.5 to 10 GeV at 3, 3.5, 4 and 6 m).

The tradeoff is a +0.309% median photon energy bias in the pion sample.
The median absolute photon error rose from 0.710% at 1.020 to 0.800%
at 1.022. Relative mass resolution stayed near 1.53%. The mass also
depends on the opening angle, so agreement alone cannot establish the
absolute photon energy scale.

## Calibrated WF reconstruction v3

Retain the 1.022 energy scale and the WF member selection. Use the final
member sum E in GeV for the logarithmic centroid parameter
`W0(E) = 3.74482 - ln(1 + 0.22360/E)` and effective shower path
`L(E) = 0.8903 * (ln(E/0.00964) + 0.5) + 2.2844` cm. Write the path
in `clust_shower_path_cm`, aligned with `clust_E`, and leave the stored
X/Y centroids and their matched copies unprojected. Continue to use the
raw simulated deposit moments for `clust_z` and `clust_z_rms`.

Record `avnish_wf_calibrated_v3` in the title of the
`nps_cluster_reconstruction_version` ROOT metadata object. The
`nps_cluster_centroid_w0` scalar describes the constant W0 generations,
including the legacy `wf` and `pass2` modes. See the
[branch and metadata contract](README.md#geant-defined-branches).

## Report publication

- Report generation preserves the ROOT paths, objects and tree schema defined
  by each reconstruction version. The companion report takes the ROOT
  basename with `.root` replaced by `.pdf`, or appends
  `.pdf` for other suffixes. Publish a separate `.in-progress.pdf` at the
  2,000th successful tree fill while ROOT remains open. Publish the completed
  PDF after the saved ROOT reaches its final path. Quarantine any prior
  completed PDF immediately before replacing ROOT. Restore it if ROOT
  publication fails. If the final PDF fails, retain the new ROOT, exit
  nonzero, and report the path of any quarantined PDF. Below the cap only
  the final PDF is published. A checkpoint failure warns and transport continues.
- Build report geometry from the same initialized Geant4 placements as the
  native visualizer. Use oblique, XZ and YZ overview projections. Face maps
  use target-side orientation and the native display's unscaled MeV bins.
  Outline the exposed physical crystal edges of every reconstructed cluster
  without rerunning clustering or applying any report-side selection.
- Include the first 2,000 successfully filled ROOT records, in write order
  with empty records retained and zero-based ROOT, SIMC and Geant identifiers.
  Lay out 10 columns by 10 rows with one legend per event page. A zero-record
  ROOT output has only an overview page. Interactive sessions share a PDF
  and a ROOT output across their Geant runs.
- SWIF stages one PDF beside each existing ROOT output. Append the PDF
  destination as the `report` column of the packaged `JOBS.tsv` manifest.
  At the checkpoint, atomically publish a copy named
  `<stem>.in-progress.pdf` beside the planned outputs if the worker can
  write there. Retain it under that name. Do not write to the final PDF
  destination, which the existing stage-out handles. On shared publication
  failure, retain the worker-local checkpoint and continue transport.
  Keep the original SIMC source and planned ROOT output paths visible even
  when SWIF stages them under generic local filenames.

## Audited SIMC and Geant truth contract

- Require a checked, exact scalar Float_t SIMC schema for both photon four
  vectors and the common vertex, disallow output name collisions, and mirror
  supported scalar leaf types unchanged from the same checked read. Check
  each consumed row for finite inputs and positive massless momenta/energies
  agreeing within eight relative Float_t epsilons. Do not require unrequested
  entries or channel-specific weights.
- Write ROOT to a sibling stage and publish it only after successful save
  and requested/session row accounting. On a fatal input or event/write
  failure, retain any prior final ROOT and do not publish a completed PDF.
  An already-published PDF checkpoint remains in progress. The completed PDF
  name, event cap, and SWIF final mappings remain the same.
- Write only the common generated vertex `geant_vtx_{x,y,z}_cm` in Hall cm.
  Remove the six duplicate `phot{1,2}_v{x,y,z}` and the two
  `phot{1,2}_hit_front` output branches. Preserve `phot*_hit` as any direct
  crystal entry and `phot*_hit_z` as depth from the actual sensitive front
  plane, snapped to zero there. Use `phot*_hit && phot*_hit_z == 0` for the
  former front flag. All other Geant and mirrored inputs remain unchanged.
  The `nerd` tree now has 39 Geant-defined branches and typically 111
  exclusive/delta or 114 SIDIS branches with canonical SIMC input.
- Add event and per-ancestry raw MeV 40-bin longitudinal profiles and energy
  weighted mean/RMS depths. Cluster `clust_z` and `clust_z_rms` use the
  actual members' raw depth moments, in cm. `phot*_clust_z` copies the
  existing matched cluster's mean or -999. Record bin count and endpoints
  as ROOT metadata. Profiles, truth coordinates and moments do not change
  transport, energy scales, clustering or event selection.
- Disable the legacy UI material setters that did not apply to all relevant
  placed volumes. Keep the CSV-selected default geometry and materials.

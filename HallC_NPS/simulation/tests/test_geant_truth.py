"""Check existing DVCS output for vertex, entry, ancestry and depth invariants."""

import math
import sys
import ROOT


def close(x, y, **kwargs):
    assert math.isclose(x, y, **kwargs), (x, y)


def check(path):
    with ROOT.TFile.Open(path, "READ") as f:
        tree = f.Get("nerd")
        mode = f.Get("nps_replay_mode").GetTitle()
        version = f.Get("nps_cluster_reconstruction_version")
        constant_w0 = f.Get("nps_cluster_centroid_w0")
        if version:
            assert mode == "avnish_wf_calibrated"
            assert version.GetTitle() == "avnish_wf_calibrated_v3" and not constant_w0
            scale = 1.022
        else:
            w0 = constant_w0.GetVal()
            scale = {("wf", 3.6): 1.04, ("pass2", 4.): 1.04,
                     ("avnish_wf_calibrated", 4.): 1.04,
                     ("avnish_wf_calibrated", 3.6): 1.022}[(mode, w0)]
        assert bool(tree.GetBranch("clust_shower_path_cm")) == bool(version)
        for slot in (1, 2):
            for removed in ("vx", "vy", "vz", "hit_front"):
                assert not tree.GetBranch(f"phot{slot}_{removed}")
        n = f.Get("nps_depth_nbins").GetVal()
        lo = f.Get("nps_depth_min_cm").GetVal()
        hi = f.Get("nps_depth_max_cm").GetVal()
        assert n == 40 and lo == 0.
        close(hi, 20.05, abs_tol=1e-12)
        width = (hi - lo) / n
        centers = [lo + (i + .5) * width for i in range(n)]
        seen = dict(front=0, other_surface=0, no_hit_with_deposit=0, empty=0, matched=0)
        for row in tree:
            vertex = (-row.vtx_x, row.vtx_y, row.vtx_z)
            for axis, value in zip("xyz", vertex):
                close(getattr(row, f"geant_vtx_{axis}_cm"), value, abs_tol=1e-12)

            clusters = list(zip(row.clust_X, row.clust_Y, row.clust_Size, row.clust_z, row.clust_z_rms))
            assert all(len(v) == row.nClusters for v in
                       (row.clust_E, row.clust_X, row.clust_Y, row.clust_Size, row.clust_z, row.clust_z_rms))
            if version:
                assert len(row.clust_shower_path_cm) == row.nClusters
                for energy, path_cm in zip(row.clust_E, row.clust_shower_path_cm):
                    close(path_cm, 0.8903 * (math.log(energy / 0.00964) + 0.5) + 2.2844, abs_tol=1.e-12)
            for _, _, _, depth, rms in clusters:
                assert lo <= depth <= hi and 0. <= rms <= hi / 2.
            for stem, energy in (("edep", sum(row.edep) / scale),
                                 ("phot1_edep", max(0., row.phot1_Ecal) * 1000.),
                                 ("phot2_edep", max(0., row.phot2_Ecal) * 1000.)):
                mean = getattr(row, f"{stem}_depth_mean_cm")
                rms = getattr(row, f"{stem}_depth_rms_cm")
                bins = list(getattr(row, f"{stem}_depth_profile_mev"))
                assert len(bins) == n and all(v >= 0. for v in bins)
                total = sum(bins)
                close(total, energy, rel_tol=2.e-7, abs_tol=1.e-10)
                if energy == 0.:
                    assert mean == rms == -999. and total == 0.
                    seen["empty"] += stem == "edep"
                else:
                    assert lo <= mean <= hi and 0. <= rms <= hi / 2.
                    bin_mean = sum(z * e for z, e in zip(centers, bins)) / total
                    bin_rms = math.sqrt(sum(e * (z - bin_mean)**2 for z, e in zip(centers, bins)) / total)
                    assert abs(mean - bin_mean) <= width / 2. + 1.e-6
                    assert abs(rms - bin_rms) <= width / 2. + 1.e-6

            for slot in (1, 2):
                hit = getattr(row, f"phot{slot}_hit")
                x = getattr(row, f"phot{slot}_hit_x")
                y = getattr(row, f"phot{slot}_hit_y")
                z = getattr(row, f"phot{slot}_hit_z")
                if hit:
                    assert lo <= z <= hi and math.isfinite(x) and math.isfinite(y)
                    # Default placements have 2.15 cm pitch and 2.05 cm
                    # sensitive width. A side entry touches a crystal wall.
                    offset = max(abs(v % 2.15 - 1.075) for v in (x, y))
                    assert offset <= 1.025 + 1.e-7
                    if 0. < z < hi:
                        close(offset, 1.025, abs_tol=1.e-7)
                    assert x != -999. and y != -999.
                    seen["front" if z == lo else "other_surface"] += 1
                else:
                    assert x == y == z == -999.
                    if getattr(row, f"phot{slot}_Ecal") > 0.:
                        seen["no_hit_with_deposit"] += 1
                size = getattr(row, f"phot{slot}_clustSize")
                matched_z = getattr(row, f"phot{slot}_clust_z")
                if size < 0:
                    assert matched_z == -999.
                else:
                    xy = tuple(getattr(row, f"phot{slot}_clust_{d}") for d in "xy")
                    assert (*xy, size, matched_z) in [c[:4] for c in clusters]
                    seen["matched"] += 1
        print(f"{path}: {tree.GetEntries()} verified records, {seen}")


if __name__ == "__main__":
    for output in sys.argv[1:]:
        check(output)

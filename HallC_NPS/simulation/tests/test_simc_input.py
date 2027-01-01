"""Smoke-test the DVCS SIMC contract, using simple generated scratch trees."""
import argparse
from array import array
import math
import os
from pathlib import Path
import subprocess
import tempfile

import ROOT

FIELDS = dict(Pgamma1x=0., Pgamma1y=0., Pgamma1z=-150., Egamma1=150.,
              Pgamma2x=0., Pgamma2y=0., Pgamma2z=-125., Egamma2=125.,
              vtx_x=0.01, vtx_y=0.015, vtx_z=0.02)


def fixture(path, variant):
    with ROOT.TFile.Open(str(path), "RECREATE"):
        tree = ROOT.TTree("h10", "SIMC contract fixture")
        data = {}
        for key, value in FIELDS.items():
            if variant == "missing" and key == "Egamma2":
                continue
            code = "D" if variant == "wrong_type" and key == "vtx_z" else "F"
            length = "[1]" if variant == "wrong_shape" and key == "Pgamma1z" else ""
            data[key] = array(code.lower(), [value])
            tree.Branch(key, data[key], key + length + "/" + code)
        ancillary = array("f", [1., 2.])
        tree.Branch("ancillary", ancillary, "ancillary[2]/F")
        uint_value = array("I", [4_000_000_000])
        tree.Branch("uint_value", uint_value, "uint_value/i")
        if variant == "collision":
            tree.Branch("geant_vtx_x_cm", data["vtx_x"], "geant_vtx_x_cm/F")
        elif variant == "shower_path_collision":
            tree.Branch("clust_shower_path_cm", data["vtx_x"], "clust_shower_path_cm/F")
        if variant != "empty":
            tree.Fill()
        if variant == "short_branch":
            # ROOT supports filling individual branches. Deliberately omit
            # one leaf from the second row to test entry-count preflight.
            for branch in tree.GetListOfBranches():
                if branch.GetName() != "Egamma2":
                    branch.Fill()
            tree.SetEntries(2)
        elif variant == "nonfinite":
            data["vtx_x"][0] = float("nan")
            tree.Fill()
        elif variant in ("mismatch", "zero"):
            data["Egamma1"][0] = 200. if variant == "mismatch" else 0.
            if variant == "zero":
                data["Pgamma1z"][0] = 0.
            tree.Fill()
        tree.Write()


def check(executable, preflight_only=False):
    with tempfile.TemporaryDirectory(prefix="dvcs-input-test-") as tmp:
        work = Path(tmp)
        src, out, pdf = (work / file for file in ("input.root", "output.root", "output.pdf"))

        def run(variant, count=2, mode="wf"):
            fixture(src, variant)
            result = subprocess.run(
                [str(executable), str(src), "h10", str(count), str(out), "--batch",
                 "--run", "4253", *(["--avnish_wf_calibrated"] if mode == "avnish_wf_calibrated"
                                    else ["--replay-mode", mode])],
                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                env=dict(os.environ, NPS_DB_CREDENTIALS_FILE=str(work / "missing-credentials")),
            )
            assert not list(work.glob(".geant-root-*")), result.stdout
            return result

        schema_failures = (
            ("missing", "missing required SIMC branch 'Egamma2'"),
            ("wrong_type", "must be an exact scalar Float_t"),
            ("wrong_shape", "must be an exact scalar Float_t"),
            ("collision", "collides with a Geant output branch"),
            ("short_branch", "SIMC branch 'Egamma2' has an inconsistent entry count"),
        )
        def check_shower_path_collision():
            failed = run("shower_path_collision", mode="avnish_wf_calibrated")
            assert failed.returncode != 0, failed.stdout
            assert "clust_shower_path_cm" in failed.stdout, failed.stdout
            assert "collides with a Geant output branch" in failed.stdout, failed.stdout

        if preflight_only:
            for variant, diagnostic in schema_failures:
                failed = run(variant)
                assert failed.returncode != 0 and diagnostic in failed.stdout, failed.stdout
                assert not out.exists() and not pdf.exists()
            check_shower_path_collision()
            assert not out.exists() and not pdf.exists()
            print("DVCS SIMC schema preflight checks passed")
            return

        for mode in ("wf", "pass2", "avnish_wf_calibrated"):
            good = run("valid", mode=mode)
            assert good.returncode == 0, good.stdout
            assert ("Target liquid z (mm) = -50 to 50, radius (mm) = 33.4, "
                    "density (g/cm3) = 0.0708, cover = TargetCover_Al7075") in good.stdout, good.stdout
            with ROOT.TFile.Open(str(out), "READ") as f:
                assert f.Get("nps_replay_mode").GetTitle() == mode
                tree = f.Get("nerd")
                assert tree.GetEntries() == 1 and not tree.GetBranch("ancillary")
                assert tree.GetLeaf("uint_value").GetTypeName() == "UInt_t"
                tree.GetEntry(0)
                assert tree.uint_value == 4_000_000_000
                version = f.Get("nps_cluster_reconstruction_version")
                constant_w0 = f.Get("nps_cluster_centroid_w0")
                if mode == "avnish_wf_calibrated":
                    assert version.ClassName() == "TNamed"
                    assert version.GetTitle() == "avnish_wf_calibrated_v3" and not constant_w0
                    assert tree.GetBranch("clust_shower_path_cm").GetClassName() == "vector<double>"
                    assert len(tree.clust_shower_path_cm) == len(tree.clust_E) == tree.nClusters
                    for energy, path_cm in zip(tree.clust_E, tree.clust_shower_path_cm):
                        assert math.isclose(path_cm, 0.8903 * (math.log(energy / 0.00964) + 0.5) + 2.2844)
                else:
                    assert not version and not tree.GetBranch("clust_shower_path_cm")
                    assert constant_w0.GetVal() == (4. if mode == "pass2" else 3.6)
        previous = out.read_bytes(), pdf.read_bytes()
        check_shower_path_collision()
        assert (out.read_bytes(), pdf.read_bytes()) == previous
        for variant, diagnostic in (
            *schema_failures,
            ("nonfinite", "SIMC entry 1: nonfinite"),
            ("mismatch", "SIMC entry 1: photon 1 must have positive massless"),
            ("zero", "SIMC entry 1: photon 1 must have positive massless"),
        ):
            failed = run(variant, mode="pass2")
            assert failed.returncode != 0 and diagnostic in failed.stdout, failed.stdout
            assert "DONE. Output:" not in failed.stdout
            assert (out.read_bytes(), pdf.read_bytes()) == previous
        short = run("nonfinite", count=1)
        assert short.returncode == 0, short.stdout
        assert "DONE. Output:" in short.stdout
        empty = run("empty")
        assert empty.returncode == 0, empty.stdout
        with ROOT.TFile.Open(str(out), "READ") as f:
            assert f.Get("nerd").GetEntries() == 0
    print("DVCS schema, selected prefix, empty input and prior-output preservation checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--preflight-only", action="store_true", help="run only the schema checks")
    args = parser.parse_args()
    check(args.executable.resolve(), args.preflight_only)

"""Check a completed DVCS companion PDF and optional checkpoint against ROOT.

Requires PyROOT and Poppler's pdftotext. Accepts batch or interactive output.
"""

import argparse
from pathlib import Path
import re
import subprocess

import ROOT


def check_report(root_path, sequential, checkpoint=None):
    pdf_path = checkpoint or (root_path.with_suffix(".pdf") if root_path.suffix == ".root"
                              else Path(f"{root_path}.pdf"))
    text = subprocess.check_output(
        ["pdftotext", "-layout", str(pdf_path), "-"], text=True
    )
    pages = text.rstrip().split("\f")
    root_file = ROOT.TFile.Open(str(root_path))
    assert root_file and not root_file.IsZombie(), root_path
    tree = root_file.Get("nerd")
    assert tree, "ROOT tree nerd is missing"
    mode = root_file.Get("nps_replay_mode").GetTitle()
    version = root_file.Get("nps_cluster_reconstruction_version")
    constant_w0 = root_file.Get("nps_cluster_centroid_w0")
    if version:
        assert mode == "avnish_wf_calibrated"
        assert version.GetTitle() == "avnish_wf_calibrated_v3" and not constant_w0
        overview = " ".join(pages[0].split())
        assert version.GetTitle() in overview
        assert "Centroid W0 Energy-dependent" in overview
        assert "W0(E) = 3.74482 - ln(1 + 0.22360/E)" in overview
        assert "L(E) = 0.8903 * (ln(E/0.00964) + 0.5) + 2.2844 cm" in overview
        assert "E = cluster energy in GeV" in overview
        multiplier = "1.022"
    else:
        w0 = constant_w0.GetVal()
        multiplier = "1.022" if mode == "avnish_wf_calibrated" and w0 == 3.6 else "1.04"
        assert re.search(r"Centroid W0\s+" + re.escape(f"{w0:.1f}") + r"\b", pages[0])
    assert re.search(r"Energy multiplier\s+" + re.escape(multiplier) + r"\b", pages[0])
    written = tree.GetEntries()
    shown = min(written, 2000)
    assert len(pages) == 1 + (shown + 99) // 100
    if checkpoint:
        assert shown == 2000, "checkpoint requires the first 2,000 entries"
        assert "IN PROGRESS" in pages[0]
        assert f"{shown} event records captured" in pages[0]
        assert "ROOT not finalized; final event total pending" in pages[0]
    else:
        assert "IN PROGRESS" not in pages[0]
        assert f"{written} written / {shown} shown" in pages[0]
    for title in ("Oblique detector view", "Plan view (XZ)", "Elevation (YZ)"):
        assert title in pages[0]
    if not shown:
        assert "No events were written" in pages[0]

    for index, page in enumerate(pages[1:]):
        assert ("IN PROGRESS" in page) == bool(checkpoint)
        start, end = index * 100, min(index * 100 + 100, shown)
        assert page.count("Raw MeV per crystal") == 1
        assert page.count("Reconstructed cluster boundary") == 1
        records = re.findall(r"\bROOT (\d+)\s*/\s*SIMC (\d+|-)", page)
        assert [int(row) for row, _ in records] == list(range(start, end))
        if sequential:
            assert [int(simc) for _, simc in records] == list(range(start, end))
        event_labels = re.findall(r"\bG4 -?\d+:(\d+)\s*/\s*(\d+) clusters?(\s*/\s*empty)?", page)
        assert len(event_labels) == end - start
        for row, (g4_event, clusters, empty) in zip(range(start, end), event_labels):
            tree.GetEntry(row)
            assert int(g4_event) == tree.evtNb, row
            assert int(clusters) == tree.nClusters, row
            assert bool(empty) == (not any(e > 0 for e in tree.edep)), row
    root_file.Close()
    print(f"{pdf_path}: {written} ROOT entries, {shown} matched tiles, {len(pages)} pages")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root_output", type=Path)
    parser.add_argument("--sequential", action="store_true",
                        help="also require consecutive SIMC entries beginning at zero")
    parser.add_argument("--checkpoint", type=Path,
                        help="also check a saved in-progress PDF from the same run")
    args = parser.parse_args()
    check_report(args.root_output, args.sequential)
    if args.checkpoint:
        check_report(args.root_output, args.sequential, args.checkpoint)

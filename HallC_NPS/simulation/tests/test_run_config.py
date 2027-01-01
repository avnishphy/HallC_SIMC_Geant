#!/usr/bin/env python3
"""Check DVCS's CSV parser/selection without running Geant transport."""

import csv
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


COLUMNS = (
    "run_min", "run_max", "target", "master_setting", "status", "simc_geometry",
    "geant_beam_energy_gev", "geant_hms_momentum_gev", "geant_hms_angle_deg",
    "geant_nps_angle_deg", "geant_nps_face_distance_cm", "exclusive_2m_rootfile",
    "delta_2m_rootfile", "sidis_2m_rootfile",
)


def assigned(lo, hi, **changes):
    values = dict(zip(COLUMNS, (
        lo, hi, "LH2", "KinC_master", "assigned", "KinC_a",
        "10.54369588", "5.038", "19.36", "17.509", "399.861",
        "/test/excl.csv, root", "/test/delta.root", "/test/sidis.root",
    )))
    values.update(changes)
    return values


class RunConfigTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.folder = Path(scratch.name)
        self.config = self.folder / "simc_configuration.csv"

    def write_settings(self, *rows, columns=COLUMNS):
        with self.config.open("w", newline="") as handle:
            writer = csv.writer(handle)
            writer.writerow([f" {name} " for name in columns])
            for row in rows:
                writer.writerow([f" {row[column]} " for column in columns])

    def invoke(self, *args, expected=0, prompt=None):
        result = subprocess.run(
            [BINARY, "--config-file", self.config, *args],
            input=prompt, text=True, capture_output=True, timeout=15,
        )
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result.stdout, result.stderr

    def selection(self, *args, expected=2):
        return self.invoke(str(self.folder / "not_present.root"), "h10", "1",
                           "--batch", "--replay-mode", "wf", *args, expected=expected)

    def test_csv_list_whitespace_quotes_order(self):
        self.write_settings(assigned(5000, 5000), assigned(4253, 4256))
        listing, log = self.invoke("--list-config")
        rows = [line.split("\t") for line in listing.splitlines()]
        self.assertEqual(rows[1][:4], ["4253", "4256", "KinC_master", "KinC_a"])
        self.assertIn("/test/excl.csv, root", rows[1])
        self.assertIn(str(self.config), log)

    def test_inclusive_selection_and_geometry_fallback(self):
        self.write_settings(assigned(5000, 5000), assigned(4253, 4256))
        for run in (4253, 4254, 4256):
            with self.subTest(run=run):
                log, _ = self.selection("--run", str(run), "--geometry", "KinC_a")
                self.assertIn(f"run {run} (CSV range 4253-4256)", log)
                self.assertIn("Physical NPS face distance used by Geant: 399.861 cm", log)
        auto, _ = self.selection("--geometry", "KinC_a")
        self.assertIn("run 4253 (CSV range 4253-4256)", auto)
        _, error = self.selection("--run", "4257", expected=5)
        self.assertIn("run 4257 not found", error)
        _, error = self.selection("--run", "4254", "--geometry", "KinC_b", expected=5)
        self.assertIn("uses KinC_a, not KinC_b", error)

    def test_avnish_mode(self):
        self.write_settings(assigned(4253, 4256))
        short = ["--avnish_wf_calibrated"]
        long = ["--replay-mode", "avnish_wf_calibrated"]
        for options in (short, long):
            log, _ = self.invoke(str(self.folder / "absent.root"), "--batch", "--run", "4253",
                                 *options, expected=2)
            self.assertIn("avnish_wf_calibrated (version=avnish_wf_calibrated_v3, scale=1.022,", log)
            self.assertIn("W0(E) = 3.74482 - ln(1 + 0.22360/E)", log)
            self.assertIn("clust_shower_path_cm = 0.8903 * (ln(E/0.00964) + 0.5) + 2.2844", log)
        for options in (short + long, long + short):
            _, error = self.invoke(*options, expected=1)
            self.assertIn("only one replay mode", error)

    def test_interactive_prompt_names_authority(self):
        self.write_settings(assigned(4253, 4256))
        log, _ = self.invoke(str(self.folder / "not_present.root"), "--replay-mode", "pass2",
                             prompt="4254\n", expected=2)
        self.assertIn(f"Enter run number from simc_configuration.csv ({self.config})", log)
        self.assertIn("run 4254 (CSV range 4253-4256)", log)

    def test_reject_overlap_and_unassigned(self):
        self.write_settings(assigned(4254, 4255), assigned(4253, 4254))
        _, error = self.invoke("--list-config", expected=4)
        self.assertIn("overlapping run ranges", error)
        unavailable = dict.fromkeys(COLUMNS, "")
        unavailable.update(run_min=4257, run_max=4258, master_setting="KinC_master",
                           target="LH2", status="known_missing")
        self.write_settings(assigned(4253, 4256), unavailable)
        _, error = self.selection("--run", "4258", expected=5)
        self.assertIn("has status known_missing", error)

    def test_conflicting_geometry_requires_run(self):
        self.write_settings(assigned(4253, 4256), assigned(5000, 5000,
                            geant_nps_face_distance_cm="349.902"))
        _, error = self.selection("--geometry", "KinC_a", expected=5)
        self.assertIn("conflicting settings; specify --run", error)
        log, _ = self.selection("--run", "5000", "--geometry", "KinC_a")
        self.assertIn("Geant: 349.902 cm", log)

    def test_reject_invalid_values(self):
        for column, value in (
            ("geant_nps_face_distance_cm", "nan"),
            ("geant_nps_face_distance_cm", "0"),
            ("geant_hms_angle_deg", "inf"),
            ("geant_nps_angle_deg", "15garbage"),
            ("geant_hms_momentum_gev", "12"),
            ("target", "He4"),
            ("run_max", "4256abc"),
            ("run_max", "4250"),
            ("exclusive_2m_rootfile", "relative/file.root"),
        ):
            with self.subTest(column=column, value=value):
                self.write_settings(assigned(4253, 4256, **{column: value}))
                _, error = self.invoke("--list-config", expected=4)
                self.assertIn("line 2", error)

    def test_unsupported_csv_and_legacy_source_are_not_fallbacks(self):
        self.write_settings(assigned(4253, 4256), columns=COLUMNS[:-1])
        _, error = self.invoke("--list-config", expected=4)
        self.assertIn("missing required CSV column sidis_2m_rootfile", error)
        self.config.unlink()
        _, error = self.invoke("--list-config", expected=4)
        self.assertIn(f"cannot open {self.config}", error)
        _, error = self.invoke("unused.root", "--config-source", "kinc", expected=1)
        self.assertIn("alternate --config-source values are no longer supported", error)

    def test_preview_path_must_not_alias_simc_input(self):
        self.write_settings(assigned(4253, 4256))
        output = self.folder / "output.root"
        preview = output.with_suffix(".in-progress.pdf")
        preview.write_text("protected source")
        _, error = self.invoke(str(preview), "h10", "1", str(output), "--batch",
                               "--replay-mode", "wf", "--run", "4253", expected=2)
        self.assertIn("must be different files", error)
        self.assertEqual(preview.read_text(), "protected source")

    def test_ld2_and_invalid_cli_run(self):
        self.write_settings(assigned(4253, 4256, target="LD2"))
        log, _ = self.selection("--run", "4254")
        self.assertIn("KinC_master / KinC_a, LD2", log)
        _, error = self.selection("--run", "4254abc", expected=1)
        self.assertIn("requires a positive integer", error)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: test_run_config.py PATH_TO_DVCS (load Geant4/ROOT and set NPS_SOFT)")
    BINARY = Path(sys.argv.pop()).resolve(strict=True)
    unittest.main()

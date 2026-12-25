"""Exercise the launcher with locally controlled build tools and SWIF."""

import concurrent.futures
import csv
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import unittest

from test_run_config import assigned, COLUMNS


REPO = Path(__file__).resolve().parents[3]
PLANNER = Path("HallC_NPS/simulation/scripts/swif_plan.py")
WRAPPER = "submit_geant4_swif2.sh"
TEST_TOOLS = r"""
from pathlib import Path
import importlib.util
import json
import os
import shutil
import sys
tool, *args = sys.argv[1:]
with open(os.environ["STUB_CALLS"], "a") as log:
    log.write(json.dumps([tool, *args]) + "\n")
if tool == "swif2":
    pass
elif tool == "make":
    nps = Path(args[args.index("-C") + 1])
    for name in ("libDVCS.so", "libTDVCSGlobal2.so", "TDVCSGlobal2Dict_rdict.pcm"):
        (nps / name).write_text("new isolated product")
elif tool == "cmake" and args[0] == "--build":
    shutil.copy2(os.environ["STUB_DVCS"], Path(args[1]) / "DVCS")
elif tool == "cmake":
    Path(args[args.index("-B") + 1]).mkdir()
elif tool != "ldd":
    raise SystemExit("Unexpected stub call")
"""
TEST_DVCS = r"""#!/usr/bin/env python3
import importlib.util
import os
from pathlib import Path
import sys
spec = importlib.util.spec_from_file_location("planner", os.environ["STUB_PLANNER"])
planner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(planner)
rows = planner.assigned_ranges(Path(sys.argv[sys.argv.index("--config-file") + 1]))
print(*planner.RANGE_COLUMNS, sep="\t")
for row in rows:
    print(*(format(row[k], ".17g") if k in planner.PHYSICS else row[k] for k in planner.RANGE_COLUMNS), sep="\t")
"""
LAUNCHER = r"""
swif2() { python3 "$STUB_TOOLS" swif2 "$@"; }
make() { python3 "$STUB_TOOLS" make "$@"; }
cmake() { python3 "$STUB_TOOLS" cmake "$@"; }
ldd() { python3 "$STUB_TOOLS" ldd "$@"; }
export -f swif2 make cmake ldd
exec /bin/bash "$@"
"""


class SwifPlanningTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="dvcs-test-swif-")
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.repo = self.root / "checkout"
        (self.repo / PLANNER.parent).mkdir(parents=True)
        shutil.copy2(REPO / PLANNER, self.repo / PLANNER)
        shutil.copy2(REPO / WRAPPER, self.repo / WRAPPER)
        (self.repo / "NPS_SOFT/trigger").mkdir(parents=True)
        (self.repo / "NPS_SOFT/initdata").mkdir()
        for name in ("TExample.h", "TExample.cxx", "Makefile", "rules.make", "TDVCSGlobal2h",
                     "trigger/triggermap.h"):
            (self.repo / "NPS_SOFT" / name).touch()
        allowlist = REPO / "NPS_SOFT/runtime-initdata.txt"
        shutil.copy2(allowlist, self.repo / "NPS_SOFT")
        for name in allowlist.read_text().splitlines():
            (self.repo / "NPS_SOFT/initdata" / name).touch()
        (self.repo / "NPS_SOFT/initdata/.nps-db-credentials").write_text("synthetic unexpected local file")
        subprocess.run(["git", "init", "--quiet", str(self.repo)], check=True)
        subprocess.run(["git", "-C", str(self.repo), "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                        "commit", "--allow-empty", "--quiet", "-m", "test fixture"], check=True)
        self.config = self.root / "settings.csv"
        self.input = self.root / "simc.root"
        self.input.write_text("test SIMC input placeholder")
        self.output = self.root / "out"
        self.archive = self.root / "runtime.tgz"
        self.calls = self.root / "calls.log"
        tools, dvcs = self.root / "tools.py", self.root / "DVCS"
        tools.write_text(TEST_TOOLS)
        dvcs.write_text(TEST_DVCS)
        dvcs.chmod(0o700)
        self.env = dict(os.environ, STUB_TOOLS=str(tools), STUB_DVCS=str(dvcs),
                        STUB_CALLS=str(self.calls), STUB_PLANNER=str(self.repo / PLANNER),
                        NPS_GEANT4_PLAN_STATE=str(self.root / "state"), NPS_GEANT4_LOG_BASE=str(self.root / "log"))
        self.settings(assigned(4253, 4253, exclusive_2m_rootfile=str(self.input)))

    def settings(self, *rows):
        with self.config.open("w", newline="") as file:
            writer = csv.DictWriter(file, COLUMNS)
            writer.writeheader()
            writer.writerows(rows)

    def plan(self, *args, dry=True, workflow="fixture", archive=None, replay=("--replay-mode", "wf")):
        command = ["bash", "-c", LAUNCHER, "test-launcher", str(self.repo / WRAPPER),
                   "--workflow", workflow, "--tar", str(archive or self.archive), "--config", str(self.config),
                   "--output-dir", str(self.output), "--channel", "excl", *replay, *args]
        if dry:
            command.append("--dry-run")
        return subprocess.run(command, cwd=self.repo, env=self.env, capture_output=True, text=True, timeout=40)

    def before_build(self, result, message):
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertIn(message, result.stderr)
        self.assertFalse(self.calls.exists())

    def test_protected_destinations_and_result_aliases(self):
        self.before_build(self.plan(archive=self.config), "aliases a SIMC input, settings CSV or source file")
        symlink = self.root / "config-alias"
        symlink.symlink_to(self.config)
        self.before_build(self.plan(archive=symlink), "aliases a SIMC input, settings CSV or source file")
        hardlink = self.root / "input-hardlink"
        os.link(self.input, hardlink)
        self.before_build(self.plan(archive=hardlink), "hard-links a SIMC input")
        self.before_build(self.plan(archive=self.repo / WRAPPER), "aliases a SIMC input, settings CSV or source file")
        self.output.mkdir()
        actual = self.root / "actual-output"
        actual.mkdir()
        (self.output / "excl").symlink_to(actual)
        existing = actual / "nps_excl_pi0_a_geant4.in-progress.pdf"
        existing.write_text("prior preview")
        self.before_build(self.plan(), "destination already exists")
        self.assertEqual(existing.read_text(), "prior preview")

    def test_cross_job_archive_and_sidecar_collisions(self):
        other = self.root / "other.root"
        other.write_bytes(b"input")
        self.settings(assigned(4253, 4253, exclusive_2m_rootfile=str(self.input)),
                      assigned(4254, 4254, simc_geometry="KinC_b", exclusive_2m_rootfile=str(other)))
        self.before_build(self.plan(archive=self.output / "excl/nps_excl_pi0_b_geant4.pdf"),
                          "planned destinations collide")
        self.before_build(self.plan(archive=self.output / "excl"), "needed as a directory")
        self.before_build(self.plan(archive=self.output / "excl/nps_excl_pi0_b_geant4.root"),
                          "planned destinations collide")
        self.settings(assigned(4253, 4253, exclusive_2m_rootfile=str(self.input)),
                      assigned(4254, 4254, simc_geometry="a", exclusive_2m_rootfile=str(other)))
        self.before_build(self.plan(), "planned destinations collide")

    def test_numeric_config_error_is_a_preflight_failure(self):
        self.settings(assigned(4253, 4253, exclusive_2m_rootfile=str(self.input), geant_beam_energy_gev="1_0"))
        self.before_build(self.plan(), "invalid geant_beam_energy_gev")

    def test_concurrent_and_repeated_dry_plans(self):
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            results = list(pool.map(lambda _: self.plan(), range(2)))
        self.assertEqual(sorted(result.returncode for result in results), [0, 1],
                         [(result.stdout, result.stderr) for result in results])
        archive = self.archive.read_bytes()
        worker = Path(f"{self.archive}.worker.sh")
        frozen = worker.read_bytes()
        self.assertNotEqual(self.plan(archive=self.root / "another.tgz").returncode, 0)
        self.assertNotEqual(self.plan(workflow="another").returncode, 0)
        with (self.repo / WRAPPER).open("a") as source:
            source.write("\n# checkout changed after planning\n")
        self.assertEqual(self.archive.read_bytes(), archive)
        self.assertEqual(worker.read_bytes(), frozen)
        self.assertEqual(worker.stat().st_mode & 0o222, 0)
        calls = [json.loads(line)[0] for line in self.calls.read_text().splitlines()]
        self.assertEqual(calls.count("make"), 1)
        self.assertNotIn("swif2", calls)

    def test_avnish_replay_worker_argument(self):
        self.before_build(self.plan("--avnish_wf_calibrated"), "only one replay mode")
        completed = self.plan(dry=False, replay=("--avnish_wf_calibrated",))
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        calls = [json.loads(line) for line in self.calls.read_text().splitlines()]
        job, = [call for call in calls if call[:2] == ["swif2", "add-job"]]
        self.assertEqual(job[job.index("--run-one") + 7], "avnish_wf_calibrated")

    def test_stub_submission_references_snapshot_and_releases_no_paths(self):
        completed = self.plan(dry=False)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        calls = [json.loads(line) for line in self.calls.read_text().splitlines()]
        swif = [call for call in calls if call[0] == "swif2"]
        self.assertEqual([call[1] for call in swif], ["create", "add-job", "run"])
        add_job = swif[1]
        self.assertIn(f"file:{self.archive}", add_job)
        self.assertIn(f"file:{self.archive}.worker.sh", add_job)
        self.assertNotIn(f"file:{self.repo / WRAPPER}", add_job)
        with tarfile.open(self.archive) as archive:
            self.assertEqual(archive.extractfile("geant4_runtime/config/simc_configuration.csv").read(),
                             self.config.read_bytes())
            self.assertFalse(any("credentials" in name or "mysql.conf" in name for name in archive.getnames()))
        self.assertIn("reserved by another plan",
                      self.plan(workflow="other", archive=self.root / "other.tgz").stderr)


if __name__ == "__main__":
    unittest.main()

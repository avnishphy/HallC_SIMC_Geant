#!/usr/bin/env python3
"""Validate and reserve every destination before the SWIF launcher builds."""

import argparse
import ctypes
import hashlib
import math
import os
from pathlib import Path
import re
import sys


PHYSICS = (
    "geant_beam_energy_gev", "geant_hms_momentum_gev", "geant_hms_angle_deg",
    "geant_nps_angle_deg", "geant_nps_face_distance_cm",
)
INPUTS = {
    "excl": "exclusive_2m_rootfile", "delta": "delta_2m_rootfile", "sidis": "sidis_2m_rootfile",
}
RANGE_COLUMNS = ("run_min", "run_max", "master_setting", "simc_geometry", "target", *PHYSICS, *INPUTS.values())
JOB_COLUMNS = ("job", "run", "geometry", "channel", "input", "output", "report")
FIELD = re.compile(r'[ \t\r]*(?:"((?:[^"]|"")*)"[ \t\r]*|([^",]*))(?=,|$)')
SETTING = re.compile(r"[A-Za-z0-9_-]+")
RUN = re.compile(r"[0-9]+")
STRTOD = ctypes.CDLL(None, use_errno=True).strtod
STRTOD.argtypes = (ctypes.c_char_p, ctypes.POINTER(ctypes.c_char_p))
STRTOD.restype = ctypes.c_double


def csv_fields(line):
    fields = []
    pos = 0
    while True:
        match = FIELD.match(line, pos)
        if not match:
            raise ValueError("malformed CSV field")
        quoted, plain = match.groups()
        fields.append((plain if quoted is None else quoted.replace('""', '"')).strip(" \t\r\n"))
        if match.end() == len(line):
            return fields
        pos = match.end() + 1


def positive_number(text, name):
    # std::stod uses this same conversion, including hexadecimal floats and
    # rejection of tokens with trailing characters or an out-of-range value.
    encoded = text.encode("ascii")
    end = ctypes.c_char_p()
    ctypes.set_errno(0)
    value = STRTOD(encoded, ctypes.byref(end))
    if "\0" in text or end.value or ctypes.get_errno() or not math.isfinite(value) or value <= 0:
        raise ValueError(f"invalid {name}")
    return value


def assigned_ranges(config):
    # Match DVCS's aligned, line-oriented CSV and assigned range schema.
    ranges = []
    line_no = 1
    try:
        with config.open(encoding="utf-8") as handle:
            header = csv_fields(handle.readline().rstrip("\n"))
            if "" in header or len(set(header)) != len(header):
                raise ValueError("empty or duplicate CSV column")
            missing = set((*RANGE_COLUMNS, "status")) - set(header)
            if missing:
                raise ValueError(f"missing required CSV columns: {', '.join(sorted(missing))}")
            for line_no, line in enumerate(handle, 2):
                if not line.strip():
                    continue
                fields = csv_fields(line.rstrip("\n"))
                if len(header) != len(fields):
                    raise ValueError("wrong number of CSV fields")
                row = dict(zip(header, fields))
                lo, hi = row["run_min"], row["run_max"]
                if not (RUN.fullmatch(lo) and RUN.fullmatch(hi) and 0 < int(lo) <= int(hi) <= 2147483647):
                    raise ValueError("invalid inclusive run_min/run_max range")
                row["run_min"], row["run_max"] = int(lo), int(hi)
                if not SETTING.fullmatch(row["master_setting"]) or row["target"] not in ("LH2", "LD2"):
                    raise ValueError("invalid master_setting or target")
                if row["status"] == "assigned":
                    if not SETTING.fullmatch(row["simc_geometry"]):
                        raise ValueError("invalid simc_geometry")
                    for name in PHYSICS:
                        row[name] = positive_number(row[name], name)
                    beam, momentum, hms, nps, distance = (row[name] for name in PHYSICS)
                    if momentum >= beam or hms >= 90 or nps >= 90:
                        raise ValueError("invalid beam/HMS momentum or spectrometer angle")
                    for name in INPUTS.values():
                        if not row[name].startswith("/") or any(c in row[name] for c in "\t\r\n\0"):
                            raise ValueError(f"invalid absolute path in {name}")
                elif (row["status"] not in ("known_missing", "no_geometry")
                      or any(row[name] for name in ("simc_geometry", *PHYSICS, *INPUTS.values()))):
                    raise ValueError("invalid unassigned range")
                ranges.append(row)
    except ValueError as error:
        raise ValueError(f"{config}, line {line_no}: {error}") from error
    ranges.sort(key=lambda row: row["run_min"])
    for left, right in zip(ranges, ranges[1:]):
        if right["run_min"] <= left["run_max"]:
            raise ValueError("overlapping run ranges")
    rows = [row for row in ranges if row["status"] == "assigned"]
    if not rows:
        raise ValueError("no assigned run ranges")
    return rows


def stripped(token):
    return token.removeprefix("KinC_")


def one_line(path):
    if any(c in str(path) for c in "\t\r\n"):
        raise ValueError(f"path cannot be recorded in the SWIF plan: {path!r}")
    return path


def record_identity(path, names, inodes):
    names.add(path.resolve())
    try:
        info = path.stat()
    except (FileNotFoundError, NotADirectoryError):
        return
    inodes.add((info.st_dev, info.st_ino))


def destinations(jobs, archive, logs):
    yield archive
    yield Path(f"{archive}.sha256")
    yield Path(f"{archive}.worker.sh")
    for job, run, geometry, channel, input_path, output, report in jobs:
        yield output
        yield report
        yield output.with_suffix(".in-progress.pdf")
        yield logs / f"{job}.out"
        yield logs / f"{job}.err"


def destination(path, protected, protected_inodes, state):
    path = one_line(path.parent.resolve() / path.name)
    if path == state or state in path.parents or path in state.parents:
        raise ValueError(f"destination overlaps the submission reservation directory: {path}")
    resolved = path.resolve()
    if resolved in protected:
        raise ValueError(f"destination aliases a SIMC input, settings CSV or source file: {path}")
    try:
        info = path.stat()
    except FileNotFoundError:
        if path.is_symlink():
            raise ValueError(f"destination exists as a symlink: {path}") from None
    else:
        if (info.st_dev, info.st_ino) in protected_inodes:
            raise ValueError(f"destination hard-links a SIMC input, settings CSV or source file: {path}")
        raise ValueError(f"destination already exists: {path}")
    return path


def select_jobs(args, rows):
    kin = stripped(args.kin)
    matching_master = any(stripped(row["master_setting"]) == kin for row in rows)
    selected_geometries = {}
    seen_paths, seen_inodes = set(), set()
    jobs = []
    for row in rows:
        geometry = row["simc_geometry"]
        token = stripped(geometry)
        key = stripped(row["master_setting"]) if matching_master else token
        if kin != "all" and key != kin:
            continue
        if args.geometry and token != stripped(args.geometry):
            continue
        if args.run is not None and not row["run_min"] <= args.run <= row["run_max"]:
            continue
        settings = tuple(row[name] for name in RANGE_COLUMNS[2:])
        if geometry in selected_geometries:
            if selected_geometries[geometry] != settings:
                raise ValueError(f"geometry {geometry} has conflicting CSV ranges; specify --run")
            continue
        selected_geometries[geometry] = settings
        for channel in INPUTS if args.channel == "all" else (args.channel,):
            input_path = Path(row[INPUTS[channel]])
            if args.input_dir:
                input_path = args.input_dir / input_path.name
            input_path = one_line(input_path.resolve())
            if not input_path.is_file() or input_path.stat().st_size == 0:
                raise ValueError(f"missing SIMC input for {geometry}/{channel}: {input_path}")
            info = input_path.stat()
            inode = (info.st_dev, info.st_ino)
            if input_path in seen_paths or inode in seen_inodes:
                raise ValueError(f"duplicate Geant job input: {input_path}")
            seen_paths.add(input_path)
            seen_inodes.add(inode)
            output = (args.output_dir / channel).resolve() / f"nps_{channel}_pi0_{token}_geant4.root"
            jobs.append((f"geant4_{channel}_{token}", args.run or row["run_min"], geometry,
                         channel, input_path, output, output.with_suffix(".pdf")))
    if not jobs:
        raise ValueError("no assigned simc_configuration.csv ranges match the selection")
    return jobs


def write_tsv(path, columns, rows):
    with path.open("w") as file:
        print(*columns, sep="\t", file=file)
        for row in rows:
            print(*row, sep="\t", file=file)


def reserve(args):
    rows = assigned_ranges(args.frozen_config)
    jobs = select_jobs(args, rows)
    protected, inodes = set(), set()
    for path in (args.config, args.frozen_config, args.script):
        record_identity(path, protected, inodes)
    for row in rows:
        for column in INPUTS.values():
            original = Path(row[column])
            record_identity(original, protected, inodes)
            if args.input_dir:
                record_identity(args.input_dir / original.name, protected, inodes)
    protected.update({parent for path in protected for parent in path.parents})

    state = one_line(args.state.resolve())
    archive = args.archive.parent.resolve() / args.archive.name
    logs = args.logs.resolve()
    paths = set()
    for path in destinations(jobs, archive, logs):
        path = destination(path, protected, inodes, state)
        if path in paths:
            raise ValueError(f"planned destinations collide: {path}")
        paths.add(path)
    for path in paths:
        if paths.intersection(path.parents):
            raise ValueError(f"planned destination is also needed as a directory: {path}")

    state.mkdir(parents=True, mode=0o700, exist_ok=True)
    info = state.stat()
    if info.st_uid != os.geteuid() or info.st_mode & 0o077:
        raise ValueError(f"reservation directory must be private to this account: {state}")
    workflow = state / "workflows" / args.workflow
    workflow.parent.mkdir(exist_ok=True)
    claim_dir = state / "paths"
    claim_dir.mkdir(exist_ok=True)
    try:
        workflow.mkdir()
    except FileExistsError:
        raise ValueError(f"workflow name is already reserved: {args.workflow}") from None
    acquired = []
    try:
        for path in sorted(paths):
            claim = claim_dir / hashlib.sha256(os.fsencode(path)).hexdigest()
            try:
                with claim.open("x") as file:
                    print(args.workflow, path, sep="\t", file=file)
            except FileExistsError:
                raise ValueError(f"destination is reserved by another plan: {path}") from None
            acquired.append(claim)
            destination(path, protected, inodes, state)
        write_tsv(args.job_plan, JOB_COLUMNS, jobs)
        write_tsv(args.ranges, RANGE_COLUMNS, (
            (format(row[column], ".17g") if column in PHYSICS else row[column] for column in RANGE_COLUMNS)
            for row in rows
        ))
        args.receipt.write_text("\n".join(map(str, (workflow, *acquired))) + "\n")
    except BaseException:
        for claim in acquired:
            claim.unlink()
        workflow.rmdir()
        raise
    print(archive)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("config", "frozen-config", "script", "archive", "logs", "state", "output-dir",
                 "input-dir", "job-plan", "ranges", "receipt"):
        parser.add_argument(f"--{name}", type=Path, required=name != "input-dir")
    parser.add_argument("--workflow", required=True)
    parser.add_argument("--kin", required=True)
    parser.add_argument("--geometry", default="")
    parser.add_argument("--run", type=int)
    parser.add_argument("--channel", choices=("all", *INPUTS), required=True)
    try:
        reserve(parser.parse_args())
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(f"SWIF plan rejected: {error}")


if __name__ == "__main__":
    main()

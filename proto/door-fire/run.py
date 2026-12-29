"""Run the door trial with a coverage-instrumented quad executable."""
import argparse
import csv
import itertools
import os
import re
import subprocess
import sys
import tempfile
from decimal import Decimal
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SOURCE = [ROOT / "examples/thermal.quad", ROOT / "tests/data/elab/detail.quad"]
SCHEDULE = ["--set", "door.available=1@720s", "--set", "door.available=0@740s"]
OUTPUTS = ("toWarning", "toCrossing")


def room_source(hot_cell, conductance):
    cells = []
    for i in range(4):
        temperature = 312 if i == hot_cell else 288
        cells.append(f"c{i}: {{ temperature: {temperature}K, capacity: 2500J/K }}")
    return (
        'room: #TrialRoom & { model: "fine", spread: 0K, coarse: { capacity: 10000J/K },\n'
        + "    fine: { " + ", ".join(cells) + f", conductance: {conductance}W/K }} }}\n"
    )


def switch(at, fine):
    value = "true" if fine else "false"
    return ["--set", f"room.detailNeeded={value}@{at}s"]


def controller(policy, thresholds, opened):
    if policy == "fine":
        return []
    if policy == "retained":
        return switch(0, False)
    if policy == "authored":
        return switch(0, False) + (switch(720, True) + switch(740, False) if opened else [])
    # Either initial boundary is possible. Both arms use the same 20 K maximum rise.
    # If the hotter placement could reach any consumer threshold, preserve its history.
    if any(312 + 20 >= threshold for threshold in thresholds):
        return switch(740, False)
    return switch(0, False)


def numeric(token):
    return Decimal(token.lstrip("~"))


def counts(profdata, profile):
    output = subprocess.check_output(
        [profdata, "show", "--all-functions", profile], text=True
    )
    found = {}
    for name in ("room.c:d_advance", "rate.c:advance"):
        match = re.search(r"^\s*" + re.escape(name) + r":\n(?:    [^\n]+\n)*?    Function count: (\d+)", output, re.M)
        if not match:
            raise ValueError(f"No profiling counter for {name}. Build quad with Clang instrumentation.")
        found[name] = int(match[1])
    return found


def run(binary, profdata, tmp, layout, opened, readers, policy, conductance):
    hot_cell = 0 if layout == "near" else 3
    room = tmp / "layout.quad"
    room.write_text(room_source(hot_cell, conductance))
    files = [*SOURCE, HERE / "policy.quad", room, HERE / "door.quad", HERE / "fire.quad",
             HERE / "observer.quad", *(HERE / f"{name}.quad" for name in readers)]
    if policy == "retained":
        bit = tmp / "layout-bit.quad"
        bit.write_text(f"sensor: {{ nearHot: {int(hot_cell == 0)} }}\n")
        files.extend([HERE / "retained.quad", bit])
    else:
        files.append(HERE / "sensor.quad")
    command = [binary, "run", *files]
    profile = tmp / "quad.profraw"
    env = dict(os.environ, LLVM_PROFILE_FILE=str(profile))
    # Discover each reader's requirements from compiled source. This validation run
    # has its own profile and does not contribute to the work reported for the trial.
    fields = [f"{name}.{field}" for name in readers for field in ("warning", "crossing")]
    declared = subprocess.check_output(
        [*command, "--until", "1s", "--every", "1s", "--show", ",".join(fields)],
        env=dict(env, LLVM_PROFILE_FILE=str(tmp / "schema.profraw")), text=True,
    )
    thresholds = [numeric(token) for token in declared.splitlines()[1].split()[1:]]
    fields = [f"{name}.{field}" for name in readers for field in OUTPUTS]
    stocks = ["room.coarse.energy", *(f"room.fine.c{i}.energy" for i in range(4))]
    inputs = SCHEDULE if opened else []
    profile.unlink(missing_ok=True)
    trace = subprocess.check_output(
        [*command, *controller(policy, thresholds, opened), *inputs, "--until", "1200s", "--every", "1s",
         "--show", ",".join([*fields, *stocks])], env=env, text=True,
    )
    events = dict.fromkeys(fields)
    samples = trace.splitlines()[1:]
    if len(samples) != 1201:
        raise ValueError("Incomplete observation trace")
    for t, line in enumerate(samples):
        tick, *values = map(numeric, line.split())
        if tick != t:
            raise ValueError(f"Unexpected time {tick}")
        for field, value in zip(fields, values):
            if events[field] is None and value >= 0:
                events[field] = t
        expected = 2940000 + (2500 * max(0, min(t - 720, 20)) if opened else 0)
        actual = sum(values[len(fields):])
        if actual != expected:
            raise ValueError(f"Energy mismatch at {t}: {actual} vs {expected}")
    return events, counts(profdata, profile)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("quad", type=Path)
    parser.add_argument("llvm_profdata")
    parser.add_argument("--conductance", type=int, choices=(0, 10), default=0)
    args = parser.parse_args()
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["layout", "door", "observers", "policy", "reader", "warn_s", "cross_s",
                     "reference_warn_s", "reference_cross_s", "warning_verdict", "fine_calls", "rate_calls"])
    with tempfile.TemporaryDirectory() as work:
        for layout, opened, readers in itertools.product(
                ("near", "far"), (True, False), (("person",), ("second",), ("person", "second"))):
            reference = None
            for policy in ("fine", "authored", "demand", "retained"):
                events, work_counts = run(args.quad.resolve(), args.llvm_profdata, Path(work),
                                          layout, opened, readers, policy, args.conductance)
                if policy == "fine":
                    reference = events
                for name in readers:
                    warning = events[f"{name}.toWarning"]
                    crossing = events[f"{name}.toCrossing"]
                    truth = reference[f"{name}.toCrossing"]
                    if truth is None:
                        verdict = "pass" if warning is None else "false alarm"
                    elif warning is None:
                        verdict = "miss"
                    else:
                        verdict = "pass" if warning <= truth - 4 else "late"
                    writer.writerow([layout, "opens" if opened else "closed", "+".join(readers),
                                     policy, name, warning, crossing, reference[f"{name}.toWarning"], truth, verdict,
                                     work_counts["room.c:d_advance"], work_counts["rate.c:advance"]])


if __name__ == "__main__":
    main()

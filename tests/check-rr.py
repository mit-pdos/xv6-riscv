"""Check an rrtest console transcript from a one- or two-CPU xv6 build."""

import argparse
from pathlib import Path
import re


def check(log, cpus):
    batches = re.findall(
        r"rrtest workers: (\d+) (\d+) (\d+)(.*?)rrtest workers: finished",
        log, re.S,
    )
    if not batches or "panic:" in log or "rrtest workers: FAIL" in log:
        raise ValueError("missing completed workload, or kernel/workload failure")
    a, b, c, body = batches[-1]
    workers = {int(a), int(b), int(c)}
    ticks = [tuple(map(int, row)) for row in re.findall(
        r"rrtick cpu=(\d+) pid=(\d+) slice=(\d+)", body
    )]
    if len(workers) != 3 or {pid for _, pid, _ in ticks} != workers:
        raise ValueError("expected timer records from three distinct workers")
    if {cpu for cpu, _, _ in ticks} != set(range(cpus)):
        raise ValueError("trace did not show workers on all requested CPUs")

    if cpus == 2:
        if "procstest: PASS" not in log:
            raise ValueError("missing successful procstest")
        return "PASS: three workers finished across two CPUs and procstest passed"

    # Check the first two full rotations after the gate opens. Skip an
    # initial partial slice in case a worker resumed mid-turn.
    start = next((i for i, (_, _, n) in enumerate(ticks) if n == 1), len(ticks))
    turns = []
    for offset in range(6):
        group = ticks[start + offset * 5:start + (offset + 1) * 5]
        if [n for _, _, n in group] != [1, 2, 3, 4, 5]:
            raise ValueError(f"turn {offset + 1} did not last five ticks: {group}")
        if len({pid for _, pid, _ in group}) != 1:
            raise ValueError(f"PID changed inside turn {offset + 1}")
        turns.append(group[0][1])
    if set(turns[:3]) != workers or turns[:3] != turns[3:]:
        raise ValueError(f"unexpected rotation: {turns}")
    return f"PASS: five ticks per turn, PID order {turns}"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cpus", type=int, choices=[1, 2])
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        print(check(args.log.read_text(errors="replace"), args.cpus))
    except ValueError as error:
        raise SystemExit(f"FAIL: {error}")

"""Replay the same real v4 trials with recording off and on, including rejected proposals."""
import argparse
import concurrent.futures
import json
from copy import deepcopy
from pathlib import Path
import re
import subprocess
import time

SIM = Path(__file__).resolve().parents[1] / "sim"
CASES = ["TRA-154", "TRA-101", "TRB-101", "TRC-101", "TRD-101", "TRE-101",
         "TBA-157", "TBB-157", "TBC-157", "TBD-157", "TBE-157",
         "Cnormal-104", "Chungry-104", "Ctired-104", "Calone-104", "B12-104",
         "A80-120", "SBB-112"]


def normalized(text):
    return re.sub(r"(?m)^  inference_ms=[0-9.]+$", "", text)


def replay(root, case, previous):
    arm, seed = case.split("-")
    cmd = ["--forest", "--trial", arm, seed]
    modes = {"off": ["./fishsim"], "on": ["./fishsim"]}
    if previous:
        modes["baseline"] = [str(previous)]
    logs = {}
    for mode, binary in modes.items():
        record = ["--record-decisions", str(root / case)] if mode == "on" else []
        start = time.monotonic()
        output = subprocess.run(binary + cmd + record, cwd=SIM, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, check=True, timeout=90).stdout.decode()
        (root / (case + "." + mode + ".log")).write_text(output)
        logs[mode] = normalized(output)
        (root / (case + "." + mode + ".seconds")).write_text(str(time.monotonic()-start))
    assert len(set(logs.values())) == 1, case
    return case


def check(root, case):
    from forest_dataset import load, validate
    dataset = load(root / case)
    validate(dataset)
    output = (root / (case + ".on.log")).read_text().split("trial-start ")[1]
    blocks = re.findall(r"\[decision-debug request=(\d+) uid=(\w+) name=\w+\]\n(.*?)\[/decision-debug\]", output, re.S)
    replies = [r for r in dataset["model_requests"] if r["kind"] == "reply"]
    assert len(blocks) == len(replies) > 0
    for (req, uid, block), reply in zip(blocks, replies, strict=True):
        assert (int(req), uid) == (reply["request_id"], reply["uid"])
        for label, field in (("model_input", "input"), ("raw_output", "raw_output"),
                             ("input_tokens", "input_tokens"), ("output_tokens", "output_tokens")):
            value = re.search(rf"^  {label}:(.*)$", block, re.M)[1]
            if field.endswith("tokens"):
                assert list(map(int, value.split())) == reply[field]
            else:
                assert value.strip() == reply[field].strip()
        assert abs(float(re.search(r"inference_ms=([\d.]+)", block)[1]) - reply["inference_ms"]) < .00051
    # Match every reply to its logged executor, including ignored and protected requests.
    debug = [dict(f.split("=", 1) for f in line.split()[1:]) for line in output.splitlines()
             if line.startswith("forest-decision ")]
    applied = [d for d in dataset["decisions"] if d.get("request_id")]
    for d, line in zip(applied, [s for s in debug if s["request"] != "0"], strict=True):
        assert d["request_id"] == int(line["request"]) and d["actor"] == line["species"]
        for key in ("model_goal", "selected", "executed", "source", "reason", "phase", "action_request"):
            assert str(d[key]) == line[key], (case, key, d, line)
    if case == "TRA-154":
        d, = [d for d in applied if d["request_id"] == 11]
        assert d["reply_status"] == "overridden" and d["reason"] == "give_space"
        assert d["model_goal"] == "follow_friend" and d["executed"] == "walk_alone"
        assert d["view"]["memories"][0]["belief"]["hunger"] == 0
        assert dataset["observations"][-1]["memory"]["belief"]["hunger"] == 61
        assert dataset["interactions"][-1]["reason"] == "wants_alone"
    return len(replies)


def check_boundaries(root):
    from forest_dataset import load, validate, visible_snapshot
    data = load(root / "TRA-154")
    decision = next(d for d in data["decisions"] if d.get("request_id") == 11)
    v = visible_snapshot(decision, data["manifest"]["uids"])
    assert v["memories"][0]["age_ms"] == 34 and v["memories"][0]["actor"] == "peer"
    assert "wants_alone" not in json.dumps(v) and "request_id" not in v
    for mutation in ("hidden", "later", "label", "missing"):
        bad = deepcopy(data)
        d = bad["decisions"][decision["decision_id"] - 1]
        if mutation == "hidden":
            d["view"]["memories"][0]["private_reason"] = "wants_alone"
        elif mutation == "later":
            d["view"]["memories"][0] = bad["observations"][-1]["memory"]
        elif mutation == "label":
            d["training"]["teacher_label"] = d["selected"]
        else:
            bad["outcomes"].pop()
        try:
            validate(bad)
        except ValueError:
            continue
        raise AssertionError(mutation)
    print("Rejected hidden cause, future evidence, automatic teacher label and incomplete outcome stream")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("--baseline", type=Path)
    p.add_argument("--jobs", type=int, default=3)
    p.add_argument("--check-only", action="store_true")
    a = p.parse_args()
    if not __debug__:
        p.error("Run without -O")
    root = a.root.resolve()
    if not a.check_only:
        root.mkdir(parents=True, exist_ok=False)
        previous = a.baseline.resolve() if a.baseline else None
        with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
            for case in pool.map(lambda c: replay(root, c, previous), CASES):
                print("Matched", case, flush=True)
    replies = sum(check(root, case) for case in CASES)
    check_boundaries(root)
    # Identical observable evidence yields identical character views across different hidden causes.
    for role, seed in (("R", 101), ("B", 157)):
        def views(arm):
            path = root / f"T{role}{arm}-{seed}" / "decisions.jsonl"
            return [json.loads(line)["view"] for line in path.read_text().splitlines()]
        assert views("C") == views("D") and views("B") == views("E")
    print("Verified", len(CASES), "runs,", replies, "real replies and four private-view pairs")


if __name__ == "__main__":
    main()

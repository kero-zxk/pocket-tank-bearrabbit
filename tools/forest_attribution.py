"""Paired attribution controls. Run from sim after building fishsim."""
import argparse
import csv
import json
import re
import statistics
from pathlib import Path
from forest_trials import run, compare

CASES = [(f"T{role}{arm}", seed) for seed in range(101, 161)
         for role in "RB" for arm in "ABCDE"]


def rows(text, tag):
    return [dict(field.split("=", 1) for field in line.split()[1:])
            for line in text.splitlines() if line.startswith(tag + " ")]


def measure(path, arm, seed):
    raw = path.read_text()
    assert raw.startswith("advisor: schema v4, greedy decoding")
    pre, post = raw.split("trial-start ")
    post = "trial-start " + post
    who = "Rabbit" if arm[1] == "R" else "Bear"
    peer = "Bear" if who == "Rabbit" else "Rabbit"
    case = arm[2]
    event, = rows(pre, "forest-social")
    cause = dict(A="tired", B="tired", C="hunger", D="wants_alone", E="wants_alone")[case]
    assert (event["reason"], event["actor"], event["target"], event["event"], event["together_ms"]) == (
        cause, peer, who, "leave", "1600")
    exposure, = rows(pre, "fixture-exposure")
    actual, visible = int(exposure["actual_frames"]), int(exposure["visible_frames"])
    assert (actual > 0) == (case != "E")
    assert visible == (actual if case in "ACD" else 0)
    trace = rows(pre, "forest-attribution")
    assert all(t["actor"] == who and t["id"] == "1" for t in trace)
    assert [t["stage"] for t in trace] == ["begin"] + ["revise"]*(2 if visible else 0) + ["expired"]
    assert all(sum(int(t[k]) for k in ("unknown", "social", "fatigue", "hunger")) == 100 for t in trace)
    end = trace[-1]
    assert end["guess"] == ("fatigue" if case == "A" else "hunger" if visible else "unknown")
    assert end["sim_ms"] == "72000" and float(end["expectation"]) == (-.315 if visible else -.9)
    start, = rows(post, "trial-start")
    assert (start["arm"], int(start["seed"]), start["world"], start["hz"], start["seconds"], start["sim_ms"]) == (
        arm, seed, "4321", "60", "30", "72000")
    events = rows(post, "forest-social")
    for species in ("Bear", "Rabbit"):
        a, b = [r for r in rows(post, "forest-memory") if r["species"] == species]
        assert int(a["count"]) == 1
        assert int(b["count"]) == 1 + sum(int(e[species.lower()+"_remembered"]) for e in events)
    assert all(e["bear_familiarity_delta"] == e["rabbit_familiarity_delta"] == "0" for e in events)
    requests = re.findall(r"\[decision-debug request=(\d+) uid=(\w+) name=\w+\]", post)
    decisions = rows(post, "forest-decision")
    assert requests == [(d["request"], d["uid"]) for d in decisions if d["request"] != "0"]
    replies = [int(r["replies"]) for r in rows(post, "trial-end")]
    assert len(replies) == 2 and min(replies) > 0
    times = [float(t) for t in re.findall(r"inference_ms=([0-9.]+)", post)]
    assert len(requests) == sum(replies) == len(times) == post.count("  model_input: ") == post.count("  raw_output: ")
    assert min(times) > 0
    first = next(o for o in rows(post, "forest-offer") if o["actor"] == who)
    assert first["gate"] == "eligible" and first["sim_ms"] == "72016"
    sent = [e for e in events if e["event"] == "invite" and e["actor"] == who]
    complete = [e for e in events if e["event"] == "stay_completed"]
    follows = [r for r in rows(post, "forest-follow") if r["actor"] == who and r["fresh"] == "1"]
    deferred = sum(int(r["deferred"]) for r in follows)
    movement, = rows(post, "trial-learning")
    result = dict(arm=arm, seed=seed, observer=who, cause=cause, actual=actual, visible=visible,
                  guess=end["guess"], expectation=end["expectation"], willingness=float(first["willingness"]),
                  candidate=int(first["candidate"]), sent=int(bool(sent)), complete=int(bool(complete)),
                  follows=len(follows), deferred=deferred, distance=float(movement["mean_distance"]),
                  replies=len(times), mean_ms=statistics.mean(times))
    # Keep the raw observation time and action for the paired meal controls.
    if case in "CD":
        trace += rows(pre, "fixture-cue")
    clean = re.sub(r"(?m)^  inference_ms=[0-9.]+$", "", post.replace("arm="+arm, "arm=X"))
    baseline = (clean.split("forest-offer ")[0], first["roll"])
    return result, times, baseline, (trace, clean)


def analyze(root):
    assert json.loads((root/"manifest.json").read_text())["runs"] == len(CASES)
    data, times = [], []
    for seed in range(101, 161):
        for role in "RB":
            controls, starts = {}, []
            for case in "ABCDE":
                arm = "T"+role+case
                result, timing, baseline, pair = measure(root / "logs" / f"{arm}-{seed}.log", arm, seed)
                data.append(result)
                times.extend(timing)
                starts.append(baseline)
                controls[case] = pair
            assert len(set(starts)) == 1, (role, seed)
            assert controls["C"] == controls["D"], ("same meal", role, seed)
            assert controls["B"] == controls["E"], ("same lack of clues", role, seed)
    print("Matched starts and 240 paired hidden-cause checks")
    print("Delivered", len(times), "mean ms", statistics.mean(times), "median", statistics.median(times))
    with (root/"per-run.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=data[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(data)
    with (root/"results.csv").open("w", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(["arm", "observer", "n", "cause", "guess", "expectation", "first_willingness",
                         "candidate_runs", "invited_runs", "completed_runs", "fresh_follow", "deferred",
                         "mean_distance_px", "replies"])
        for arm in sorted(set(d["arm"] for d in data)):
            group = [d for d in data if d["arm"] == arm]
            first = group[0]
            row = [arm, first["observer"], len(group), first["cause"], first["guess"], first["expectation"],
                   round(statistics.mean(d["willingness"] for d in group), 6),
                   *(sum(d[k] for d in group) for k in ("candidate", "sent", "complete", "follows", "deferred")),
                   round(statistics.mean(d["distance"] for d in group), 3), sum(d["replies"] for d in group)]
            writer.writerow(row)
            print(*row)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--jobs", type=int, default=5)
    parser.add_argument("--analyze-only", action="store_true")
    parser.add_argument("--compare", type=Path)
    args = parser.parse_args()
    if not __debug__ or args.jobs < 1:
        parser.error("Enable Python assertions and use at least one job")
    if not args.analyze_only:
        run(args.output, args.jobs, CASES)
    analyze(args.output)
    if args.compare:
        compare(args.output, args.compare, CASES)

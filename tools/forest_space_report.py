"""Reproduce Step 10.1 from closed, sampled recordings. No behavior generation."""
import argparse
from collections import Counter
import csv
from pathlib import Path

from forest_dataset import load, require, validate


def write_csv(path, rows):
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def review(path, runs, checks, cues):
    data = load(path)
    validate(data)
    meta = data["manifest"]
    require(meta["space_learning"] and meta["decoding"] == "sampled" and meta["hz"] == 60
            and data["summary"]["end_ms"] >= 3600000, "sampled hour")
    replies = {r["request_id"]: r for r in data["model_requests"] if r["kind"] == "reply"}
    exits = {e["interaction_id"]: e for e in data["interactions"] if e["kind"] == "leave"}
    actions = [d for d in data["decisions"] if d["kind"] == "action"]
    for s in data["space"]:
        e = exits[s["exit_event"]]
        if s["kind"] == "visible_step_back":
            for who, action in [(s["actor"], "follow_friend"), (e["actor"], "step_back")]:
                require(any(e["seq"] < d["seq"] < s["seq"] and d["actor"] == who and
                            d["executed"] == action and d["phase"] == "walk" for d in actions), action)
        cues.append(dict(run=path.name, **s))
    for who in ("Bear", "Rabbit"):
        count = Counter(s["kind"] for s in data["space"] if s["actor"] == who)
        for d in actions:
            p = d["follow"]
            if d["actor"] != who or not p or not p.get("exit_event") or not p["fresh"]:
                continue
            m = replies[p["request_id"]]
            require(m["actor"] == who and d["request_id"] == m["request_id"], "follow owner")
            require((d["executed"], d["source"]) == (("walk_alone", "social_rule") if p["deferred"]
                    else ("follow_friend", "model")), "execution")
            flip = (p["roll"] < p["neutral"]) != p["deferred"]
            count["fresh"] += 1
            count["wait" if p["deferred"] else "follow"] += 1
            if flip:
                count["to_wait" if p["deferred"] else "to_follow"] += 1
            checks.append(dict(run=path.name, actor=who, ms=d["sim_ms"], decision=d["decision_id"],
                               estimate=d["view"]["space"]["estimate"], **p, changed_if_neutral=flip,
                               executed=d["executed"], phase=d["phase"], source=d["source"],
                               inference_ms=m["inference_ms"], raw_output=m["raw_output"]))
        runs.append(dict(run=path.name, actor=who, replies=sum(x["actor"] == who for x in replies.values()),
                         **{k: count[k] for k in ("fresh", "wait", "follow", "to_wait", "to_follow",
                            "visible_step_back", "invited_after_follow", "invited_later")}))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    runs, checks, cues = [], [], []
    for seed in range(101, 105):
        review(args.input / f"s{seed}", runs, checks, cues)
    args.output.mkdir(exist_ok=True, parents=True)
    for name, rows in (("summary", runs), ("follow", checks), ("updates", cues)):
        write_csv(args.output / (name+".csv"), rows)
        print(name, len(rows))


if __name__ == "__main__":
    main()

"""Step 10.2: audit four matched worlds per diet. One row per actual bite or logged opportunity."""
import argparse
from collections import Counter
import json
from pathlib import Path
from statistics import mean, median

from forest_dataset import require
from forest_life import save, summarize, ROLES


def stream(root, name):
    with (root / (name + ".jsonl")).open() as f:
        for line in f:
            yield json.loads(line)


def review(root, mode, totals, meals, offers):
    meta = json.loads((root / "manifest.json").read_text())
    require(meta.get("diet", "legacy") == mode and meta["space_learning"], "diet or space")
    require(meta["social_seed"] == int(root.name[1:]) and meta["decoding"] == "sampled" and
            meta["model_schema"] == 4 and meta["hz"] == 60, "fixed sampled model")
    life = summarize(root)[0]  # includes complete request, order, FIFO, interaction and private-view validation
    responses = {x["request_id"]: x for x in stream(root, "model_requests") if x["kind"] == "reply"}
    cases = {role: Counter() for role in ROLES}
    temptations = {}
    by_role = {role: [] for role in ROLES}
    for m in responses.values():
        c = cases[m["actor"]]
        c["model_" + m["goal"]] += 1
        if int(m["input"].split()[3]) < 2:
            c["low_requests"] += 1
            c["low_seek"] += m["goal"] == "seek_food"
    for d in stream(root, "decisions"):
        if d["kind"] != "action":
            continue
        role, ms = d["actor"], d["sim_ms"]
        c, pre, post = cases[role], d["view"]["self"], d["after_tick"]
        delta = post["eaten"] - pre["eaten"]
        rate = .0135 if mode != "legacy" else .01+.007*d["view"]["personality"]["bold"]/9
        require(abs(post["hunger"] - min(10, max(0, pre["hunger"] - delta*4.3) + rate/60)) < 2e-6,
                "metabolism or meal effect")
        check = d.get("food_check")
        if check and (check["kind"] not in ("cooldown","consumed_request") or d["model_goal"] == "seek_food"):
            passed = check["roll"] is not None and check["roll"] < check["probability"]
            if check["kind"] == "nearby_food":
                c["proximity_checks"] += 1
                c["snack_attempts"] += passed
                if passed:
                    temptations[role] = d
            elif d["model_goal"] == "seek_food" and d["reply_status"] == "overridden" and pre["hunger"] < 2:
                c["blocked_low_seeks"] += 1
            offers.append(dict(mode=mode, run=root.name, actor=role, sim_ms=ms, decision=d["decision_id"],
                               hunger=pre["hunger"], **check, passed=passed, model_request=d["request_id"],
                               executed=d["executed"], source=d["source"]))
        if delta != 1:
            continue
        src = d["source"]
        origin = temptations[role] if src == "food_rule" else None
        req = d["action_request"]
        if src == "model":
            require(responses[req]["goal"] == "seek_food", "wrong food request")
        if origin:
            require(origin["segment_id"] == d["segment_id"], "snack segment")
        row = dict(mode=mode, run=root.name, actor=role, sim_ms=ms, decision=d["decision_id"],
                   source=src, model_request=req or None, interest_decision=origin["decision_id"] if origin else None,
                   hunger=pre["hunger"], hunger_after=post["hunger"], energy=pre["energy"],
                   energy_after=post["energy"], low=pre["hunger"] < 2, x=post["x"], y=post["y"])
        meals.append(row)
        by_role[role].append(row)
        c[src+"_meals"] += 1
        c["low_"+src+"_meals"] += row["low"]
    for r in life:
        role = r["actor"]
        taken, c = by_role[role], cases[role]
        gaps = [(b["sim_ms"]-a["sim_ms"])/1000 for a,b in zip(taken, taken[1:])]
        if mode in ("normal", "preferences"):
            for a, b in zip(taken, taken[1:]):
                require(b["sim_ms"]-a["sim_ms"] >= 60000 or b["hunger"] > 8, "nonurgent meal cooldown")
                require(not b["model_request"] or b["model_request"] != a["model_request"]
                        or b["hunger"] > 8, "repeated meal request")
        require(len(taken) == r["meals"] and sum(x["low"] for x in taken) == r["low_meals"], "meal count")
        require(r["replies"] == sum(r.get(k,0) for k in ("adopted","protected","rule","food_rule","interest_rule","fallback")),
                "delivery attribution")
        keys = ("meals","low_meals","avg_hunger","max_hunger","avg_energy","avg_bored","rest_bouts","tired",
                "traveled","explore_samples","follow_samples","together_samples","sent","completed","familiarity",
                "mean_expectation","replies","adopted","p50_ms","max_same_goal")
        fields = ("model_seek_food","model_follow_friend","model_explore","low_requests","low_seek",
                  "blocked_low_seeks","proximity_checks","snack_attempts","model_meals","food_rule_meals",
                  "fallback_meals","low_model_meals","low_food_rule_meals")
        totals.append(dict(mode=mode, run=root.name, actor=role, **{k:r[k] for k in keys}, **{k:c[k] for k in fields},
                           median_gap_s=median(gaps) if gaps else None, min_gap_s=min(gaps,default=None),
                           mean_hunger_at_meal=round(mean(t["hunger"] for t in taken),4)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path, help="Step 10.1 recording directory")
    parser.add_argument("input", type=Path, help="metabolism, normal and preferences directories")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    totals, meals, offers = [], [], []
    for mode in ("legacy", "metabolism", "normal", "preferences"):
        for seed in range(101,105):
            root = (args.baseline if mode == "legacy" else args.input/mode)/f"s{seed}"
            review(root, mode, totals, meals, offers)
            print(mode, seed, [x["meals"] for x in totals[-2:]], flush=True)
    args.output.mkdir(exist_ok=True, parents=True)
    for table, rows in (("runs", totals), ("meals", meals), ("opportunities", offers)):
        save(args.output/(table+".csv"),rows)


if __name__ == "__main__":
    main()

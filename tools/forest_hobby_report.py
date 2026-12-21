"""Step 10.3. Audit paired, fixed-clock worlds and attribute stump decisions to observable events."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
from statistics import mean

from forest_dataset import require
from forest_life import save, summarize, sample_rows


def stream(case, name):
    with (case / (name + ".jsonl")).open() as f:
        for line in f:
            yield json.loads(line)


def audit(case, enabled, runs, history, replies, excerpts):
    meta = json.loads((case / "manifest.json").read_text())
    require(meta["diet"] == "preferences" and meta["space_learning"] and
            meta.get("stump_hobby", False) == enabled, "condition")
    life = summarize(case)[0]
    samples = sample_rows(case)
    events = list(stream(case, "interactions"))
    responses = {e["interaction_id"]:e for e in events if e["kind"] in ("accept", "decline")}
    ends = {e["interaction_id"]:e for e in events if e["kind"] not in ("invite", "accept")}
    models = list(stream(case, "model_requests"))
    counts = Counter()
    # Keep one matching personal episode per selected run, including the model alternatives.
    # Select by outcome, not by the episode numbers or the exact timing of the run.
    featured = None
    if enabled and case.name in ("s101", "s104"):
        for answer in stream(case, "decisions"):
            if answer["kind"]!="respond" or not answer["view"].get("hobby",{}).get("focus"):
                continue
            end = ends.get(answer["interaction_id"], {})
            if ((case.name=="s101" and end.get("reason")=="stump_play") or
                    (case.name=="s104" and end.get("kind")=="stay_completed")):
                featured = answer["view"]["hobby"]["episode"]
                break
    selected = []
    for d in stream(case, "decisions"):
        if d["actor"] != "Bear" or not enabled:
            continue
        h, c = d["view"]["hobby"], d.get("hobby_check")
        if d.get("executed") == "play_stump":
            a = d["after_tick"]
            # The 448 x 368 desktop world draws the stump at (0.30 W, 0.37 H).
            require(d["source"]=="interest_rule" and a["speed"]==0 and
                    math.hypot(a["x"]-(448*.30-40),a["y"]-(368*.37+5))<=1.001, "stump position")
        if c:
            event = c["event"]
            counts[event] += 1
            counts["start_alone"] += event == "started" and d["view"]["alone"]
            if event in ("completed", "interrupted"):
                counts["positive"] += c["preference"] > h["preference"]
                counts["negative"] += c["preference"] < h["preference"]
            # Single-choice counterfactual, conditional on the original state and random draw.
            # At a clipped endpoint the underlying score cannot be recovered.
            initial, changed = None, None
            if "roll" in c:
                p, current = c["probability"], h["preference"]
                if .030001 < p < .899999:
                    weight = (.35+.065*d["view"]["self"]["bored"]) * h["novelty"]
                    initial = max(.03, min(.90, p-(current-.70)*weight))
                elif p <= .030001 and current >= .70:
                    initial = .03
                elif p >= .899999 and current <= .70:
                    initial = .90
                if initial is not None:
                    changed = (c["roll"] < initial) != (event=="started")
            history.append(dict(run=case.name, episode=c["episode"], event=event, ms=d["sim_ms"],
                                decision=d["decision_id"], action=d["executed"], source=d["source"],
                                alone=d["view"]["alone"], distance=c["distance"], novelty=h["novelty"],
                                preference=h["preference"], after=c["preference"], played_s=c["played_s"],
                                relief=c["relief"], bored_pre_tick=d["view"]["self"]["bored"],
                                bored_post_tick=d["after_tick"]["bored"],
                                probability=c.get("probability"), roll=c.get("roll"),
                                initial_probability=initial, changed_by_preference=changed))
        if d["kind"]=="respond" and h["focus"]>0:
            i = d["interaction_id"]
            result = responses[i]
            base = .06+.22*(1-d["view"]["personality"]["social"]/9)
            draw = d["sample"]
            flipped = bool(draw and base<=draw["roll"]<draw["probability"])
            require(result["actor"]=="Bear" and result["target"]=="Rabbit" and
                    flipped==(result["reason"]=="stump_play") and result["kind"]==d["selected"],
                    "same draw vs base response")
            replies.append(dict(run=case.name, episode=h["episode"], ms=d["sim_ms"], interaction=i,
                                decision=d["decision_id"], base=base, focus=h["focus"],
                                decline_probability=draw and draw["probability"], roll=draw and draw["roll"],
                                result=result["kind"], reason=result["reason"], changed=flipped,
                                outcome=ends.get(i,{}).get("kind","pending")))
        if featured and ((c and c["episode"]==featured and c["event"]!="passed_by") or
                         (h["episode"]==featured and h["phase"]!="free" and d["kind"]!="invite")):
            selected.append(d)
    require(0<=counts["started"]-counts["completed"]-counts["interrupted"]<=1, "open episode count")
    if selected:
        ids = {x["interaction_id"] for x in selected if x["kind"]=="respond"}
        requests = {d.get(k) for d in selected for k in ("request_id","previous_request","action_request")}
        selected.extend(e for e in events if e["interaction_id"] in ids)
        selected.extend(m for m in models if m["request_id"] in requests)
        excerpts.extend(sorted(selected, key=lambda d:d["seq"]))
    for row in life:
        who = row["actor"]
        goals = Counter(m["goal"] for m in models if m["actor"]==who and m["kind"]=="reply")
        require(row["replies"]==sum(row.get(k,0) for k in
                ("adopted","protected","rule","food_rule","interest_rule","fallback")), "reply coverage")
        sec = samples[who][1:]
        starts = [e["sim_ms"] for e in events if e["actor"]==who and e["kind"]=="leave"
                  and e["reason"]=="wants_alone"]
        alone = [s["bored"] for s in sec if s["alone"] and any(t<=s["sim_ms"]<t+10000 for t in starts)]
        keys = ("run","actor","wall_ms","n","replies","adopted","p50_ms","avg_bored","avg_energy","traveled",
                "meals","low_meals","rest_bouts","explore_samples","sent","completed","familiarity",
                "mean_expectation","wants_alone","max_same_goal")
        runs.append(dict(mode="stump" if enabled else "off", **{k:row[k] for k in keys},
                         solo_n=len(alone), solo_bored=round(mean(alone),6) if alone else None,
                         capped=sum(s["bored"]==10 for s in sec), model_explore=goals["explore"],
                         model_stump=goals["inspect_reef"], model_pond=goals["visit_bubbles"],
                         **{"hobby_"+k:counts[k] if who=="Bear" else 0 for k in
                            ("started","start_alone","completed","interrupted","paused","resumed","positive","negative")}))
    print(case, "verified", counts, flush=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("control","stump","output"):
        parser.add_argument(name,type=Path)
    args=parser.parse_args()
    runs, history, replies, excerpts = [], [], [], []
    for enabled, root in enumerate((args.control,args.stump)):
        for seed in range(101,105):
            audit(root/f"s{seed}",bool(enabled),runs,history,replies,excerpts)
    args.output.mkdir(parents=True, exist_ok=True)
    for filename, records in (("runs",runs),("hobby",history),("responses",replies)):
        if records:
            save(args.output/(filename+".csv"),records)
    with (args.output/"episodes.jsonl").open("w") as f:
        for e in excerpts:
            print(json.dumps(e,separators=(",",":")),file=f)


if __name__=="__main__":
    main()

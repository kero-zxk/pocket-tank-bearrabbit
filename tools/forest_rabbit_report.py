"""Step 10.4. Matched natural runs with only Rabbit's interests toggled."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
from statistics import mean, median

from forest_dataset import require
from forest_life import sample_rows, save, summarize


def stream(case, name):
    with (case / (name + ".jsonl")).open() as f:
        for line in f:
            yield json.loads(line)


def review(case, enabled, tables, excerpts):
    meta = json.loads((case/"manifest.json").read_text())
    require(meta["diet"]=="preferences" and meta["space_learning"] and meta["stump_hobby"] and
            meta["rabbit_hobby"]==enabled, "only Rabbit preferences change")
    rows = summarize(case)[0]  # also replays preferences, cooldowns, protected actions and outcomes
    samples = sample_rows(case)
    events = list(stream(case, "interactions"))
    replies = {e["interaction_id"]:e for e in events if e["kind"] in ("decline","accept")}
    ends = {e["interaction_id"]:e for e in events if e["kind"] not in ("invite","accept")}
    models = list(stream(case, "model_requests"))
    delivered = {m["request_id"]:m for m in models if m["kind"]=="reply"}
    counts = {role:Counter() for role in samples}
    run = case.name
    episodes = {}
    selected = set()
    active = None
    for d in stream(case, "decisions"):
        role, v = d["actor"], d["view"]
        c, ms = d.get("hobby_check"), d["sim_ms"]
        count = counts[role]
        if d.get("model_goal")=="follow_friend":
            count["model_follow"] += 1
            count["adopted_follow"] += d["reply_status"]=="adopted"
        if role=="Bear" or not enabled:
            if c:
                count["stump_"+c["event"]] += 1
            continue
        h = v["pastimes"]
        if d.get("executed")=="watch_pond":
            a = d["after_tick"]
            require(math.hypot(a["x"]-(448*.73+38), a["y"]-(368*.40+12))<=1.001, "pond shore")
        if c and c["event"]=="started":
            require(active is None, "overlapping solo activities")
            active = c["episode"]
            episodes[active] = dict(run=run, episode=active, activity=c["kind"], start_ms=ms, decision=d["decision_id"],
                alone=v["alone"], absorbed=c["absorbed"], freshness=c["freshness"], preference=h[c["kind"]],
                bored=v["self"]["bored"], pauses=0, resumes=0, result="open", end_ms=None,
                played_s=None, relief=None, after=None, bored_after=None, final_action=None)
        if c and c["versus_follow"]:
            m = delivered[d["request_id"]]
            won = d["source"]=="interest_rule"
            require(won or d["reply_status"]=="adopted", "competing goals")
            count["competed"] += 1
            count["interest_won"] += won
            tables["competition"].append(dict(run=run, episode=active, ms=ms, decision=d["decision_id"],
                request=m["request_id"], model=m["raw_output"], inference_ms=m["inference_ms"],
                continuing=c["continuing"], p_interest=c["probability"], roll=c["roll"], won=won,
                source=d["source"], action=d["executed"], status=d["reply_status"]))
            if won and c["kind"]=="hop" and run=="s102" and not selected:
                selected.add(active)
        if d["kind"]=="respond" and h["focus"]>0:
            i = d["interaction_id"]
            result, draw = replies[i], d["sample"]
            base = .06+.22*(1-v["personality"]["social"]/9)
            flipped = bool(draw and base<=draw["roll"]<draw["probability"])
            require(flipped==(result["reason"] in ("pond_watch","solo_hop")), "response attribution")
            tables["responses"].append(dict(run=run, episode=active, ms=ms, interaction=i, decision=d["decision_id"],
                activity=h["kind"], absorbed=h["absorbed"], base=base, focus=h["focus"], changed=flipped,
                probability=draw and draw["probability"], roll=draw and draw["roll"], choice=result["kind"],
                reason=result["reason"], end=ends.get(i,{}).get("kind","pending")))
            if flipped or (run=="s101" and not selected):
                selected.add(active)
        if c and c["event"]!="passed_by":
            require(active==c["episode"], "episode id")
            e = episodes[active]
            require(c["kind"]==e["activity"], "activity switch")
            e["pauses"] += c["event"]=="paused"
            e["resumes"] += c["event"]=="resumed"
            if c["event"] in ("interrupted","completed"):
                e.update(result=c["event"], end_ms=ms, played_s=c["played_s"], relief=c["relief"],
                         after=c["preference"], bored_after=d["after_tick"]["bored"], final_action=d["executed"])
                active = None

    tables["episodes"].extend(episodes.values())
    if selected:
        # Capture the original records in simulation order, including model alternatives.
        chosen = []
        for d in stream(case,"decisions"):
            if d["actor"]!="Rabbit" or d["kind"]=="invite":
                continue
            h,c = d["view"]["pastimes"], d.get("hobby_check",{})
            if (h["phase"]!="free" and h["episode"] in selected) or (
                c.get("event")=="started" and c["episode"] in selected):
                chosen.append(d)
        ids = {x["interaction_id"] for x in chosen if x["kind"]=="respond"}
        req = {d.get(k) for d in chosen for k in ("request_id","previous_request","action_request")}
        segments = {d["segment_id"] for d in chosen if d["kind"]=="action"}
        chosen.extend(o for o in stream(case,"outcomes") if o["segment_id"] in segments)
        chosen.extend(e for e in events if e["interaction_id"] in ids)
        chosen.extend(m for m in models if m["request_id"] in req)
        excerpts.extend(sorted(chosen,key=lambda x:x["seq"]))
    for row in rows:
        role = row["actor"]
        c = counts[role]
        require(row["replies"]==sum(row[k] for k in
            ("adopted","protected","rule","food_rule","interest_rule","fallback")), "reply coverage")
        seconds = samples[role][1:]
        starts = [e["sim_ms"] for e in events if e["actor"]==role and e["kind"]=="leave"
                  and e["reason"]=="wants_alone"]
        solo = [s["bored"] for s in seconds if s["alone"] and any(t<=s["sim_ms"]<t+10000 for t in starts)]
        keys = ("run","actor","wall_ms","replies","adopted","avg_bored","avg_energy","traveled","meals",
                "low_meals","rest_bouts","follow_samples","sent","completed","familiarity","mean_expectation",
                "wants_alone","aligned","mismatch","unknown","censored","unmapped","interest_rule")
        tables["runs"].append(dict(mode="both" if enabled else "bear", **{k:row[k] for k in keys},
            solo_n=len(solo),solo_bored=mean(solo) if solo else None,
            **{k:c[k] for k in ("model_follow","adopted_follow","competed","interest_won","stump_started","stump_completed")}))
    print(run, enabled, len(delivered), counts["Rabbit"], flush=True)
    return [m["inference_ms"] for m in delivered.values()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("control","data","output"):
        parser.add_argument(key,type=Path)
    args = parser.parse_args()
    tables = {k:[] for k in ("runs","episodes","competition","responses")}
    excerpts = []
    for mode, root in ((False,args.control),(True,args.data)):
        times = []
        for seed in range(101,105):
            times.extend(review(root/f"s{seed}",mode,tables,excerpts))
        print(root,len(times),median(times),flush=True)
    args.output.mkdir(exist_ok=True,parents=True)
    for name,rows in tables.items():
        if rows:
            save(args.output/(name+".csv"),rows)
    with (args.output/"excerpts.jsonl").open("w") as out:
        for row in excerpts:
            print(json.dumps(row,separators=(",",":")),file=out)


if __name__=="__main__":
    main()

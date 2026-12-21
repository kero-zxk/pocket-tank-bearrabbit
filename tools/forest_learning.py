"""Step 8.1 paired subjective expectations, with each actor as observer."""
import argparse
import csv
import json
from pathlib import Path
import re
from statistics import mean, median
from forest_trials import run, compare

SEEDS = range(101, 161)
CASES = [(f"L{role}{arm}", seed) for role in "RB" for seed in SEEDS for arm in "ABCD"]


SAMPLED = [(f"SB{arm}", seed) for seed in SEEDS for arm in "ABCD"]


def measure(path, arm, seed):
    text = path.read_text()
    mode = "sampled" if arm[0] == "S" else "greedy"
    assert text.startswith(f"advisor: schema v4, {mode} decoding")

    def rows(tag):
        return [dict(v.split("=", 1) for v in s.split()[1:])
                for s in text.splitlines() if s.startswith(tag + " ")]

    if mode == "sampled":
        model, = rows("trial-sampling")
        assert int(model["model_seed"]) == (0x1234567 ^ (seed * 0x9e3779b9 & 0xffffffff))
    start, = rows("trial-start")
    assert start == dict(arm=arm, seed=str(seed), world="4321", sim_ms="66000", hz="60",
                         seconds="30", alone_until="0")
    metric, = rows("trial-learning")
    who = "Rabbit" if arm[1] == "R" else "Bear"
    peer = "Bear" if who == "Rabbit" else "Rabbit"
    assert metric["subject"] == who
    fixture = rows("fixture-learning")
    prior = {"A": [], "B": ["peer_left_tired"]*3, "C": ["peer_left_tired"]*3 + ["declined_hungry"],
             "D": ["completed"]*3}[arm[-1]]
    assert [e["outcome"] for e in fixture] == prior
    for i, event in enumerate(fixture):
        assert int(event["sim_ms"]) == (6000, 18000, 30000, 41000)[i]
        assert int(event["together_ms"]) == {"peer_left_tired": 1000, "completed": 5000,
                                            "declined_hungry": 0}[event["outcome"]]
        assert event["inviter"] == (who if event["outcome"] == "peer_left_tired" else peer)
    actions, events = rows("forest-decision"), rows("forest-social")
    memories = rows("forest-experience")
    terminal = [e for e in events if e["event"] not in ("invite", "accept")]
    assert len({e["id"] for e in terminal}) == len(terminal)
    for actor, relation in zip(rows("trial-actor"), rows("forest-relationship"), strict=True):
        assert relation["familiarity"] == relation["peer_trust"] == "unset"
        assert (actor["hunger"], actor["energy"]) == ("5.50", "7.00")
        species = actor["species"]
        before, after = [m for m in rows("forest-memory") if m["species"] == species]
        assert len(prior) == int(before["count"])
        expected = [e for e in terminal if e[species.lower()+"_remembered"] == "1"]
        actual = [m for m in memories if m["actor"] == species]
        assert len(prior) + len(actual) == int(after["count"])
        for e, m in zip(expected, actual, strict=True):
            assert e["id"] == m["id"] and e["sim_ms"] == m["sim_ms"]
            assert int(m["peer_left"]) == int(e["event"] == "leave" and e["actor"] != species)
            assert abs(float(m["expectation"])) <= 3
            assert e[species.lower()+"_familiarity_delta"] == "0"
    for e in events:
        if e["event"] == "accept":
            assert {d["species"] for d in actions if d["sim_ms"] == e["sim_ms"] and
                    d["executed"] == "play_together" and d["source"] == "social_rule"} == {who, peer}
    prompts = re.findall(r"  model_input: (.+)", text)
    outputs = re.findall(r"  raw_output: (.+)", text)
    times = [float(t) for t in re.findall(r"inference_ms=([0-9.]+)", text)]
    ids = re.findall(r"\[decision-debug request=(\d+) uid=(\w+) name=\w+\]", text)
    replies = [d for d in actions if d["request"] != "0"]
    assert ids == [(d["request"], d["uid"]) for d in replies]
    assert len(ids) == len(times) == len(prompts) == len(outputs) == sum(int(r["replies"]) for r in rows("trial-end"))
    assert min(times) > 0 and {d["species"] for d in replies} == {who, peer}
    by_id = {d["request"]: d for d in replies}
    follows = [r for r in rows("forest-follow") if r["fresh"] == "1"]
    for f in follows:
        d = by_id[f["request"]]
        assert d["species"] == f["actor"] and d["model_goal"] == "follow_friend"
        assert d["sim_ms"] == f["sim_ms"] and d["reply"] == "eligible"
        if int(f["deferred"]):
            assert d["reason"] == "give_space" and d["executed"] == "walk_alone" and d["source"] == "social_rule"
        else:
            assert d["executed"] == "follow_friend" and d["action_request"] == d["request"] and d["source"] == "model"
    own = [r for r in follows if r["actor"] == who]
    offers = [r for r in rows("forest-offer") if r["actor"] == who and r["gate"] == "eligible"]
    first = offers[0]
    assert first["sim_ms"] == "66016"
    sent = [e for e in events if e["event"] == "invite" and e["actor"] == who]
    started = {e["id"] for e in sent}
    result = dict(arm=arm, seed=seed, subject=who, expectation=float(first["expectation"]),
                  willingness=float(first["willingness"]), first_roll=first["roll"],
                  candidate=int(first["candidate"]), first_sent=int(bool(sent) and sent[0]["sim_ms"] == first["sim_ms"]),
                  eligible=len(offers), sent=len(sent), first_ms=int(sent[0]["sim_ms"])-66000 if sent else None,
                  accepted=sum(e["event"] == "accept" and e["id"] in started for e in events),
                  completed=sum(e["event"] == "stay_completed" for e in events),
                  replies=len(replies), follow_outputs=sum(d["species"] == who and d["model_goal"] == "follow_friend"
                                                         for d in replies),
                  follow_checks=len(own), first_deferred=int(own[0]["deferred"]) if own else None,
                  deferred=sum(int(f["deferred"]) for f in own),
                  following_s=round(int(metric["follow_frames"])/60, 4),
                  independent_s=round(int(metric["space_frames"])/60, 4),
                  distance=float(metric["mean_distance"]), first10_distance=float(metric["first10_distance"]))
    pair_key = (rows("trial-actor"), first["roll"], prompts[:2], outputs[:2],
                [(f["request"], f["roll"]) for f in follows if int(f["sim_ms"]) <= 66050])
    return result, times, pair_key, fixture


def analyze(out, cases):
    assert json.loads((out/"manifest.json").read_text())["runs"] == len(cases)
    prefixes = list(dict.fromkeys(arm[:2] for arm, _ in cases))
    data, times, keys, histories = [], [], {}, {}
    for arm, seed in cases:
        row, latencies, key, fixture = measure(out/"logs"/f"{arm}-{seed}.log", arm, seed)
        data.append(row)
        times.extend(latencies)
        assert keys.setdefault((arm[1], seed), key) == key
        assert histories.setdefault(arm, fixture) == fixture
    for prefix in prefixes:
        assert histories[prefix+"B"] == histories[prefix+"C"][:3]
    with (out/"results.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(data[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(data)
    print("runs", len(data), "delivered", len(times), "median ms", median(times))
    for arm in histories:
        g = [r for r in data if r["arm"] == arm]
        print(arm, "expectation / willingness", g[0]["expectation"], round(g[0]["willingness"], 5),
              "candidate / first sent / ever / offers / opportunities / completed",
              sum(r["candidate"] for r in g), sum(r["first_sent"] for r in g), sum(bool(r["sent"]) for r in g),
              sum(r["sent"] for r in g), sum(r["eligible"] for r in g), sum(r["completed"] for r in g))
        print("  first deferred / runs with proposal", sum(r["first_deferred"] or 0 for r in g),
              sum(r["follow_checks"]>0 for r in g), "all deferred / reviewed / outputs",
              *(sum(r[k] for r in g) for k in ("deferred", "follow_checks", "follow_outputs")),
              "mean follow s / independent s / distance / first10",
              *(round(mean(r[k] for r in g), 3) for k in ("following_s","independent_s","distance","first10_distance")))
    for prefix in prefixes:
        for left, right in ("AB","BC","AC","AD"):
            pairs = list(zip(*[[r for r in data if r["arm"] == prefix+a] for a in (left,right)], strict=True))
            print(prefix, left+right, "increased / same / decreased")
            for k in ("candidate", "sent", "following_s", "distance"):
                changes = [b[k]-a[k] for a,b in pairs]
                print(k, sum(x>0 for x in changes), changes.count(0), sum(x<0 for x in changes))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--analyze-only", action="store_true")
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--sampled-bear", action="store_true", help="additional matched v4 sampling test")
    args = parser.parse_args()
    cases = SAMPLED if args.sampled_bear else CASES
    if not __debug__:
        parser.error("Validation requires assertions enabled")
    if not args.analyze_only:
        run(args.output, args.jobs, cases)
    analyze(args.output, cases)
    if args.compare:
        compare(args.output, args.compare, cases)

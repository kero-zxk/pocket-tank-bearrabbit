"""Step 10. Audit natural starts and aggregate desktop observations, one run at a time."""
import argparse
from bisect import bisect_right
from collections import Counter, defaultdict
import csv
import math
from pathlib import Path
from statistics import mean, median

from forest_dataset import load, require, validate

ROLES = ("Bear", "Rabbit")
CASES = ("live", "s101", "s102", "s103", "s104")
TRUTH = {"wants_alone": "social", "hunger": "hunger", "tired": "fatigue"}
MINUTE = 60000


def avg(xs):
    vals = list(xs)
    return round(mean(vals), 5) if vals else None


def ratio(n, d):
    return round(n / d, 6) if d else None


def save(path, records):
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=records[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(records)


def sample_rows(root):
    result = {a: [] for a in ROLES}
    with (root / "samples.csv").open() as stream:
        for row in csv.DictReader(stream):
            for key, value in row.items():
                if key not in ("actor", "phase", "trust"):
                    row[key] = float(value) if "." in value else int(value)
            a = row["actor"]
            require(row["trust"] == "" and 0 <= row["memory_count"] <= 64 and
                    all(0 <= row[k] <= 10 for k in ("hunger", "energy", "stress", "bored"))
                    and -3 <= row["expectation"] <= 3, f"{root} state bounds")
            result[a].append(row)
    for a in ROLES:
        rows = result[a]
        first = rows[0]
        require((first["sim_ms"], first["memory_count"], first["familiarity"], first["hunger"], first["energy"],
                 first["expectation"]) == (0, 0, 10, 5.5, 7, 0), "opening")
        require(all(0 < b["sim_ms"]-p["sim_ms"] <= 1051 for p, b in zip(rows, rows[1:])), "sample intervals")
    for b, r in zip(*result.values(), strict=True):
        require((b["sim_ms"], b["distance"], b["joint"]) == (r["sim_ms"], r["distance"], r["joint"]),
                "paired sampling")
    return result


def audit(data, samples):
    """Reconstruct each actor's FIFO and each familiarity gain independently from terminal events."""
    history = {a: [] for a in ROLES}
    familiar = dict.fromkeys(ROLES, 10)
    gates = dict.fromkeys(ROLES, 0)
    stages, final, offers, accepted = {}, {}, {}, {}
    for e in data["interactions"]:
        i, k, a, ms = e["interaction_id"], e["kind"], e["actor"], e["sim_ms"]
        require(i not in final, "duplicate settlement")
        if k == "invite":
            require(not offers or len(offers) == len(final), "multiple concurrent invitations")
            require(i not in offers and ms >= gates[a] and e["distance"] <= 56.001, "offer cooldown or distance")
            offers[i] = e
        elif k == "accept":
            require(stages.get(i) == "invite" and offers[i]["target"] == a, "acceptance")
            accepted[i] = e
        else:
            require(stages.get(i) == ("invite" if k in ("decline", "unanswered") else "accept"), "event order")
            final[i] = e
            if k == "stay_completed":
                require(e["together_ms"] >= 5000, "short completion")
            for role in ROLES:
                gates[role] = max(gates[role], ms + (10000 if k == "leave" else 6000))
            if k in ("decline", "unanswered"):
                sender = offers[i]["actor"]
                gates[sender] = max(gates[sender], ms + (24000 if k == "decline" else 16000))
        stages[i] = k
        for role, effect in e["effects"].items():
            gain = int(k == "stay_completed" and familiar[role] < 100)
            require(effect["familiarity_delta"] == gain, f"unexpected gain {i}")
            familiar[role] += gain
            if effect["remembered"]:
                require(i in final, "premature memory")
                history[role].append((e["seq"], ms, i))
    for role in ROLES:
        h = history[role]
        seq = [x[0] for x in h]
        end = samples[role][-1]
        require(familiar[role] == end["familiarity"] and min(64, len(h)) == end["memory_count"], "final state")
        for d in data["decisions"]:
            if d["actor"] != role:
                continue
            j = bisect_right(seq, d["seq"])
            expected = [x[2] for x in h[max(0, j-64):j]][::-1]
            require([m["event_id"] for m in d["view"]["memories"]] == expected, f'FIFO at {d["seq"]}')
            require(d["view"]["outgoing"]["peer_trust"] is None, "trust changed")
            require(d["view"]["personality"] == ({"bold": 8, "social": 2} if role == "Bear"
                                                 else {"bold": 2, "social": 8}), "traits")
        require(sum(x["actor"] == role and x["kind"] == "reply" for x in data["model_requests"]) ==
                end["replies"] > 0, "missing replies")
    for i in accepted:
        for a in ROLES:
            require(any(d["kind"] == "action" and d["actor"] == a and d["interaction_id"] == i
                        and d["executed"] == "play_together" and d["source"] == "social_rule" for d in data["decisions"]),
                    "acceptance without play")
    return final, offers, history


def classify(data, final):
    groups = defaultdict(list)
    for row in data["observations"]:
        if row["kind"] != "memory":
            groups[row["memory"]["event_id"]].append(row)
    cases = []
    for i, rows in groups.items():
        event = final[i]
        require(rows[0]["kind"] == "begin" and event["target"] == rows[0]["actor"], "observer")
        mapped = TRUTH.get(event["reason"])
        start = rows[0]["memory"]["belief"]["guess"]
        last = rows[-1]["memory"]["belief"]["guess"]
        closed = rows[-1]["kind"] in ("closed", "expired")
        closure = rows[-1]["kind"] if closed else ("replaced" if any(
            z["actor"] == rows[0]["actor"] and z["seq"] > rows[-1]["seq"] and z["memory"]["event_id"] > i
            for z in data["observations"]) else "run_end")
        verdict = "censored" if not closed else "unmapped" if not mapped else "unknown" if last == "unknown" else (
            "aligned" if mapped == last else "mismatch")
        cases.append(dict(event=i, observer=rows[0]["actor"], ms=event["sim_ms"], trigger=event["kind"], closure=closure,
                          truth=event["reason"], first=start, last=last, verdict=verdict,
                          revised=any(x["kind"] == "revise" for x in rows),
                          changed=any(x["memory"]["belief"]["guess"] != start for x in rows[1:]),
                          wrong_to_right=verdict == "aligned" and start not in ("unknown", mapped),
                          right_to_wrong=verdict == "mismatch" and start == mapped,
                          last_ms=rows[-1]["sim_ms"], cue=",".join(x["cue"] for x in rows if x["kind"] == "revise")))
    return cases


def inspect_alone(data, final):
    """Count actual walking under follow_friend during the peer's protected time, once per exit."""
    actions = defaultdict(list)
    for d in data["decisions"]:
        if d["kind"] == "action":
            actions[d["actor"]].append(d)
    windows = []
    for e in final.values():
        if e["kind"] != "leave" or e["reason"] != "wants_alone":
            continue
        start, peer = e["sim_ms"], e["target"]
        if start + 10000 > data["summary"]["end_ms"]:
            continue
        rows = actions[peer]
        times = [d["sim_ms"] for d in rows]
        ms = 0
        requests = set()
        for n in range(max(0, bisect_right(times, start)-1), bisect_right(times, start+9999)):
            if rows[n]["executed"] == "follow_friend" and rows[n]["phase"] == "walk":
                until = min(times[n+1] if n+1 < len(times) else start+10000, start+10000)
                ms += until - max(start, times[n])
                requests.add(rows[n]["action_request"])
        windows.append(dict(event=e["interaction_id"], actor=e["actor"], ms=start, peer=peer, follow_ms=ms,
                            requests=",".join(map(str, sorted(requests)))))
    return windows


def longest(rows, test):
    n = best = 0
    for r in rows:
        n = n + 1 if test(r) else 0
        best = max(best, n)
    return best


def standardize(opportunities, role, coordinates):
    """Use the same mix of hunger, energy and exact pre-roll proximity bands in both quarters."""
    strata = [defaultdict(list), defaultdict(list)]
    for d in opportunities:
        ms = d["sim_ms"]
        if 900000 <= ms < 2700000:
            continue
        f = d["view"]["self"]
        other = coordinates[ms]["Rabbit" if role == "Bear" else "Bear"]
        dist = math.hypot(f["x"]-other["x"], f["y"]-other["y"])
        require(dist <= 56.001, "outside invitation radius")
        key = (bisect_right((2,5),f["hunger"]), bisect_right((5,7),f["energy"]), int(dist>=34))
        strata[int(ms>=2700000)][key].append(d["selected"] == "invite")
    first, last = strata
    matched = {k:min(len(first[k]),len(last[k])) for k in first.keys() & last.keys()}
    n = sum(matched.values())
    return dict(common_weight=n, **{f"matched_{period}": ratio(sum(w*mean(groups[k]) for k,w in matched.items()), n)
                                    for period, groups in zip(("first","last"), strata)})


def offer_margins(run, data):
    """Hold each actual invitation's draw and context fixed. Do not simulate future events."""
    rows = []
    for d in data["decisions"]:
        if d["kind"] != "invite" or d["selected"] != "invite":
            continue
        view = d["view"]
        traits = view["personality"]
        base = .20 + .22*traits["social"]/9 + .08*traits["bold"]/9 - (.13 if d["actor"] == "Bear" else .23)
        fam = view["outgoing"]["familiarity"]

        def probability(familiarity, expected):
            return min(.95, max(.03, base + familiarity*.0015 + .08*min(3, max(-3, expected))))

        score = view["peer_expectation"]
        prob, roll = d["sample"]["probability"], d["sample"]["roll"]
        require(abs(probability(fam, score)-prob) < 2e-6 and prob > roll, "offer draw")
        # Reconstruct evidence before clipping. Removing visible cues keeps every fact and its age.
        unadjusted = adjusted = 0
        for m in view["memories"]:
            age = d["sim_ms"] - m["sim_ms"]
            if age >= 120000:
                continue
            peer = m["actor_uid"] != d["uid"]
            sign = {"declined": 1 if peer else -.5, "completed": 1 if peer else .5,
                    "interrupted": -1 if peer and m["peer_left"] else 0, "unanswered": 0}[m["outcome"]]
            evidence = sign * (1-age/120000)
            unadjusted += evidence
            belief = m["belief"]
            if evidence < 0 and belief:
                evidence *= (100-belief["hunger"]-belief["fatigue"])/100
            adjusted += evidence
        require(abs(min(3, max(-3, adjusted))-score) < 2e-5, "expectation reconstruction")
        low, plain = probability(10, score), probability(fam, unadjusted)
        rows.append(dict(run=run, actor=d["actor"], event=d["interaction_id"], decision=d["decision_id"],
                         ms=d["sim_ms"], familiarity=fam, expectation=score, probability=prob, roll=roll,
                         p_opening_familiarity=round(low, 8), fails_at_opening=int(roll >= low),
                         p_without_cues=round(plain, 8), fails_without_cues=int(roll >= plain)))
    return rows


def summarize(root):
    if not (root / "summary.json").is_file() or not (root / "summary.json").stat().st_size:
        raise ValueError(f"{root} has not closed its recording")
    data = load(root)
    validate(data)
    meta, end = data["manifest"], data["summary"]["end_ms"]
    require(meta["decoding"] == "sampled" and meta["start_ms"] == 0 and meta["world_seed"] == 4321, "start")
    samples = sample_rows(root)
    expected_seed = 4321 if root.name == "live" else int(root.name[1:])
    require(meta["social_seed"] == expected_seed and meta["hz"] == (None if root.name=="live" else 60),
            "run identity")
    expected_model = 0x1234567 if root.name == "live" else (0x1234567 ^ (expected_seed * 0x9e3779b9 & 0xffffffff))
    require(meta["model_seed"] == expected_model and end >= 3590000, "seed or short run")
    require(end == samples["Bear"][-1]["sim_ms"], "time mismatch")
    final, offers, history = audit(data, samples)
    cases = classify(data, final)
    windows = inspect_alone(data, final)
    ev = data["interactions"]
    runs, bins, moments = [], [], []
    coordinates = defaultdict(dict)
    for d in data["decisions"]:
        if d["kind"] == "invite":
            coordinates[d["sim_ms"]][d["actor"]] = d["view"]["self"]
    require(all(len(pair)==2 for pair in coordinates.values()), "unpaired check")
    for role in ROLES:
        rows = samples[role]
        last = rows[-1]
        sec = rows[1:]
        # Select a single snapshot per simulated second. The real-time run may have a partial last second.
        decisions = [d for d in data["decisions"] if d["actor"] == role]
        eligible = [d for d in decisions if d["kind"] == "invite" and d["gate"] == "eligible"]
        sent = [e for e in ev if e["kind"] == "invite" and e["actor"] == role]
        for d in eligible:
            v = d["view"]
            base = .20 + .22 * v["personality"]["social"]/9 + .08 * v["personality"]["bold"]/9
            base -= .13 if role == "Bear" else .23
            p = base + .0015*v["outgoing"]["familiarity"] + .08*v["peer_expectation"]
            require(abs(d["sample"]["probability"]-max(.03,min(.95,p))) < .000002, "willingness")
        require([d["interaction_id"] for d in eligible if d["selected"] == "invite"] ==
                [e["interaction_id"] for e in sent], "offer mismatch")
        replies = [d for d in decisions if d.get("request_id")]
        follow = [d for d in decisions if d.get("follow") and d["follow"]["fresh"]]
        model = [m for m in data["model_requests"] if m["actor"] == role and m["kind"] == "reply"]
        verdicts = Counter(c["verdict"] for c in cases if c["observer"] == role)
        w = [x for x in windows if x["actor"] == role]
        rest = [d for d in decisions if d["kind"] == "action" and d["phase"] == "rest" and d["view"]["phase"] != "rest"]
        actions = [d for d in decisions if d["kind"] == "action"]
        action_times = [d["sim_ms"] for d in actions]
        for minute in range(0, 60, 5):
            lo, hi = minute*MINUTE, (minute+5)*MINUTE
            # Snapshot k is taken on crossing second k, even if the tick overshoots by a few ms.
            block = sec[minute*60:(minute+5)*60]
            if not block:
                continue
            def within(e):
                return lo <= e["sim_ms"] < hi or (hi == 3600000 and e["sim_ms"] == hi)
            offered = [d for d in eligible if within(d)]
            attempts = [e for e in sent if within(e)]
            checks = [d for d in follow if within(d)]
            events = Counter(e["kind"] for e in ev if within(e) and e["actor"] == role)
            bins.append(dict(run=root.name, actor=role, minute=minute, n=len(block),
                             familiarity=block[-1]["familiarity"], expectation=avg(s["expectation"] for s in block),
                             hunger=avg(s["hunger"] for s in block), energy=avg(s["energy"] for s in block),
                             distance=avg(s["distance"] for s in block), near=sum(s["distance"] <= 56 for s in block),
                             eligible=len(offered), willingness=avg(d["sample"]["probability"] for d in offered),
                             familiar_term=avg(.0015*d["view"]["outgoing"]["familiarity"] for d in offered),
                             recent_term=avg(.08*d["view"]["peer_expectation"] for d in offered),
                             invited=len(attempts), accepted=events["accept"], declined=events["decline"],
                             left=events["leave"], follow=len(checks), deferred=sum(d["follow"]["deferred"] for d in checks),
                             completed=sum(e["kind"] == "stay_completed" and within(e) for e in ev)))
        for r in sec:
            i = bisect_right(action_times, r["sim_ms"])-1
            action = actions[i]["executed"] if i >= 0 else "idle"
            r["activity"] = ("together" if r["joint"] else r["phase"] if r["phase"] in ("rest", "eat", "play")
                             else "follow" if action == "follow_friend" else "solo" if action == "walk_alone" else
                             "explore" if action == "explore" else "landmark" if action in ("inspect_reef", "visit_bubbles") else "other")
        times = Counter(s["activity"] for s in sec)
        rr = [e for e in ev if e["actor"] == role]
        own = Counter(e["kind"] for e in rr)
        low_meals = sum(d["after_tick"]["eaten"] > d["view"]["self"]["eaten"] and
                        d["view"]["self"]["hunger"] < 2 for d in actions)
        require(sum(d["after_tick"]["eaten"]-d["view"]["self"]["eaten"] for d in actions) == last["eaten"],
                f"missing meal {role}")
        require(0 < last["eaten"] and last["traveled"] > 0, "no independent movement or feeding")
        require(len(replies) == len(model), "disconnected model records")
        runs.append(dict(run=root.name, actor=role, wall_ms=last["wall_ms"], end_ms=end, n=len(sec),
                         familiarity=last["familiarity"], completed=sum(e["kind"]=="stay_completed" for e in ev),
                         start=10, peak_kib=last["peak_kib"], peak_after_min1=sec[59]["peak_kib"],
                         mean_expectation=avg(s["expectation"] for s in sec), last_expectation=last["expectation"],
                         negative=sum(s["expectation"] < 0 for s in sec), eligible=len(eligible),
                         willingness=avg(d["sample"]["probability"] for d in eligible), sent=len(sent),
                         candidate=sum(d["sample"]["passed"] for d in eligible), rate=ratio(len(sent), len(eligible)),
                         accept=own["accept"], decline=own["decline"], unanswered_sent=own["unanswered"],
                         leave=own["leave"], wants_alone=sum(e["reason"]=="wants_alone" for e in rr if e["kind"]=="leave"),
                         solo_windows=len(w), peer_follows=sum(x["follow_ms"]>0 for x in w),
                         peer_follow_ms=sum(x["follow_ms"] for x in w),
                         follow=len(follow), deferred=sum(d["follow"]["deferred"] for d in follow),
                         episodes=len(history[role]), evictions=max(0,len(history[role])-64), memory=last["memory_count"],
                         attribution=sum(verdicts.values()), aligned=verdicts["aligned"], mismatch=verdicts["mismatch"],
                         unknown=verdicts["unknown"], censored=verdicts["censored"], unmapped=verdicts["unmapped"],
                         revised=sum(c["revised"] for c in cases if c["observer"]==role),
                         distance=avg(s["distance"] for s in sec), near=sum(s["distance"]<=56 for s in sec),
                         avg_hunger=avg(s["hunger"] for s in sec), max_hunger=max(s["hunger"] for s in sec),
                         hungry=sum(s["hunger"]>8 for s in sec), avg_energy=avg(s["energy"] for s in sec),
                         min_energy=min(s["energy"] for s in sec), tired=sum(s["energy"]<=3.5 for s in sec),
                         longest_tired=longest(sec, lambda s:s["energy"]<=3.5), avg_bored=avg(s["bored"] for s in sec),
                         traveled=last["traveled"], meals=last["eaten"], low_meals=low_meals, rest_bouts=len(rest),
                         **{a+"_samples":times[a] for a in ("together","eat","rest","play","follow","solo","explore","landmark","other")},
                         replies=len(model), p50_ms=round(median(m["inference_ms"] for m in model),3),
                         adopted=sum(d["reply_status"]=="adopted" for d in replies),
                         rule=sum(d["source"]=="social_rule" for d in replies),
                         **({"food_rule":sum(d["source"]=="food_rule" for d in replies)}
                            if meta.get("diet") in ("normal","preferences") else {}),
                         **({"interest_rule":sum(d["source"]=="interest_rule" for d in replies)}
                            if meta.get("stump_hobby") else {}),
                         fallback=sum(d["source"]=="fallback" for d in replies),
                         protected=sum(d["source"]=="model" and d["reply_status"]!="adopted" for d in replies),
                         stale=sum(d["reply_status"]=="stale" for d in replies),
                         max_same_goal=longest_same(model), overlap=sum(s["distance"] < 22 for s in sec),
                         closest=min(s["distance"] for s in sec),
                         **standardize(eligible,role,coordinates)))
    for i, e in offers.items():
        result = final.get(i, {})
        moments.append(dict(run=root.name, event=i, start_ms=e["sim_ms"], sender=e["actor"], receiver=e["target"],
                            end_ms=result.get("sim_ms"), result=result.get("kind", "pending"),
                            actor=result.get("actor"), reason=result.get("reason"), together_ms=result.get("together_ms")))
    return runs, bins, [dict(run=root.name, **c) for c in cases], [dict(run=root.name, **w) for w in windows], moments, offer_margins(root.name, data)


def longest_same(records):
    best = n = 0
    last = None
    for m in records:
        n = n+1 if m["goal"] == last else 1
        best, last = max(best, n), m["goal"]
    return best


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--cases", nargs="+", default=CASES)
    args = p.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    tables = {key: [] for key in ("runs", "windows", "attribution", "solitude", "events", "margins")}
    for name in args.cases:
        rows = summarize(args.input/name)
        for target, records in zip(tables.values(), rows, strict=True):
            target.extend(records)
        print(name, "verified", [(r["actor"],r["familiarity"],r["sent"],r["replies"]) for r in rows[0]],flush=True)
    for key, rows in tables.items():
        if rows:
            save(args.output / (key+".csv"), rows)


if __name__ == "__main__":
    main()

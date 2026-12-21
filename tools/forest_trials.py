"""Run the paired Step 8 suite from the desktop simulator, one process per arm."""
import argparse
from collections import Counter
import concurrent.futures
import csv
import hashlib
import json
from pathlib import Path
import re
import statistics
import subprocess
import time

SIM = Path(__file__).resolve().parents[1] / "sim"
GROUPS = [(60, ("A20", "A80")), (30, ("B12", "B30")),
          (30, ("Cnormal", "Chungry", "Ctired")), (30, ("Cfree", "Calone"))]
CASES = [(arm, seed) for n, arms in GROUPS for seed in range(101, 101+n) for arm in arms]


def run(out, jobs, cases=CASES):
    raw = out / "logs"
    raw.mkdir(parents=True, exist_ok=False)
    start = time.monotonic()

    def launch(case):
        arm, seed = case
        name = f"{arm}-{seed}.log"
        with (raw / name).open("wb") as log:
            subprocess.run(["./fishsim", "--forest", "--trial", arm, str(seed)],
                           cwd=SIM, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90)
        return name

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for i, name in enumerate(pool.map(launch, cases), 1):
            if i % 30 == 0:
                print(i, name, round(time.monotonic()-start, 2), flush=True)
    files = ["fishsim", "../model/out/model_q4.bin", "../model/out/tokenizer.bin",
             "forest_trial.inc", "forest_attribution_trial.inc", "forest_attribution.c", "forest_attribution.h",
             "forest_history.h", "forest.c", "forest_history.c", "forest_interaction.c", "advisor_llm.c", "forest_decision.c"]
    meta = dict(runs=len(cases), jobs=jobs, elapsed_seconds=time.monotonic()-start,
                sha256={f: hashlib.sha256((SIM / f).read_bytes()).hexdigest() for f in files})
    (out / "manifest.json").write_text(json.dumps(meta, indent=2) + "\n")


def elapsed(row):
    return int(row["sim_ms"]) - 60000


def first_ms(rows):
    return elapsed(rows[0]) if rows else None


def measure(path, arm, seed):
    text = path.read_text()
    assert text.startswith("advisor: schema v4, greedy decoding")
    def rows(tag):
        return [dict(field.split("=", 1) for field in line.split()[1:])
                for line in text.splitlines() if line.startswith(tag+" ")]
    start, = rows("trial-start")
    assert (start["arm"], int(start["seed"]), start["world"], start["hz"]) == (arm, seed, "4321", "60")
    actors = rows("trial-actor")
    response = arm in ("Cnormal", "Chungry", "Ctired")
    who = rows("fixture-offer")[0]["target"] if response else "Rabbit" if arm.startswith("B") else "Bear"
    assert [a["species"] for a in actors] == ["Bear", "Rabbit"]
    assert int(start["alone_until"]) == (70000 if arm == "Calone" else 0)
    for actor, relation in zip(actors, rows("forest-relationship"), strict=True):
        bear = actor["species"] == "Bear"
        subject = actor["species"] == who
        assert (actor["x"], actor["y"]) == ("200.0" if bear else "234.0", "196.0")
        assert float(actor["energy"]) == (3.3 if subject and arm == "Ctired" else 7)
        assert float(actor["hunger"]) == (8.2 if subject and arm == "Chungry" else 5.5)
        assert relation["peer_trust"] == "unset"
        assert relation["familiarity"] == (arm[1:] if bear and arm.startswith("A") else "unset")
    if arm.startswith("B"):
        history, = rows("fixture-history")
        assert history == dict(id="1", actor="Rabbit", target="Bear", outcome="declined",
                               sim_ms=str(60000 - 1000*int(arm[1:])))
    offers, events, decisions = rows("forest-offer"), rows("forest-social"), rows("forest-decision")
    terminal = [e for e in events if e["event"] not in ("invite", "accept")]
    assert len({e["id"] for e in terminal}) == len(terminal)
    for species in ("Bear", "Rabbit"):
        a, b = [r for r in rows("forest-memory") if r["species"] == species]
        assert int(a["count"]) == int(arm.startswith("B"))
        assert int(b["count"]) == int(a["count"]) + sum(int(e[species.lower()+"_remembered"]) for e in events)
    for e in events:
        assert e["rabbit_familiarity_delta"] == "0"
        assert int(e["bear_familiarity_delta"]) == int(arm.startswith("A") and e["event"] == "stay_completed")
    # Match each real reply to its recipient and to the executor.
    requests = re.findall(r"\[decision-debug request=(\d+) uid=(\w+) name=\w+\]", text)
    delivered = [(r["request"], r["uid"]) for r in decisions if r["request"] != "0"]
    assert requests == delivered and len(requests) == sum(int(r["replies"]) for r in rows("trial-end"))
    assert len(requests) == text.count("  model_input: ") == text.count("  raw_output: ")
    times = [float(t) for t in re.findall(r"inference_ms=([0-9.]+)", text)]
    assert len(times) == len(requests) and min(times) > 0
    consent = [e for e in events if e["event"] == "accept"]
    for e in consent:
        assert {d["species"] for d in decisions if d["sim_ms"] == e["sim_ms"] and
                d["executed"] == "play_together" and d["source"] == "social_rule"} == {"Bear", "Rabbit"}
    cutoff = 12000 if arm.startswith("B") else 10000 if arm in ("Calone", "Cfree") else 0
    eligible = [p for p in offers if p["actor"] == who and p["gate"] == "eligible"]
    invites = [e for e in events if e["event"] == "invite"]
    sent = [e for e in invites if e["actor"] == who]
    sent_ids = {e["id"] for e in sent}
    early = [p for p in offers if p["actor"] == who and elapsed(p) < cutoff]
    after = [p for p in eligible if elapsed(p) >= cutoff]
    peer_follow = any(d["species"] != who and d["executed"] == "follow_friend"
                      and d["phase"] == "walk" and elapsed(d) < cutoff for d in decisions)
    result = dict(arm=arm, seed=seed, subject=who, seconds=int(start["seconds"]), replies=len(requests),
                  eligible=len(eligible), first_eligible_ms=first_ms(eligible),
                  first_roll=eligible[0]["roll"] if eligible else None,
                  first_candidate=int(eligible[0]["candidate"]) if eligible else None,
                  sent_at_first=int(bool(sent) and first_ms(sent) == first_ms(eligible)) if eligible else None,
                  sent=len(sent), first_sent_ms=first_ms(sent), invitations=len(invites),
                  accepted_sent=sum(e["id"] in sent_ids for e in consent),
                  completed_sent=sum(e["id"] in sent_ids and e["event"] == "stay_completed" for e in terminal),
                  accepted=len(consent), completed=sum(e["event"] == "stay_completed" for e in terminal),
                  pending=len(invites)+int(response)-len(terminal),
                  peer_follow_early=int(peer_follow) if cutoff else None,
                  early_memory=sum(p["gate"] == "memory" for p in early),
                  early_solo=sum(p["gate"] == "alone" for p in early),
                  early_eligible=sum(p["gate"] == "eligible" for p in early),
                  early_sent=sum(elapsed(e)<cutoff for e in sent),
                  early_any=sum(elapsed(e)<cutoff for e in invites),
                  post_eligible_ms=first_ms(after) if cutoff else None,
                  post_sent=sum(elapsed(e)>=cutoff for e in sent) if cutoff else None,
                  post_any=sum(elapsed(e)>=cutoff for e in invites) if cutoff else None)
    if response:
        e = events[0]
        assert e["id"] == "1" and e["event"] in ("accept", "decline", "unanswered")
        own = [d for d in decisions if d["species"] == who]
        phase = {"Chungry":"eat","Ctired":"rest","Cnormal":"play"}[arm]
        reached = [d for d in own if d["phase"] == phase and
                   (arm != "Cnormal" or (d["interaction"] == "1" and d["executed"] == "play_together"))]
        recovery = [r for r in rows("trial-recovered") if r["species"] == who]
        resume = [d for d in own if reached and elapsed(d)>elapsed(reached[0]) and d["source"] == "model"
                  and d["phase"] != phase and (arm != "Ctired" or recovery and elapsed(d)>=elapsed(recovery[0]))]
        outcome = next((t["event"] for t in terminal if t["id"] == "1"), "pending")
        result.update(reply=e["event"], reason=e["reason"], outcome=outcome, first_action=own[0]["executed"],
                      first_source=own[0]["source"], first_phase=own[0]["phase"],
                      reached_ms=first_ms(reached), recovery_ms=first_ms(recovery), model_resume_ms=first_ms(resume))
    key = ([(a["species"], a["x"], a["y"], a["bold"], a["social"], a["rng"]) for a in actors],
           rows("fixture-offer") if response else None)
    return result, key, times


def analyze(out):
    if not (out / "manifest.json").is_file():
        raise SystemExit("Missing manifest. Wait for the complete suite before analyzing logs.")
    results, keys, latencies = [], {}, []
    for arm, seed in CASES:
        row, key, times = measure(out/"logs"/f"{arm}-{seed}.log", arm, seed)
        results.append(row)
        latencies.extend(times)
        keys[arm, seed] = key
    for count, arms in GROUPS:
        for seed in range(101,101+count):
            assert all(keys[arm, seed] == keys[arms[0], seed] for arm in arms)
    fields = list(dict.fromkeys(k for r in results for k in r))
    with (out/"results.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(results)
    print("runs", len(results), "seconds", sum(r["seconds"] for r in results),
          "delivered", len(latencies), "median ms", statistics.median(latencies))
    for _, arms in GROUPS:
        for arm in arms:
            group = [r for r in results if r["arm"] == arm]
            sent = [r["first_sent_ms"] for r in group if r["sent"]]
            print(arm, "runs", len(group), "ever sent", len(sent),
                  "median ms when sent", statistics.median(sent) if sent else "-")
            if arm.startswith("A"):
                print("  first candidate / sent / total offers / completed (either)",
                      *(sum(r[k] or 0 for r in group) for k in ("first_candidate", "sent_at_first", "sent", "completed")))
            elif arm.startswith("B") or arm in ("Cfree", "Calone"):
                print("  early sent / either / peer walked following / later eligible (runs)",
                      *(sum(bool(r[k]) for r in group) for k in
                        ("early_sent", "early_any", "peer_follow_early", "post_eligible_ms")))
            else:
                print("  replies", Counter((r["reply"], r["reason"], r["outcome"]) for r in group),
                      "reached", sum(r["reached_ms"] is not None for r in group))


def compare(out, replay, cases=CASES):
    # The elapsed host time of each inference is deliberately not reproducible.
    for arm, seed in cases:
        def normalized(root):
            text = (root / "logs" / f"{arm}-{seed}.log").read_text()
            return re.sub(r"(?m)^  inference_ms=[0-9.]+$", "", text)
        if normalized(out) != normalized(replay):
            raise SystemExit(f"Replay mismatch in {arm}-{seed}")
    print("Matched all", len(cases), "logs excluding inference_ms")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--analyze-only", action="store_true")
    parser.add_argument("--compare", type=Path, help="check all traces against an independent replay")
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run Python without -O so that validation is enabled.")
    if not args.analyze_only:
        run(args.output, args.jobs)
    analyze(args.output)
    if args.compare:
        compare(args.output, args.compare)

"""Audit a Pocket Forest run and inspect a real decision. No teacher labels or training."""
import argparse
from collections import Counter
import json
from pathlib import Path

STREAMS = ("decisions", "model_requests", "interactions", "observations", "outcomes")


def load(root):
    docs = {k: json.loads((root / f"{k}.json").read_text()) for k in ("manifest", "summary")}
    if "interests" in docs["summary"]:
        with (root / "interests.jsonl").open() as file:
            docs["interests"] = [json.loads(line) for line in file]
    if "space" in docs["summary"]:
        with (root / "space.jsonl").open() as file:
            docs["space"] = [json.loads(line) for line in file]
    for stream in STREAMS:
        with (root / f"{stream}.jsonl").open() as file:
            docs[stream] = [json.loads(line) for line in file]
    return docs


def require(ok, where):
    if not ok:
        raise ValueError(f"Invalid or incomplete recording at {where}")


def policy_view(d, uids):
    """Closed field lists, including nested structures. Never merge developer audit fields."""
    v = d["view"]
    if "space" in v:
        x = v["space"]
        require(set(x) == {"known", "estimate", "recent_exit"} and 0 <= x["estimate"] <= 100 and
                type(x["known"]) is bool and type(x["recent_exit"]) is bool, "private space fields")
    if "diet" in v:
        x = v["diet"]
        require(set(x) == {"interest", "since_meal_ms"} and x["interest"] in ("normal", "high") and
                (x["since_meal_ms"] is None or type(x["since_meal_ms"]) is int and x["since_meal_ms"] >= 0),
                "private diet fields")
    if "hobby" in v:
        h = v["hobby"]
        require(d["actor"] == "Bear" and set(h) == {"phase", "episode", "preference", "novelty",
                "played_s", "focus", "ready_ms"} and h["phase"] in ("free","walking","playing","paused")
                and .54999 <= h["preference"] <= .85001 and 0 <= h["novelty"] <= 1
                and 0 <= h["played_s"] <= 5.001 and 0 <= h["focus"] <= .56
                and (not h["focus"] or h["phase"] == "playing"), "private hobby fields")
    if "pastimes" in v:
        h = v["pastimes"]
        require(d["actor"]=="Rabbit" and set(h)=={"phase","kind","episode","pond","hop","pond_novelty",
                "hop_novelty","focus","absorbed","played_s","wait_ms"} and h["kind"] in ("pond","hop")
                and .54999<=h["pond"]<=.85001 and .24999<=h["hop"]<=.50001
                and 0<=h["played_s"]<=4.201 and 0<=h["focus"]<=.521, "private Rabbit fields")
    if "peer_interests" in v:
        profile = v["peer_interests"]
        require(set(profile) == {"pond", "stump", "hop", "current", "match"} and
                profile["current"] in ("none", "pond", "stump", "hop"), "peer belief fields")
        for topic in ("pond", "stump", "hop"):
            require(set(profile[topic]) == {"estimate", "confidence", "count"}, "peer interest fields")
    require(set(v) - {"space", "diet", "hobby", "pastimes", "peer_interests"} == {"personality", "self", "phase", "last_action", "action_age_ms", "alone",
                       "recovering_energy", "perception_v4", "was_playing_together", "choice",
                       "outgoing", "peer_expectation", "memories"}, "view fields")
    require(set(v["personality"]) == {"bold", "social"} and set(v["outgoing"]) == {"peer_trust", "familiarity"},
            "personality / direction")
    require(set(v["self"]) == {"x", "y", "heading", "speed", "hunger", "energy", "stress", "curiosity",
                                "bored", "eaten", "personal_goal", "personal_goal_age_s"}, "actor state")
    require(d["uid"] == uids[d["actor"]] and v["choice"] == d["kind"], "owner")
    require(len(v["memories"]) <= 64, "capacity")
    for m in v["memories"]:
        require(set(m) == {"event_id", "sim_ms", "outcome", "actor_uid", "target_uid", "peer_left", "belief"},
                "private memory fields")
        require(m["sim_ms"] <= d["sim_ms"] and {m["actor_uid"], m["target_uid"]} == set(uids.values()),
                "memory time or participants")
        if m["outcome"] == "unanswered":
            require(m["actor_uid"] == d["uid"], "unobserved timeout")
        b = m["belief"]
        if b is not None:
            axes = ("unknown", "social", "hunger", "fatigue")
            fields = {*axes, "guess", "eat_level", "rest_level"}
            if "interest" in b:
                fields |= {"interest", "topic"}
                axes += ("interest",)
                require(b["topic"] in ("pond","stump","hop") and b["interest"] in (0,18,36,54), "topic")
            require(set(b) == fields and sum(b[k] for k in axes) == 100,
                    "belief fields or sum")
            require((m["outcome"] == "declined" and m["actor_uid"] == d["uid"]) or
                    (m["peer_left"] and m["target_uid"] == d["uid"]), "attribution owner")
    return v


def visible_snapshot(d, uids):
    # Relative roles and elapsed time remain meaningful without importing the run,
    # absolute clock, setup condition, private peer data, or an eventual outcome.
    view = policy_view(d, uids)
    memories = [{"age_ms": d["sim_ms"] - m["sim_ms"],
                 "actor": "self" if m["actor_uid"] == d["uid"] else "peer",
                 "outcome": m["outcome"], "peer_left": m["peer_left"], "belief": m["belief"]}
                for m in view["memories"]]
    if "hobby" in view:
        # Keep the countdown, not a run clock, in a future candidate input.
        hobby = dict(view["hobby"])
        hobby["ready_in_ms"] = max(0, hobby.pop("ready_ms") - d["sim_ms"])
        view = dict(view, hobby=hobby)
    return dict(view, memories=memories)


class RabbitHobbyAudit:
    """Replay only observable hobby state. Keep developer causes out of both character views."""
    def __init__(self):
        self.preference = {"pond": .70, "hop": .40}
        self.last = {}
        self.activity, self.phase = "pond", "free"
        self.episode = self.ready = self.played = self.freshness = 0
        self.absorbed = False

    def check(self, d):
        now, v = d["sim_ms"], d["view"]
        h = v["pastimes"]
        novelty = {k:min(1, (now-self.last.get(k, -90000))/90000) for k in self.preference}
        for key, value in self.preference.items():
            require(abs(h[key]-value)<2e-6 and abs(h[key+"_novelty"]-novelty[key])<2e-6,
                    "independent preference history")
        duration = 4.2 if self.activity=="pond" else 2.04
        focus = (.52 if self.absorbed else .12)*self.freshness*(1-.45*h["played_s"]/duration)
        if self.phase!="playing":
            focus = 0
        require((h["phase"],h["kind"],h["episode"])==(self.phase,self.activity,self.episode)
                and h["absorbed"]==(self.absorbed and self.phase!="free")
                and h["wait_ms"]==max(0,self.ready-now) and abs(h["focus"]-focus)<2e-6,
                f'Rabbit hobby history at {d["decision_id"]}')
        if d["kind"]=="respond" and d["sample"]:
            base = .06+.22*(1-v["personality"]["social"]/9)
            require(abs(d["sample"]["probability"]-base-(1-base)*focus)<2e-6 and
                    (d["selected"]=="decline")==d["sample"]["passed"],"Rabbit focus")
        c = d.get("hobby_check")
        if c:
            e = c["event"]
            if c["versus_follow"]:
                require(d["model_goal"]=="follow_friend" and d["request_id"]>0 and not v["alone"] and
                        d["follow"]["fresh"] and not d["follow"]["deferred"] and
                        (c["roll"]<c["probability"])==(d["source"]=="interest_rule") and
                        (d["reply_status"]=="adopted")==(d["executed"]=="follow_friend"),
                        "new, eligible follow proposal")
            if c["continuing"]:
                keep = .25+focus if self.phase=="playing" else .50 if self.absorbed else .18
                require(c["versus_follow"] and self.phase!="free" and abs(keep-c["probability"])<2e-6,
                        "new follow during hobby")
            if e in ("started","passed_by"):
                require(self.phase=="free" and now>=self.ready and not c["continuing"] and
                        v["self"]["bored"]>=2.49999 and v["self"]["energy"]>=3.89999 and
                        0<=c["roll"]<1 and 0<=c["pond_probability"]<=c["probability"]<=.95001 and
                        (e=="started")==(c["roll"]<c["probability"]), "Rabbit draw")
                self.ready = now+8000
                if e=="started":
                    self.episode += 1
                    self.activity = "pond" if c["roll"]<c["pond_probability"] else "hop"
                    self.freshness = novelty[self.activity]
                    self.absorbed = v["self"]["bored"]>=4 and self.freshness>=.75
                    self.phase = "playing" if self.activity=="hop" or c["distance"]<=1 else "walking"
                    require((self.activity=="pond" and c["distance"]<=175.001) or
                            (self.activity=="hop" and v["self"]["energy"]>=4.59999), "start conditions")
            elif e=="arrived":
                require(self.phase=="walking" and c["distance"]<=1, "reached pond")
                self.phase = "playing"
            elif e=="paused":
                require(self.phase in ("playing","walking") and d["executed"]=="play_together", "shared play")
                self.phase, self.played = "paused", c["played_s"]
            elif e=="resumed":
                require(self.phase=="paused" and abs(self.played-h["played_s"])<1e-5, "pause duration")
                self.phase = "playing" if self.activity=="hop" or c["distance"]<=1 else "walking"
            elif e=="kept_activity":
                require(c["continuing"] and c["roll"]<c["probability"], "kept own plan")
            else:
                require(e in ("interrupted","completed") and self.phase!="free", "single settlement")
                if e=="completed":
                    require(abs(c["played_s"]-duration)<.001 and d["source"]=="interest_rule", "completion")
                if c["played_s"]>=1:
                    target = .25+.25*min(1,c["relief"]/2) if self.activity=="hop" else .55+.30*min(1,c["relief"]/4)
                    self.preference[self.activity] += .10*(target-self.preference[self.activity])
                if c["played_s"]>0:
                    self.last[self.activity] = now
                self.ready = now + (26000 if c["played_s"] else 12000)
                self.phase = "free"
            require((c["kind"],c["phase"],c["episode"])==(self.activity,self.phase,self.episode)
                    and abs(c["preference"]-self.preference[self.activity])<2e-6 and
                    abs(c["freshness"]-self.freshness)<2e-6 and 0<=c["relief"]<=1.401*c["played_s"]+.001,
                    "episode accounting")
        if d["source"]=="interest_rule":
            require(d["priority_goal"]=="none" and not d["protect_meal"] and not d["together"] and
                    d["executed"] in ("approach_pond","watch_pond","solo_hop") and
                    d["phase"]=={"approach_pond":"walk","watch_pond":"idle","solo_hop":"play"}[d["executed"]],
                    "Rabbit interest action")
            if d["executed"]!="approach_pond":
                a = d["after_tick"]
                require(a["speed"]==0 and abs(a["x"]-v["self"]["x"])<.0001 and
                        abs(a["y"]-v["self"]["y"])<.0001, "stationary hop or watch")


def validate(data):
    meta, summary = data["manifest"], data["summary"]
    require(meta["schema_version"] == 1 and meta["model_schema"] == 4, "version")
    require(meta["run_id"] == summary["run_id"], "summary")
    uids = meta["uids"]
    for k in ("decisions", "interactions", "observations", "outcomes"):
        require(len(data[k]) == summary[k], k)
    diet = meta.get("diet", "legacy")
    require(diet in ("legacy", "metabolism", "normal", "preferences"), "diet mode")
    diet_enabled = diet in ("normal", "preferences")
    last_meal, last_check, pursuit, consumed = {}, {}, {}, set()
    space_enabled = meta.get("space_learning", False)
    updates = data.get("space", [])
    require(len(updates) == summary.get("space", 0) and (space_enabled or not updates), "space count")
    streams = STREAMS + (("space",) if "space" in data else ())
    mode = meta.get("peer_interest", "off")
    require(mode in ("off","watch","active"), "peer mode")
    if "interests" in data:
        streams += ("interests",)
    require(len(data.get("interests", [])) == summary.get("interests",0), "peer updates")
    learned_topics = {}
    timeline = sorted((r for k in streams for r in data[k]), key=lambda r: r["seq"])
    hobby = meta.get("stump_hobby", False)
    rabbit = RabbitHobbyAudit() if meta.get("rabbit_hobby") else None
    preference, episode, phase, played, freshness = .7, 0, "free", 0, 0
    last_play, ready = None, 0
    estimates, exits, settled, responses = {}, {}, set(), {}
    def estimate(who, ms):
        last, value = estimates.get(who, (-600000, 50))
        age = ms - last
        require(age >= 0, "future space cue")
        return 50 + (value-50) * max(0, 1-age/600000), age < 600000
    known = {}
    for n, r in enumerate(timeline, 1):
        who, kind = r["actor"], r["kind"]
        require(r["seq"] == n and r["run_id"] == meta["run_id"] and who in uids, f"sequence {n}")
        require(meta["start_ms"] <= r["sim_ms"] <= summary["end_ms"], f"timestamp {n}")
        if kind == "leave" and "effects" in r:
            exits[r["target"]] = (r["interaction_id"], r["sim_ms"])
        if kind in ("accept", "decline") and "effects" in r:
            responses[r["interaction_id"]] = (who, r["sim_ms"])
        if "exit_event" in r:
            key, start = exits[who]
            age = r["sim_ms"] - start
            require(key == r["exit_event"] and key not in settled and 0 <= age <= 16000, "space event")
            settled.add(key)
            if kind == "visible_step_back":
                require(age < 10000 and r["followed_px"] >= 5 and r["backstep_px"] >= 8 and
                        not r["reply_event"], "unseen retreat")
                delta = 6
            else:
                require(age >= 10000 and responses.get(r["reply_event"]) == (who, r["sim_ms"]) and
                        kind == ("invited_after_follow" if r["followed_px"] >= 5 else "invited_later"), "return")
                delta = -3 if kind == "invited_after_follow" else -1
            before = estimate(who, r["sim_ms"])[0]
            require(abs(before-r["before"]) < .0001 and
                    abs(min(100, max(0, before+delta))-r["after"]) < .0001, "space change")
            estimates[who] = (r["sim_ms"], r["after"])
        if "memory" in r:
            m = r["memory"]
            require(m["sim_ms"] <= r["sim_ms"], "observation time")
            known[who, m["event_id"]] = m
        if kind == "interest":
            key = who, r["topic"]
            last, value, conf, count = learned_topics.get(key, (-900000,.5,0,0))
            age = r["sim_ms"]-last
            prev = conf*max(0,1-age/900000)
            if not prev:
                value = .5
            require(mode != "off" and 0 <= r["distance"] <= 140 and age >= 8000 and
                    abs(r["confidence_before"]-prev)<2e-6 and abs(value-r["before"])<2e-6 and
                    r["count"] == min(count+1,65535) and r["held_ms"]>=500, "observation history")
            target, weight = {"brief_stop":(.25,.13), "closed_gap":(.18,.25), "stationary_play":(.95,.28),
                              "lingered":(.74,.12), "arrived_and_stayed":(.90,.24), "stayed_behind":(.95,.30),
                              "moved_together":(.5,.16), "stopped":(.75,.14)}[r["cue"]]
            if (target-.5)*(value-.5)<0:
                prev *= .68
            confidence = prev*.8 if target==.5 else prev+weight*.72*(1-prev)
            require(abs(r["after"]-(value+weight*(target-value)))<2e-6 and
                    abs(r["confidence"]-confidence)<2e-6, "interest update")
            learned_topics[key] = r["sim_ms"], r["after"], r["confidence"], r["count"]
        if kind == "interest_match":
            require(mode=="active" and 600 <= r["sim_ms"]-r["memory"]["sim_ms"] <= 3000 and
                    r["memory"]["belief"]["interest"] > 0, "interest attribution")
        if "decision_id" in r:
            v = policy_view(r, uids)
            require(("peer_interests" in v)==(mode!="off"), "interest mode")
            if "peer_interests" in v:
                profile = v["peer_interests"]
                for topic in ("pond","stump","hop"):
                    last, value, conf, count = learned_topics.get((who,topic), (-900000,.5,0,0))
                    expected = conf*max(0,1-(r["sim_ms"]-last)/900000)
                    b = profile[topic]
                    require(b["count"] == count and abs(b["confidence"]-expected)<2e-6 and
                            abs(b["estimate"]-(value if expected else .5))<2e-6, "actor interest history")
                topic = profile["current"]
                if topic != "none":
                    b = profile[topic]
                    require(b["count"]>=2 and b["confidence"]>=.149999 and b["estimate"]>.55 and
                            abs(profile["match"]-b["confidence"]*b["estimate"])<2e-6, "interest strength")
                else:
                    require(profile["match"]==0,"no cue")
                if kind=="invite" and r["sample"]:
                    adjustment = .08*profile["match"] if mode=="active" else 0
                    require(abs(max(.03,r["timing"]["before"]-adjustment)-r["sample"]["probability"])<2e-6,
                            "timing adjustment")
            require(("pastimes" in v)==(rabbit is not None and who=="Rabbit"), "Rabbit private hobbies")
            if "pastimes" in v:
                rabbit.check(r)
            require(("hobby" in v) == (hobby and who == "Bear"), "hobby owner")
            if "hobby" in v:
                h, now = v["hobby"], r["sim_ms"]
                novelty = 1 if last_play is None else min(1,(now-last_play)/90000)
                focus = preference * freshness * (.65-.35*h["played_s"]/5) if phase == "playing" else 0
                require(h["episode"] == episode and h["phase"] == phase and h["ready_ms"] == ready and
                        abs(h["preference"]-preference)<2e-6 and abs(h["novelty"]-novelty)<2e-6 and
                        abs(h["focus"]-focus)<2e-6, f"hobby history {n}")
                if kind == "respond" and r["sample"]:
                    base = .06 + .22*(1-v["personality"]["social"]/9)
                    require(abs(r["sample"]["probability"] - base - (1-base)*focus)<2e-6 and
                            (r["selected"]=="decline")==r["sample"]["passed"], "interest response")
                c = r.get("hobby_check")
                if c:
                    event = c["event"]
                    if event in ("started","passed_by"):
                        require(phase=="free" and now>=ready and (event=="started")==(
                            c["roll"]<c["probability"]) and 0<=c["roll"]<1 and
                            .02999<=c["probability"]<=.90001 and c["distance"]<=175.001, "hobby draw")
                        ready = now+8000
                        if event=="started":
                            episode += 1
                            played, freshness = 0, novelty
                            phase = "playing" if c["distance"]<=1 else "walking"
                    elif event=="arrived":
                        require(phase=="walking" and c["distance"]<=1, "arrival")
                        phase = "playing"
                    elif event=="paused":
                        require(phase in ("playing","walking") and r["executed"]=="play_together", "pause")
                        phase, played = "paused", c["played_s"]
                    elif event=="resumed":
                        require(phase=="paused" and abs(played-h["played_s"])<1e-5, "pause clock")
                        phase = "playing" if c["distance"]<=1 else "walking"
                    else:
                        require(phase!="free" and event in ("completed","interrupted"), "hobby settlement")
                        if event=="completed":
                            require(c["played_s"]>=4.999 and r["executed"]=="play_stump", "early reward")
                        if c["played_s"]>=1:
                            preference += .1*(.55+.30*min(1,c["relief"]/4)-preference)
                        if c["played_s"]>0:
                            last_play = now
                        ready = now + (26000 if c["played_s"]>0 else 12000)
                        phase = "free"
                    require(c["episode"]==episode and c["phase"]==phase and
                            abs(c["preference"]-preference)<2e-6 and abs(c["freshness"]-freshness)<2e-6 and
                            0<=c["relief"]<=1.401*c["played_s"]+.001, "hobby update")
                if r["source"]=="interest_rule":
                    require(r["priority_goal"]=="none" and not r["protect_meal"] and not r["together"] and
                            r["executed"] in ("approach_stump","play_stump") and
                            (r["phase"]=="play")== (r["executed"]=="play_stump"), "hobby action")
            require(("diet" in v) == diet_enabled, "diet mode")
            if diet_enabled:
                now = r["sim_ms"]
                age = now-last_meal[who] if who in last_meal else None
                high = who == "Rabbit" and diet == "preferences"
                require(v["diet"] == {"interest": "high" if high else "normal", "since_meal_ms": age},
                        f"diet history {n}")
                if kind == "action":
                    check = r.get("food_check")
                    hungry = v["self"]["hunger"]
                    if check:
                        reason = check["kind"]
                        require(0 <= check["spot"] < 3 and check["distance"] >= 0 and
                                r["priority_goal"] == "none" and not r["protect_meal"] and not r["together"],
                                "food candidate")
                        if reason == "consumed_request":
                            require(r["previous_request"] in consumed and r["executed"] == "idle"
                                    and check["roll"] is None, "spent food goal")
                        elif reason == "cooldown":
                            require(age is not None and age < 60000 and check["roll"] is None
                                    and r["executed"] != "seek_food", "satiety")
                        else:
                            require(0 <= check["roll"] < 1 and (age is None or age >= 60000), "food draw")
                            passed = check["roll"] < check["probability"]
                            if reason == "nearby_food":
                                require(check["distance"] <= 56 and now-last_check.get(who, -15000) >= 15000 and
                                        not v["alone"] and not v.get("space", {}).get("recent_exit", False)
                                        and v["phase"] != "rest", "food opportunity")
                                last_check[who] = now
                                probability = .24 if high else .025
                                require(passed == (r["reason"] == "food_interest"), "nearby choice")
                                if passed:
                                    pursuit[who] = now
                            else:
                                require(reason == "model_food" and hungry < 2 and r["model_goal"] == "seek_food" and
                                        passed == (r["reply_status"] == "adopted"), "review model food")
                                probability = .65 if high else .12
                            require(abs(check["probability"]-probability) < 1e-6, "food interest")
                    if r["source"] == "food_rule":
                        require(r["reason"] in ("food_interest", "satiated", "finish_eating") and
                                r["priority_goal"] == "none" and not r["together"], "diet priority")
                        if r["reason"] == "food_interest":
                            require(who in pursuit and now-pursuit[who] < 2000 and r["executed"] == "seek_food",
                                    "unearned snack")
                    if r["after_tick"]["eaten"] != v["self"]["eaten"]:
                        require(r["after_tick"]["eaten"] == v["self"]["eaten"]+1 and r["phase"] == "eat" and
                                r["executed"] == "seek_food" and not r["protect_meal"] and
                                (age is None or age >= 60000 or hungry > 8), "actual meal")
                        if r["action_request"]:
                            require(r["action_request"] not in consumed or hungry > 8, "duplicate food request")
                            consumed.add(r["action_request"])
                        last_meal[who] = now
                        pursuit.pop(who, None)
            require(("space" in v) == space_enabled, "space mode")
            if space_enabled:
                score, learned = estimate(who, r["sim_ms"])
                recent = who in exits and 0 <= r["sim_ms"] - exits[who][1] < 10000
                require(abs(score-v["space"]["estimate"]) < .0001 and v["space"]["known"] == learned
                        and recent == v["space"]["recent_exit"], "future or missing space history")
                p = r.get("follow")
                if p and recent:
                    social = v["personality"]["social"]/9
                    base = min(.85, max(0, -v["peer_expectation"]*(.45-.15*social)))
                    def defer(x):
                        extra = min(.8, max(.05, .40 + .007*(x-50) + .1*(.5-social)))
                        return min(.85, base+(1-base)*extra)
                    require(p["exit_event"] == exits[who][0] and abs(p["base"]-base) < .00001 and
                            abs(p["neutral"]-defer(50)) < .00001 and abs(p["probability"]-defer(score)) < .00001,
                            "space probability")
                elif p:
                    require("exit_event" not in p, "expired space review")
            for m in v["memories"]:
                if m["sim_ms"] >= meta["start_ms"]:
                    require(known.get((who, m["event_id"])) == m, f"missing/future evidence at {n}")
            require(r["training"] == {"review_status": "unreviewed", "teacher_label": None}, "raw labels")
            if kind != "action":
                p = r["sample"]
                require(r["source"] == "social_rule", "social source")
                if p:
                    require(p["passed"] == (p["roll"] < p["probability"]), "social draw")
    sent, delivered = {}, {}
    for m in data["model_requests"]:
        key = m["request_id"]
        require(m["uid"] == uids[m["actor"]], "request uid")
        if m["kind"] == "dispatch":
            require(key not in sent, "duplicate dispatch")
            sent[key] = m
        else:
            require(m["kind"] == "reply" and key in sent and key not in delivered, f"delivery {key}")
            req = sent[key]
            require(req["uid"] == m["uid"] and req["seq"] < m["seq"] and m["requested_s"] <= m["delivered_s"]
                    and m["inference_ms"] > 0 and req["encoded"] + " ->" == m["input"], f"model {key}")
            delivered[key] = m
    require((len(sent), len(delivered)) == (summary["dispatched"], summary["delivered"]), "reply counts")
    outcomes = {r["segment_id"]: r for r in data["outcomes"]}
    require(len(outcomes) == len(data["outcomes"]), "duplicate outcome")
    seen, segments = set(), set()
    for n, d in enumerate(data["decisions"], 1):
        require(d["decision_id"] == n, f"decision {n}")
        if d["kind"] != "action":
            continue
        key, segment = d["request_id"], d["segment_id"]
        if key:
            require(key in delivered and key not in seen and delivered[key]["uid"] == d["uid"] and
                    delivered[key]["seq"] < d["seq"] and delivered[key]["goal"] == d["model_goal"], f"request {key}")
            seen.add(key)
            require((d["reply_status"] == "adopted") == (d["action_request"] == key), "adoption")
        if d["source"] == "model":
            a = delivered[d["action_request"]]
            require(a["uid"] == d["uid"] and a["seq"] < d["seq"] and a["goal"] == d["executed"], "source")
        else:
            require((d["source"] in ("social_rule", "fallback") or (hobby if d["actor"]=="Bear" else rabbit is not None) and
                     d["source"] == "interest_rule" or diet_enabled and d["source"] == "food_rule")
                    and not d["action_request"], "rule attribution")
        p = d["follow"]
        if p:
            require(delivered[p["request_id"]]["goal"] == "follow_friend" and
                    p["deferred"] == (p["roll"] < p["probability"]), "follow review")
        o = outcomes[segment]
        require(o["actor"] == d["actor"] and o["action"] == d["executed"] and
                o["start_ms"] <= d["sim_ms"] <= o["sim_ms"] and d["seq"] < o["seq"] and
                o["duration_ms"] == o["sim_ms"] - o["start_ms"], f"segment {segment}")
        if o["status"] == "run_end":
            require(o["completed"] is None, "censored outcome")
        segments.add(segment)
    require(segments == set(outcomes) and seen == set(delivered), "disconnected records")
    for event in data["interactions"]:
        for who, effect in event["effects"].items():
            require(effect["remembered"] == ((who, event["interaction_id"]) in known)
                    or event["kind"] in ("invite", "accept"), "memory effect")


def inspect(data, request):
    """Return historical input and later evidence separately, for human review only."""
    model = [m for m in data["model_requests"] if m["request_id"] == request]
    decisions = data["decisions"]
    d, = [x for x in decisions if x.get("request_id") == request]
    o, = [x for x in data["outcomes"] if x["segment_id"] == d["segment_id"]]
    following = next((x for x in decisions if x["actor"] == d["actor"] and x["kind"] == "action" and
                      x["seq"] > d["seq"] and x["segment_id"] != d["segment_id"]), None)
    return {"manifest": data["manifest"], "model": model, "decision": d, "segment_outcome": o,
            "same_segment_decisions": [x["decision_id"] for x in decisions if x.get("segment_id") == d["segment_id"]],
            "next_segment": following,
            "next_reply": next((m for m in data["model_requests"] if following and m["kind"] == "reply"
                                and m["request_id"] == following["request_id"]), None),
            "later_observations": [r for r in data["observations"] if r["actor"] == d["actor"] and
                                   r["seq"] > d["seq"] and r["memory"]["event_id"] == d["interaction_id"]],
            "developer_only": [r for r in data["interactions"] if r["interaction_id"] == d["interaction_id"]]}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("run", type=Path)
    p.add_argument("--request", type=int, help="inspect one delivered request and its outcome")
    p.add_argument("--views", type=Path, help="new JSONL with only actor-visible snapshots, no labels")
    args = p.parse_args()
    try:
        data = load(args.run)
        validate(data)
        if args.views:
            with args.views.open("x") as out:
                for d in data["decisions"]:
                    print(json.dumps(visible_snapshot(d, data["manifest"]["uids"]), allow_nan=False), file=out)
        if args.request is not None:
            print(json.dumps(inspect(data, args.request), indent=2, allow_nan=False))
        else:
            print(json.dumps(dict(data["summary"], sources=Counter(d["source"] for d in data["decisions"]
                                                                   if d["kind"] == "action")), indent=2))
    except (OSError, ValueError, TypeError, KeyError) as exc:
        p.error(str(exc))


if __name__ == "__main__":
    main()

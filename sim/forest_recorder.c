// Desktop-only, write-only observer. All calls, including model delivery, run on
// the simulation thread. No inference calls, RNG draws or state mutations here.
#include "forest_recorder.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

enum stream { DECISIONS, MODEL, EVENTS, OBSERVATIONS, OUTCOMES, SPACE, INTERESTS, MANIFEST, SUMMARY, FILES };
static const char *const files[] = {
    "decisions.jsonl", "model_requests.jsonl", "interactions.jsonl", "observations.jsonl",
    "outcomes.jsonl", "space.jsonl", "interests.jsonl", "manifest.json", "summary.json"
};
static const char *const actors[] = {"Bear", "Rabbit"};
typedef struct {
    uint64_t id, start, request;
    uint32_t interaction;
    const char *action, *source, *phase, *reason;
    int eaten;
} segment_t;

struct forest_recorder {
    FILE *out[FILES];
    char run[72];
    uint64_t seq, decisions, sent, delivered, segments, outcomes, events, observations, updates, interests;
    segment_t active[FOREST_SOCIAL_ACTORS];
};

static const char *boolean(bool x) { return x ? "true" : "false"; }
static const char *goal_name(goal_id_t goal) { return (unsigned)goal < GOAL_COUNT ? GOAL_NAMES[goal] : "none"; }

static void string(FILE *out, const char *s) {
    fputc('"', out);
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p < 32) fprintf(out, "\\u%04x", *p);
        else {
            if (*p == '"' || *p == '\\') fputc('\\', out);
            fputc(*p, out);
        }
    }
    fputc('"', out);
}

static FILE *begin(forest_recorder_t *r, enum stream s, int i, uint64_t ms, const char *kind) {
    FILE *out = r->out[s];
    fprintf(out, "{\"run_id\":\"%s\",\"seq\":%" PRIu64 ",\"sim_ms\":%" PRIu64
            ",\"actor\":\"%s\",\"kind\":\"%s\"", r->run, ++r->seq, ms, actors[i], kind);
    return out;
}

forest_recorder_t *forest_recorder_open(const char *dir, const tank_t *t, const char *trial,
                                        uint32_t seed, uint32_t model_seed, const forest_interaction_t *social, bool space,
                                        forest_diet_mode_t diet, bool hobby, bool rabbit_hobby, peer_mode_t mode) {
    // A fresh directory protects previous experiments, including partial runs.
    if (mkdir(dir, 0700)) { perror(dir); return NULL; }
    forest_recorder_t *r = calloc(1, sizeof *r);
    if (!r) { perror("forest recorder"); return NULL; }
    for (int i = 0; i < FILES; i++) {
        char path[4096];
        if (snprintf(path, sizeof path, "%s/%s", dir, files[i]) >= (int)sizeof path) errno = ENAMETOOLONG;
        else r->out[i] = fopen(path, "wx");
        if (!r->out[i]) {
            perror(files[i]);
            while (i) fclose(r->out[--i]);
            free(r);
            return NULL;
        }
    }
    struct timespec now = {0};
    timespec_get(&now, TIME_UTC);
    snprintf(r->run, sizeof r->run, "%lld-%09ld-%d", (long long)now.tv_sec, now.tv_nsec, getpid());
    FILE *out = r->out[MANIFEST];
    fprintf(out, "{\"peer_interest\":\"%s\",\"peer_bytes\":%zu,", mode == PEER_ACTIVE ? "active" :
            mode == PEER_WATCH ? "watch" : "off", 2*sizeof(peer_interest_t)+sizeof(mode));
    fprintf(out, "\"rabbit_hobby\":%s,\"stump_hobby\":%s,", boolean(rabbit_hobby), boolean(hobby));
    fprintf(out, "\"schema_version\":1,\"diet\":\"%s\",\"space_learning\":%s,\"run_id\":\"%s\",\"trial\":", forest_diet_name(diet), boolean(space), r->run);
    if (trial) string(out, trial); else fputs("null", out);
    fprintf(out, ",\"start_ms\":%" PRIu64 ",\"hz\":%s,\"world_seed\":%u,\"social_seed\":%u,"
            "\"social_rng\":[%u,%u],\"follow_rng\":[%u,%u],\"model_seed\":%u,\"model\":\"model_q4.bin\","
            "\"tokenizer\":\"tokenizer.bin\",\"model_schema\":%d,\"decoding\":\"%s\","
            "\"uids\":{\"Bear\":\"%08x\",\"Rabbit\":\"%08x\"},\"recorder_bytes\":%zu}\n",
            (uint64_t)(t->clock * 1000), trial ? "60" : "null", t->rng, seed, social->rng[0], social->rng[1],
            social->follow_rng[0], social->follow_rng[1], model_seed, advisor_core_schema(),
            advisor_core_sample ? "sampled" : "greedy", t->fish[0].uid, t->fish[1].uid, sizeof *r);
    return r;
}

static void state(FILE *out, const fish_t *f) {
    fprintf(out, "{\"x\":%.9g,\"y\":%.9g,\"heading\":%.9g,\"speed\":%.9g,\"hunger\":%.9g,\"energy\":%.9g,"
            "\"stress\":%.9g,\"curiosity\":%.9g,\"bored\":%.9g,\"eaten\":%d,\"personal_goal\":\"%s\","
            "\"personal_goal_age_s\":%.9g}", f->x, f->y, f->heading, f->speed, f->hunger, f->energy,
            f->stress, f->curiosity, f->bored, f->eaten, goal_name(f->goal.id), f->goal_age);
}

static void axis(FILE *out, forest_relationship_axis_t a) {
    if (a.known) fprintf(out, "%d", a.value); else fputs("null", out);
}

static void memory(FILE *out, const forest_memory_entry_t *e) {
    static const char *const outcomes[] = {"none", "declined", "unanswered", "completed", "interrupted"};
    fprintf(out, "{\"event_id\":%u,\"sim_ms\":%" PRIu64 ",\"actor_uid\":\"%08x\",\"target_uid\":\"%08x\","
            "\"outcome\":\"%s\",\"peer_left\":%s,\"belief\":", e->event_id, e->sim_ms, e->actor_uid, e->target_uid,
            outcomes[e->outcome], boolean(e->peer_left));
    if (e->prior_social) {
        forest_belief_t b = forest_attribution_belief(e);
        fprintf(out, "{\"unknown\":%u,\"hunger\":%u,\"fatigue\":%u,\"social\":%u,\"guess\":\"%s\","
                "\"eat_level\":%u,\"rest_level\":%u", b.unknown, b.hunger, b.fatigue, b.social,
                forest_attribution_name(forest_attribution_guess(b)), e->seen_cues & 3, (e->seen_cues >> 2) & 3);
        if (e->seen_cues >> 4)
            fprintf(out,",\"interest\":%u,\"topic\":\"%s\"",b.interest,peer_topic_name((e->seen_cues >> 4)&3));
        fputc('}',out);
    } else fputs("null", out);
    fputc('}', out);
}

static FILE *decision(forest_recorder_t *r, int i, uint64_t ms, forest_view_t v, const char *kind) {
    FILE *out = begin(r, DECISIONS, i, ms, kind);
    const segment_t *last = &r->active[i];
    fprintf(out, ",\"decision_id\":%" PRIu64 ",\"uid\":\"%08x\","
            "\"training\":{\"review_status\":\"unreviewed\",\"teacher_label\":null},"
            "\"view\":{\"personality\":{\"bold\":%.0f,\"social\":%.0f},\"self\":",
            ++r->decisions, v.self->uid, v.self->bold * 9, v.self->sociable * 9);
    state(out, v.self);
    fprintf(out, ",\"phase\":\"%s\",\"last_action\":\"%s\",\"action_age_ms\":%" PRIu64
            ",\"alone\":%s,\"recovering_energy\":%s,\"perception_v4\":", v.phase,
            last->action ? last->action : "none", last->action ? ms - last->start : 0, boolean(v.alone), boolean(v.recovering));
    string(out, v.perception);
    fprintf(out, ",\"was_playing_together\":%s,\"choice\":\"%s\"", boolean(v.playing), kind);
    fputs(",\"outgoing\":{\"familiarity\":", out);
    axis(out, v.outgoing->axes.familiarity);
    fputs(",\"peer_trust\":", out);
    axis(out, v.outgoing->axes.trust);
    fprintf(out, "},\"peer_expectation\":%.9g,\"memories\":[",
            forest_peer_expectation(v.memory, v.outgoing->to_uid, ms));
    for (size_t k = 0; k < forest_memory_count(v.memory); k++) {
        if (k) fputc(',', out);
        memory(out, forest_memory_recent(v.memory, k));
    }
    fputc(']', out);
    if (v.peer) {
        peer_topic_t topic;
        float match = peer_match(v.peer,ms,&topic);
        fprintf(out, ",\"peer_interests\":{\"current\":\"%s\",\"match\":%.9g", peer_topic_name(topic),match);
        for (int k=1; k<PEER_TOPICS; ++k) {
            peer_belief_t b = peer_estimate(v.peer,k,ms);
            fprintf(out, ",\"%s\":{\"estimate\":%.9g,\"confidence\":%.9g,\"count\":%u}",
                    peer_topic_name(k),b.preference,b.confidence,b.observations);
        }
        fputc('}',out);
    }
    if (v.has_hobby) {
        const forest_hobby_t *h = &v.hobby;
        if (h->kind != HOBBY_STUMP) {
            fprintf(out, ",\"pastimes\":{\"kind\":\"%s\",\"phase\":\"%s\",\"episode\":%u,"
                    "\"pond\":%.9g,\"hop\":%.9g,\"pond_novelty\":%.9g,\"hop_novelty\":%.9g,"
                    "\"played_s\":%.9g,\"focus\":%.9g,\"absorbed\":%s,\"wait_ms\":%" PRIu64 "}",
                    forest_activity_name(h->kind), forest_hobby_phase(h->phase), h->episode,
                    h->main.preference, h->hop.preference, forest_interest_novelty(&h->main, ms),
                    forest_interest_novelty(&h->hop, ms), h->played, forest_hobby_focus(h),
                    boolean(h->phase != HOBBY_FREE && h->absorbed), h->next_check>ms ? h->next_check-ms : 0);
        } else fprintf(out, ",\"hobby\":{\"phase\":\"%s\",\"episode\":%u,\"preference\":%.9g,\"novelty\":%.9g,"
                "\"played_s\":%.9g,\"focus\":%.9g,\"ready_ms\":%" PRIu64 "}",
                forest_hobby_phase(h->phase), h->episode, h->main.preference, forest_hobby_novelty(h, ms),
                h->played, forest_hobby_focus(h), h->next_check);
    }
    if (v.diet) {
        fprintf(out, ",\"diet\":{\"interest\":\"%s\",\"since_meal_ms\":", v.diet->high ? "high" : "normal");
        if (v.diet->ate) fprintf(out, "%" PRIu64, ms - v.diet->last_meal);
        else fputs("null", out);
        fputc('}', out);
    }
    if (v.space) {
        fprintf(out, ",\"space\":{\"estimate\":%.9g,\"known\":%s,\"recent_exit\":%s}",
                forest_space_estimate(v.space, ms),
                boolean(v.space->evidence_event && ms - v.space->updated_ms < SPACE_FADE_MS),
                boolean(forest_space_recent(v.space, ms)));
    }
    fputc('}', out);
    return out;
}

static void tokens(FILE *out, const int *ids, int n) {
    fputc('[', out);
    for (int i = 0; i < n; i++) fprintf(out, "%s%d", i ? "," : "", ids[i]);
    fputc(']', out);
}

void forest_record_poll(forest_recorder_t *r, int i, const tank_t *t, uint32_t context,
                        const advisor_llm_capture_t *capture, const advisor_llm_observation_t *reply, goal_t goal) {
    uint64_t ms = (uint64_t)(t->clock * 1000);
    if (reply->request_id) {
        FILE *out = begin(r, MODEL, i, ms, "reply");
        const advisor_core_trace_t *trace = &capture->delivered;
        fprintf(out, ",\"request_id\":%" PRIu64 ",\"uid\":\"%08x\",\"requested_s\":%.12g,\"delivered_s\":%.12g,"
                "\"inference_ms\":%.9g,\"input\":", reply->request_id, reply->uid,
                reply->requested_at, reply->delivered_at, reply->inference_ms);
        string(out, trace->prompt);
        fputs(",\"input_tokens\":", out);
        tokens(out, trace->input_ids, trace->input_count);
        fputs(",\"raw_output\":", out);
        string(out, trace->output_text);
        fputs(",\"output_tokens\":", out);
        tokens(out, trace->output_ids, trace->output_count);
        fprintf(out, ",\"goal\":\"%s\",\"urgency\":%.0f,\"confidence\":%.9g,\"runner_up\":\"%s\"}\n",
                goal_name(goal.id), goal.urgency, goal.confidence, goal_name(goal.runner_up));
        r->delivered++;
    }
    if (capture->dispatched) {
        FILE *out = begin(r, MODEL, i, ms, "dispatch");
        fprintf(out, ",\"request_id\":%" PRIu64 ",\"uid\":\"%08x\",\"context\":%u,\"perceived\":",
                capture->dispatched, t->fish[i].uid, context);
        state(out, &t->fish[i]);
        fputs(",\"encoded\":", out);
        string(out, capture->encoded);
        fputs("}\n", out);
        r->sent++;
    }
}

void forest_record_check(forest_recorder_t *r, int i, uint64_t ms, forest_view_t v,
                         forest_invite_probe_t p, forest_social_event_t e, uint32_t active_id) {
    const char *kind = p.check == CHECK_INVITE ? "invite" : p.check == CHECK_RESPONSE ? "respond" : "exit";
    FILE *out = decision(r, i, ms, v, kind);
    const char *gate = p.blocked ? p.blocked : p.gate == FOREST_SOLO_BLOCK ? "alone" :
                       p.gate == FOREST_MEMORY_BLOCK ? "recent_decline" : "eligible";
    const char *choice;
    if (p.check == CHECK_INVITE) choice = e.kind == FOREST_SOCIAL_INVITE && e.actor == i ? "invite" : "no_offer";
    else if (p.check == CHECK_RESPONSE) choice = e.kind == FOREST_SOCIAL_ACCEPT ? "accept" : "decline";
    else choice = e.kind == FOREST_SOCIAL_INTERRUPTED ? "interrupted" :
                  e.kind == FOREST_SOCIAL_LEAVE && e.actor == i ? "leave" : "stay";
    fprintf(out, ",\"source\":\"social_rule\",\"gate\":\"%s\",\"interaction_id\":%u,"
            "\"selected\":\"%s\",\"sample\":", gate, p.check == CHECK_INVITE ?
            (e.kind && e.actor == i ? e.id : 0) : active_id, choice);
    if (p.sampled)
        fprintf(out, "{\"candidate\":\"%s\",\"probability\":%.9g,\"roll\":%.9g,\"passed\":%s}",
                p.check == CHECK_INVITE ? "invite" : p.check == CHECK_RESPONSE ? "decline" : "leave",
                p.willingness, p.roll, boolean(p.roll < p.willingness));
    else fputs("null", out);
    if (v.peer && p.sampled && p.check == CHECK_INVITE)
        fprintf(out,",\"timing\":{\"before\":%.9g,\"winner_before\":%s}",p.before_timing,boolean(p.would_invite));
    fputs("}\n", out);
}

void forest_record_interest(forest_recorder_t *r, int i, uint64_t now, peer_update_t u, peer_sight_t s) {
    FILE *out = begin(r,INTERESTS,i,now,"interest");
    fprintf(out,",\"topic\":\"%s\",\"cue\":\"%s\",\"start_ms\":%" PRIu64 ",\"held_ms\":%" PRIu64
            ",\"entered\":%s,\"distance\":%.9g,\"x\":%.9g,\"y\":%.9g,\"count\":%u,"
            "\"before\":%.9g,\"after\":%.9g,\"confidence_before\":%.9g,\"confidence\":%.9g}\n",
            peer_topic_name(u.topic),u.cue,u.start,u.duration,boolean(u.entered),s.distance,s.x,s.y,
            u.after.observations,u.before.preference,u.after.preference,u.before.confidence,u.after.confidence);
    r->interests++;
}

void forest_record_observation(forest_recorder_t *r, int i, uint64_t ms, const forest_memory_entry_t *e,
                               const char *stage, forest_cue_t seen, float expectation) {
    FILE *out = begin(r, OBSERVATIONS, i, ms, stage);
    fprintf(out, ",\"cue\":\"%s\",\"peer_expectation\":%.9g,\"memory\":",
            seen == CUE_EATING ? "eat" : seen == CUE_RESTING ? "rest" : "none", expectation);
    memory(out, e);
    fputs("}\n", out);
    r->observations++;
}

static void finish(forest_recorder_t *r, int i, uint64_t ms, const fish_t *f, const char *status, const char *complete) {
    segment_t *a = &r->active[i];
    if (!a->id) return;
    FILE *out = begin(r, OUTCOMES, i, ms, "outcome");
    fprintf(out, ",\"segment_id\":%" PRIu64 ",\"start_ms\":%" PRIu64 ",\"duration_ms\":%" PRIu64
            ",\"action\":\"%s\",\"status\":\"%s\",\"completed\":%s,\"food_consumed\":%d,\"after\":",
            a->id, a->start, ms - a->start, a->action, status, complete, f->eaten - a->eaten);
    state(out, f);
    fputs("}\n", out);
    r->outcomes++;
    // Closing joint play can precede the next decision in this same tick.
    // Preserve which action the observer was executing until the new one starts.
    a->id = 0;
}

void forest_record_event(forest_recorder_t *r, const tank_t *t, forest_social_event_t e,
                         forest_social_record_t record, const char *kind, const char *reason, float distance) {
    // Developer truth belongs to this stream only. Never copy a reason into a memory.
    FILE *out = begin(r, EVENTS, e.actor, e.sim_ms, kind);
    fprintf(out, ",\"interaction_id\":%u,\"target\":\"%s\",\"reason\":\"%s\",\"distance\":%.9g,"
            "\"together_ms\":%" PRIu64 ",\"actor_state\":", e.id, actors[e.target], reason, distance, e.together_ms);
    state(out, &t->fish[e.actor]);
    fputs(",\"effects\":{", out);
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) {
        fprintf(out, "%s\"%s\":{\"remembered\":%s,\"familiarity_delta\":%d}", i ? "," : "", actors[i],
                boolean(record.remembered[i]), record.familiarity_delta[i]);
        const segment_t *a = &r->active[i];
        if (e.kind >= FOREST_SOCIAL_COMPLETED && a->id && a->interaction == e.id && !strcmp(a->action, "play_together"))
            finish(r, i, e.sim_ms, &t->fish[i], kind, boolean(e.kind == FOREST_SOCIAL_COMPLETED));
    }
    fputs("}}\n", out);
    r->events++;
}

void forest_record_space(forest_recorder_t *r, int actor, uint64_t now, const forest_space_t *s,
                         const char *cue, float before, uint32_t reply_event) {
    FILE *out = begin(r, SPACE, actor, now, cue);
    fprintf(out, ",\"exit_event\":%u,\"reply_event\":%u,\"before\":%.9g,\"after\":%.9g,"
            "\"followed_px\":%.9g,\"backstep_px\":%.9g,\"waited\":%s}\n",
            s->event, reply_event, before, forest_space_estimate(s, now), s->followed, s->retreat, boolean(s->waited));
    r->updates++;
}

void forest_record_action(forest_recorder_t *r, int i, uint64_t ms, forest_view_t before,
                          const fish_t *after, forest_action_audit_t a) {
    segment_t *s = &r->active[i];
    forest_decision_input_t x = a.input;
    bool changed = !s->id || strcmp(s->action, a.executed) || strcmp(s->source, a.source) ||
                   s->request != a.action_request;
    // Repeated ticks that merely integrate motion or reuse the same roll are not new decisions.
    if (!changed && !a.hobby_check.event && !x.reply_request && a.food_check.event != FOOD_NEARBY &&
        !strcmp(s->phase, a.phase) && !strcmp(s->reason, a.reason)) return;
    FILE *out = decision(r, i, ms, before, "action");
    if (changed) {
        if (s->id) {
            // Segment end is distinct from task success. For open-ended motion,
            // changing plans cannot by itself establish successful completion.
            bool ate = before.self->eaten > s->eaten;
            bool rested = !strcmp(s->phase, "rest") && before.self->energy >= FOREST_RECOVERED_ENERGY;
            bool failed = !strcmp(a.reason, "target_unavailable") && !strcmp(s->action, a.selected);
            bool interrupted = !strcmp(a.reason, "urgent_hunger") || !strcmp(a.reason, "urgent_fatigue");
            const char *status = ate ? "consumed" : rested ? "rested" : failed ? "unavailable" :
                                 interrupted ? "interrupted_by_need" : "superseded";
            finish(r, i, ms, before.self, status, ate || rested ? "true" : failed ? "false" : "null");
        }
        *s = (segment_t){.id = ++r->segments, .start = ms, .request = a.action_request, .interaction = a.interaction,
                         .action = a.executed, .source = a.source, .eaten = before.self->eaten};
    }
    s->phase = a.phase;
    s->reason = a.reason;
    fprintf(out, ",\"segment_id\":%" PRIu64 ",\"interaction_id\":%u,\"request_id\":%" PRIu64
            ",\"reply_status\":\"%s\",\"model_goal\":\"%s\",\"previous_request\":%" PRIu64
            ",\"priority_goal\":\"%s\",\"together\":%s,\"protect_meal\":%s,\"follow\":",
            s->id, a.interaction, x.reply_request, a.reply_status, x.reply_request ? goal_name(x.reply.id) : "none",
            x.previous_request, goal_name(forest_priority_goal(x.hunger, x.energy, x.food, x.recovering_energy)),
            boolean(x.together), boolean(x.eating));
    if (a.follow.request) {
        fprintf(out, "{\"request_id\":%" PRIu64 ",\"fresh\":%s,\"probability\":%.9g,\"roll\":%.9g,\"deferred\":%s",
                a.follow.request, boolean(a.follow.fresh), a.follow.probability, a.follow.roll, boolean(x.defer_follow));
        if (a.follow.exit_event)
            fprintf(out, ",\"exit_event\":%u,\"base\":%.9g,\"neutral\":%.9g",
                    a.follow.exit_event, a.follow.base, a.follow.neutral);
        fputc('}', out);
    } else fputs("null", out);
    if (a.hobby_check.event) {
        const forest_hobby_t *h = a.hobby_after;
        forest_hobby_check_t c = a.hobby_check;
        fprintf(out, ",\"hobby_check\":{\"event\":\"%s\",\"episode\":%u,\"phase\":\"%s\",\"distance\":%.9g,"
                "\"preference\":%.9g,\"freshness\":%.9g,\"played_s\":%.9g,\"relief\":%.9g",
                c.event, h->episode, forest_hobby_phase(h->phase), c.distance, h->kind == HOBBY_HOP ? h->hop.preference : h->main.preference,
                h->freshness, h->played, h->relief);
        if (h->kind != HOBBY_STUMP)
            fprintf(out, ",\"kind\":\"%s\",\"absorbed\":%s,\"versus_follow\":%s,\"continuing\":%s,\"pond_probability\":%.9g",
                    forest_activity_name(h->kind), boolean(h->absorbed), boolean(c.versus_follow),
                    boolean(c.continuing), c.pond_probability);
        if (c.sampled) fprintf(out, ",\"probability\":%.9g,\"roll\":%.9g", c.probability, c.roll);
        fputc('}', out);
    }
    if (a.food_check.event) {
        forest_food_check_t c = a.food_check;
        fprintf(out, ",\"food_check\":{\"kind\":\"%s\",\"spot\":%d,\"distance\":%.9g,"
                "\"probability\":%.9g,\"roll\":", forest_food_event_name(c.event), c.food, c.distance, c.probability);
        if (c.event < FOOD_MODEL_CHECK) fputs("null", out);
        else fprintf(out, "%.9g", c.roll);
        fputc('}', out);
    }
    fprintf(out, ",\"social_goal\":\"%s\",\"selected\":\"%s\",\"executed\":\"%s\",\"source\":\"%s\","
            "\"reason\":\"%s\",\"action_request\":%" PRIu64 ",\"phase\":\"%s\",\"after_tick\":",
            x.together ? "play_together" : !strcmp(a.executed, "step_back") ? "step_back" : x.alone ? "solitude" : x.defer_follow ? "give_space" : "none",
            a.selected, a.executed, a.source, a.reason, a.action_request, a.phase);
    state(out, after);
    fputs("}\n", out);
}

bool forest_recorder_close(forest_recorder_t *r, const tank_t *t) {
    if (!r) return true;
    uint64_t ms = (uint64_t)(t->clock * 1000);
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) finish(r, i, ms, &t->fish[i], "run_end", "null");
    bool ok = !advisor_core_damaged();
    for (int i = 0; i < FILES; i++) {
        FILE *out = r->out[i];
        if (i == SUMMARY && ok)
            fprintf(out, "{\"run_id\":\"%s\",\"end_ms\":%" PRIu64 ",\"decisions\":%" PRIu64
                    ",\"dispatched\":%" PRIu64 ",\"delivered\":%" PRIu64 ",\"outcomes\":%" PRIu64
                    ",\"interests\":%" PRIu64 ",\"space\":%" PRIu64 ",\"interactions\":%" PRIu64 ",\"observations\":%" PRIu64 "}\n",
                    r->run, ms, r->decisions, r->sent, r->delivered, r->outcomes, r->interests, r->updates, r->events, r->observations);
        if (ferror(out)) ok = false;
        if (fclose(out)) ok = false;
    }
    if (!ok) fputs("Incomplete decision recording. Check storage and model status.\n", stderr);
    free(r);
    return ok;
}

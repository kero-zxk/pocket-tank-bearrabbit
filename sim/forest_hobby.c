#include "forest_hobby.h"
#include "forest_interaction.h"
#include <math.h>

enum { CHECK_MS = 8000, RETRY_MS = 12000, COOLDOWN_MS = 26000, RECOVER_MS = 90000,
       WALK_LIMIT_MS = 6500, RESUME_LIMIT_MS = 12000 };

void forest_hobby_init(forest_hobby_t *h, uint32_t seed) {
    *h = (forest_hobby_t){.kind=HOBBY_STUMP, .main.preference=.70f, .rng=seed};
}

void forest_rabbit_hobby_init(forest_hobby_t *h, uint32_t seed) {
    *h = (forest_hobby_t){.kind=HOBBY_POND, .main.preference=.70f, .hop.preference=.40f, .rng=seed};
}

const char *forest_activity_name(forest_activity_t kind) {
    static const char *const names[] = {"stump", "pond", "hop"};
    return names[kind];
}

const char *forest_hobby_phase(forest_hobby_phase_t phase) {
    static const char *const names[] = {"free", "walking", "playing", "paused"};
    return names[phase];
}

static float duration(forest_activity_t kind) {
    // Rabbit's existing play clip is 680 ms. A solo bout plays it three times.
    return kind == HOBBY_HOP ? 2.04f : kind == HOBBY_POND ? 4.2f : 5.f;
}

float forest_interest_novelty(const forest_interest_t *interest, uint64_t now) {
    if (!interest->experienced) return 1;
    return fminf(1, (float)(now - interest->last_play) / RECOVER_MS);
}

float forest_hobby_novelty(const forest_hobby_t *h, uint64_t now) {
    return forest_interest_novelty(h->kind == HOBBY_HOP ? &h->hop : &h->main, now);
}

float forest_hobby_focus(const forest_hobby_t *h) {
    if (h->phase != HOBBY_PLAY || h->played <= 0) return 0;
    if (h->kind == HOBBY_STUMP)
        return h->main.preference * h->freshness * (.65f - .35f * h->played / duration(h->kind));
    // Interest changes a response only once the activity is actually under way.
    float remaining = 1 - h->played / duration(h->kind);
    return (h->absorbed ? .52f : .12f) * h->freshness * (.55f + .45f * remaining);
}

static void settle(forest_hobby_t *h, uint64_t now, bool complete, forest_hobby_check_t *c) {
    c->event = complete ? "completed" : "interrupted";
    forest_interest_t *taste = h->kind == HOBBY_HOP ? &h->hop : &h->main;
    if (h->played >= 1) {
        // Normalize the shorter hop bout separately. Preserve the owner's main preference.
        float target = h->kind == HOBBY_HOP ? .25f + .25f * fminf(1, h->relief / 2) :
                                             .55f + .30f * fminf(1, h->relief / 4);
        taste->preference += .10f * (target - taste->preference);
    }
    if (h->played > 0) {
        taste->last_play = now;
        taste->experienced = true;
    }
    h->phase = HOBBY_FREE;
    h->next_check = now + (h->played > 0 ? COOLDOWN_MS : RETRY_MS);
}

static bool draw(forest_hobby_t *h, forest_hobby_check_t *c, float p) {
    h->rng = h->rng * 1664525u + 1013904223u;
    c->roll = (h->rng >> 8) / 16777216.f;
    c->probability = p;
    c->sampled = true;
    return c->roll < p;
}

static bool start(forest_hobby_t *h, uint64_t now, float bored, forest_decision_input_t x,
                  forest_plan_t plan, forest_hobby_check_t *c) {
    float distance = c->distance;
    if (now < h->next_check || x.hunger >= 6.5f) return false;
    if (h->kind == HOBBY_STUMP) {
        if (bored < 3.5f || x.energy < 4.2f || distance > 175) return false;
        float appeal = h->main.preference * (.35f + .065f*bored) * forest_hobby_novelty(h, now);
        appeal += (plan.goal.id == GOAL_INSPECT_REEF ? .16f : 0) + (x.alone ? .08f : 0);
        appeal -= distance / 1000 + .04f * fmaxf(0, 6-x.energy);
        draw(h,c,fmaxf(.03f, fminf(.90f, appeal)));
    } else {
        if (bored < 2.5f || x.energy < 3.9f) return false;
        bool follow = plan.goal.id == GOAL_FOLLOW_FRIEND;
        if (follow && plan.reason != FOREST_REASON_REPLY) return false;
        // One draw partitions pond, hop and keeping the plan. The pond has no distance
        // advantage when far away, and an in-place hop needs spare energy.
        float factor = (.35f + .055f*bored + (x.alone ? .12f : 0)) * (follow ? .65f : 1);
        float pond = distance > 175 ? 0 : h->main.preference * forest_interest_novelty(&h->main, now) *
            (factor + (plan.goal.id == GOAL_VISIT_BUBBLES ? .15f : 0)) * (1-distance/400);
        float hop = x.energy < 4.6f ? 0 : h->hop.preference * forest_interest_novelty(&h->hop, now) * factor * .55f;
        if (pond + hop <= 0) return false;
        c->versus_follow = follow;
        c->pond_probability = pond;
        if (draw(h,c,fminf(.95f,pond+hop))) {
            h->kind = c->roll < pond ? HOBBY_POND : HOBBY_HOP;
            h->absorbed = bored >= 4 && forest_hobby_novelty(h, now) >= .75f;
        }
    }
    h->next_check = now + CHECK_MS;
    if (c->roll >= c->probability) {
        c->event = "passed_by";
        return false;
    }
    h->episode++;
    h->freshness = forest_hobby_novelty(h, now);
    h->played = h->relief = 0;
    h->deadline = now + WALK_LIMIT_MS;
    h->phase = HOBBY_WALK;
    c->event = "started";
    return true;
}

forest_plan_t forest_hobby_choose(forest_hobby_t *h, uint64_t now, float distance, float bored,
                                  bool occupied, forest_decision_input_t x, forest_plan_t plan,
                                  forest_hobby_check_t *c) {
    *c = (forest_hobby_check_t){.distance=distance};
    if (plan.motion == FOREST_PLAY_TOGETHER) {
        if (h->phase == HOBBY_PLAY || h->phase == HOBBY_WALK) {
            h->phase = HOBBY_PAUSED;
            h->deadline = now + RESUME_LIMIT_MS;
            c->event = "paused";
        }
        return plan;
    }
    bool follow = plan.goal.id == GOAL_FOLLOW_FRIEND;
    bool blocked = x.together || x.eating || x.resting || x.step_back ||
                   forest_priority_goal(x.hunger,x.energy,x.food,x.recovering_energy) != GOAL_COUNT ||
                   plan.goal.id == GOAL_SEEK_FOOD || plan.goal.id == GOAL_REST ||
                   (follow && h->kind == HOBBY_STUMP) || plan.reason == FOREST_REASON_EXPERIENCE ||
                   plan.source == FOREST_SOURCE_FOOD_RULE;
    bool resuming = h->phase == HOBBY_PAUSED;
    if (h->phase == HOBBY_FREE) {
        if (blocked || occupied || !start(h, now, bored, x, plan, c)) return plan;
    } else {
        // A retained model goal must never redraw on each frame. Only an eligible
        // new follow proposal competes, after personal space and bodily needs.
        if (h->phase != HOBBY_PLAY && now >= h->deadline) blocked = true;
        if (!blocked && follow && plan.reason == FOREST_REASON_REPLY) {
            c->versus_follow = c->continuing = true;
            float keep = h->phase == HOBBY_PLAY ? .25f + forest_hobby_focus(h) :
                         h->absorbed ? .50f : .18f;
            blocked = !draw(h,c,keep);
            c->event = "kept_activity";
        }
        if (blocked) {
            settle(h, now, false, c);
            return plan;
        }
        if (h->phase == HOBBY_PAUSED) {
            h->phase = HOBBY_WALK;
            h->deadline = now + WALK_LIMIT_MS;
            c->event = "resumed";
        }
    }
    if (distance <= 1 || h->kind == HOBBY_HOP) {
        if (h->phase == HOBBY_WALK) {
            if (!c->event || (c->continuing && !resuming)) c->event = "arrived";
            h->phase = HOBBY_PLAY;
        }
    }
    bool walking = h->phase == HOBBY_WALK;
    forest_plan_t chosen = {.goal={.id=GOAL_COUNT,.urgency=4}, .source=FOREST_SOURCE_HOBBY};
    if (h->kind == HOBBY_HOP) {
        chosen.motion = FOREST_HOP;
        chosen.reason = FOREST_REASON_HOP;
    } else if (h->kind == HOBBY_POND) {
        chosen.motion = walking ? FOREST_POND_WALK : FOREST_POND_WATCH;
        chosen.reason = FOREST_REASON_POND;
    } else {
        chosen.motion = walking ? FOREST_STUMP_WALK : FOREST_STUMP_PLAY;
        chosen.reason = FOREST_REASON_STUMP;
    }
    return chosen;
}

void forest_hobby_play(forest_hobby_t *h, uint64_t now, float dt, float *bored, forest_hobby_check_t *c) {
    if (h->phase != HOBBY_PLAY) return;
    float play_seconds = duration(h->kind);
    float seconds = fminf(dt, play_seconds - h->played);
    float relief = fminf(*bored, seconds * (.45f + .95f * h->freshness));
    *bored -= relief;
    h->relief += relief;
    h->played += seconds;
    if (h->played >= play_seconds - .0001f) settle(h, now, true, c);
}

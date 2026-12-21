/* Minimal land world. tank_t provides the original v4 perception fields.
 * The sprite anchor follows the same foot position used for movement. */
#include "forest.h"
#include "forest_attribution.h"
#include "forest_decision.h"
#include "forest_interaction.h"
#include "forest_panel.h"
#include "forest_recorder.h"
#include "forest_sprites.h"
#include "advisor_llm_sim.h"
#include "advisor_core.h"
#include "render.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FOOD_COUNT = 3, LAND_MARGIN = 24, LAND_TOP = 54 };
_Static_assert((int)ACTOR_COUNT == (int)FOREST_SOCIAL_ACTORS, "Social state covers both forest actors");

typedef struct { float x, y; } point_t;
typedef struct {
    forest_diet_t diet;
    float foot_radius;
    float eat_left;
    float distance;
    unsigned replies;
    phase_t phase;
    bool joint_play, solo_jump;
    bool refresh_model, was_alone, recovering_energy, traced;
    uint32_t context, personal_context, recovery_id;
    uint64_t personal_request, meal_request, deferred_request;
    goal_id_t need, last_goal;
    forest_source_t last_source;
    forest_motion_t last_motion;
    phase_t last_phase;
} land_actor_t;

typedef struct {
    tank_t senses;
    land_actor_t actors[ACTOR_COUNT];
    point_t rest[ACTOR_COUNT];
    forest_relationships_t relationships;
    forest_memory_t memories[ACTOR_COUNT];
    forest_interaction_t interaction;
    forest_attribution_t attribution[ACTOR_COUNT];
    peer_interest_t peer[ACTOR_COUNT];
    peer_mode_t peer_mode;
    forest_panel_t *panel;
    forest_recorder_t *recorder;
    forest_diet_mode_t diet;
    bool social, learn_space, enable_hobby[ACTOR_COUNT];
    forest_hobby_t hobby[ACTOR_COUNT];
    forest_space_t space[ACTOR_COUNT];
    forest_boundary_t boundary[ACTOR_COUNT];
} forest_t;

typedef struct {
    int bold[ACTOR_COUNT], social[ACTOR_COUNT], seconds;
    forest_relationship_axes_t opening[ACTOR_COUNT];
    bool headless, enable_social, observe_life, no_space, no_hobby, no_rabbit_hobby;
    forest_diet_mode_t diet;
    peer_mode_t peer_mode;
    int life_seed;
    const char *record_dir;
} options_t;

static const char *const species[ACTOR_COUNT] = {"Bear", "Rabbit"};
static const char *const phases[] = {"idle", "walk", "rest", "eat", "play"};

static float clamp(float value, float min, float max) {
    return fminf(max, fmaxf(min, value));
}

static point_t land_bounds(point_t point, float radius) {
    return (point_t){
        clamp(point.x, LAND_MARGIN + radius, TANK_W - LAND_MARGIN - radius),
        clamp(point.y, LAND_TOP + radius, TANK_BOT - LAND_MARGIN - radius),
    };
}

static bool read_number(const char *text, int min, int max, int *result) {
    char *end;
    long value = strtol(text, &end, 10);
    if (end == text || *end || value < min || value > max) return false;
    *result = (int)value;
    return true;
}

static bool read_options(options_t *options, int argc, char **argv) {
    for (int a = 1; a < argc; a++) {
        const char *arg = argv[a];
        int *setting = NULL, max = 9, min = 0, axis_value;
        forest_relationship_axis_t *axis = NULL;
        if (!strcmp(arg, "--forest")) continue;
        if (!strcmp(arg, "--record-decisions") && a + 1 < argc && !options->record_dir) {
            options->record_dir = argv[++a];
            continue;
        }
        if (!strcmp(arg, "--diet") && a + 1 < argc) {
            const char *value = argv[++a];
            int mode = DIET_LEGACY;
            while (mode <= DIET_PREFERENCES && strcmp(value, forest_diet_name(mode))) mode++;
            if (mode > DIET_PREFERENCES) {
                fputs("Use --diet legacy|metabolism|normal|preferences.\n", stderr);
                return false;
            }
            options->diet = (forest_diet_mode_t)mode;
            continue;
        }
        if (!strcmp(arg, "--peer-interest") && a+1 < argc) {
            const char *value = argv[++a];
            if (!strcmp(value,"off")) options->peer_mode = PEER_OFF;
            else if (!strcmp(value,"watch")) options->peer_mode = PEER_WATCH;
            else if (!strcmp(value,"active")) options->peer_mode = PEER_ACTIVE;
            else { fputs("Use --peer-interest off|watch|active.\n",stderr); return false; }
            continue;
        }
        if (!strcmp(arg, "--no-rabbit-hobby")) { options->no_rabbit_hobby = true; continue; }
        if (!strcmp(arg, "--no-hobby")) { options->no_hobby = true; continue; }
        if (!strcmp(arg, "--no-space-learning")) { options->no_space = true; continue; }
        if (!strcmp(arg, "--observe-life")) { options->observe_life = true; continue; }
        if (!strcmp(arg, "--headless")) { options->headless = true; continue; }
        if (!strcmp(arg, "--social")) { options->enable_social = true; continue; }
        if (!strcmp(arg, "--narrate")) { advisor_llm_narrate = true; continue; }
        if (!strcmp(arg, "--debug-decisions")) { advisor_llm_trace_decisions = true; continue; }
        if (!strcmp(arg, "--greedy")) { advisor_core_sample = false; continue; }
        if (!strcmp(arg, "--bear-bold")) setting = &options->bold[BEAR];
        else if (!strcmp(arg, "--bear-social")) setting = &options->social[BEAR];
        else if (!strcmp(arg, "--rabbit-bold")) setting = &options->bold[RABBIT];
        else if (!strcmp(arg, "--rabbit-social")) setting = &options->social[RABBIT];
        else if (!strcmp(arg, "--bear-familiarity")) axis = &options->opening[BEAR].familiarity;
        else if (!strcmp(arg, "--bear-peer-trust")) axis = &options->opening[BEAR].trust;
        else if (!strcmp(arg, "--rabbit-familiarity")) axis = &options->opening[RABBIT].familiarity;
        else if (!strcmp(arg, "--rabbit-peer-trust")) axis = &options->opening[RABBIT].trust;
        else if (!strcmp(arg, "--life-seed")) { setting = &options->life_seed; min = 1; max = 1000000; }
        else if (!strcmp(arg, "--seconds")) { setting = &options->seconds; min = 1; max = 3600; }
        if (axis) { setting = &axis_value; min = axis->min; max = axis->max; }
        if (!setting || a + 1 == argc || !read_number(argv[++a], min, max, setting)) {
            fprintf(stderr, "Pocket Forest: invalid option or value for %s\n", arg);
            return false;
        }
        if (axis) { axis->value = (int16_t)axis_value; axis->known = true; }
    }
    if ((options->life_seed && !options->observe_life) ||
        (options->observe_life && (!options->headless || !options->record_dir || !options->enable_social))) {
        fputs("Use --observe-life [--life-seed N] with --headless --social --seconds N --record-decisions DIR.\n", stderr);
        return false;
    }
    if (options->record_dir && !options->enable_social) {
        fputs("Use --record-decisions DIR with --forest --social or --forest --trial ARM SEED.\n", stderr);
        return false;
    }
    if (options->headless && !options->seconds) {
        fputs("Pocket Forest: --headless requires --seconds 1..3600\n", stderr);
        return false;
    }
    return true;
}

static bool forest_init(forest_t *forest, const options_t *options) {
    tank_t *t = &forest->senses;
    t->rng = 4321;
    t->n_fish = ACTOR_COUNT;
    t->reef_x = TANK_W * .30f; t->reef_y = TANK_BOT * .37f;
    t->bubble_x = TANK_W * .73f; t->bubble_y = TANK_BOT * .40f;
    forest->rest[BEAR] = (point_t){TANK_W * .25f, TANK_BOT * .73f};
    forest->rest[RABBIT] = (point_t){TANK_W * .75f, TANK_BOT * .73f};
    t->food[0] = (food_t){.x = TANK_W * .43f, .y = TANK_BOT * .33f, .alive = true};
    t->food[1] = (food_t){.x = TANK_W * .57f, .y = TANK_BOT * .68f, .alive = true};
    t->food[2] = (food_t){.x = TANK_W * .51f, .y = TANK_BOT * .54f, .alive = true};

    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &t->fish[i];
        tank_set_name(t, i, species[i]);
        f->x = TANK_W * (i == BEAR ? .29f : .70f);
        f->y = TANK_BOT * .57f;
        f->heading = i == BEAR ? 0 : 3.14159265f;
        f->bold = f->bold0 = options->bold[i] / 9.0f;
        f->sociable = f->sociable0 = options->social[i] / 9.0f;
        f->stage = STAGE_ADULT;
        f->hunger = 5.5f;
        f->energy = 7;
        f->curiosity = 6;
        f->trust = 5;
        f->parent_a = f->parent_b = -1;
        f->goal = (goal_t){GOAL_EXPLORE, 3, 1, GOAL_COUNT};
        f->goal_prev = GOAL_COUNT;
        f->ask_age = ADVISOR_IDLE_CEILING + 1;
        f->zone_last = -1;
        for (int z = 0; z < 6; z++) f->zone_seen[z] = -(float)((z * 17 + i * 23) % 6);
        forest->actors[i].foot_radius = 11;
        forest->actors[i].need = GOAL_COUNT;
    }
    tank_ensure_ids(t);
    for (int i = 0; i < ACTOR_COUNT; i++) forest_memory_init(&forest->memories[i], t->fish[i].uid);
    forest->social = options->enable_social;
    if (forest->social) forest_interaction_init(&forest->interaction, t->rng);
    return forest_relationships_init(&forest->relationships, t->fish[BEAR].uid, t->fish[RABBIT].uid, options->opening);
}

static void trace_opening_relationship(const forest_t *forest, int actor) {
    int peer = actor == BEAR ? RABBIT : BEAR;
    uint32_t from = forest->senses.fish[actor].uid, to = forest->senses.fish[peer].uid;
    const forest_relationship_t *relationship = forest_relationship_get(&forest->relationships, from, to);
    char familiarity[8] = "unset", trust[8] = "unset";
    if (relationship->axes.familiarity.known)
        snprintf(familiarity, sizeof familiarity, "%d", relationship->axes.familiarity.value);
    if (relationship->axes.trust.known)
        snprintf(trust, sizeof trust, "%d", relationship->axes.trust.value);
    printf("forest-relationship from=%s to=%s from_uid=%08" PRIx32 " to_uid=%08" PRIx32
           " familiarity=%s peer_trust=%s\n", species[actor], species[peer], from, to, familiarity, trust);
}

static void trace_memory(const forest_t *forest, int actor, const char *stage) {
    const forest_memory_t *memory = &forest->memories[actor];
    printf("forest-memory stage=%s species=%s uid=%08" PRIx32 " count=%zu capacity=%d\n",
           stage, species[actor], memory->owner_uid, forest_memory_count(memory), FOREST_MEMORY_CAPACITY);
}

static float partner_distance(const forest_t *forest) {
    const fish_t *bear = &forest->senses.fish[BEAR], *rabbit = &forest->senses.fish[RABBIT];
    return tank_dist(bear->x, bear->y, rabbit->x, rabbit->y);
}

static forest_view_t private_view(const forest_t *forest, int i, bool alone,
                                  char perception[ADVISOR_PROMPT_BYTES]) {
    const tank_t *t = &forest->senses;
    advisor_core_encode(t, i, perception, ADVISOR_PROMPT_BYTES);
    return (forest_view_t){
        .self = &t->fish[i], .memory = &forest->memories[i],
        .outgoing = forest_relationship_get(&forest->relationships, t->fish[i].uid, t->fish[1-i].uid),
        .phase = phases[forest->actors[i].phase], .perception = perception, .alone = alone,
        .recovering = forest->actors[i].recovering_energy,
        .playing = forest->actors[i].joint_play,
        .peer = forest->peer_mode ? &forest->peer[i] : NULL,
        .has_hobby = forest->enable_hobby[i],
        .hobby = forest->hobby[i],
        .diet = forest->diet >= DIET_NORMAL ? &forest->actors[i].diet : NULL,
        .space = forest->learn_space ? &forest->space[i] : NULL,
    };
}

static void trace_attribution(const forest_t *forest, int i, uint64_t now_ms, const char *stage,
                              forest_cue_t seen) {
    if (!advisor_llm_trace_decisions && !forest->recorder) return;
    const forest_memory_t *m = &forest->memories[i];
    const forest_memory_entry_t *e = forest_memory_recent(m, 0);
    if (!e) return;
    if (forest->recorder)
        forest_record_observation(forest->recorder, i, now_ms, e, stage, seen,
                                  forest_peer_expectation(m, forest->memories[1-i].owner_uid, now_ms));
    if (!advisor_llm_trace_decisions) return;
    forest_belief_t b = forest_attribution_belief(e);
    if (b.interest)
        printf("forest-interpretation actor=%s event=%u topic=%s weight=%u\n",species[i],e->event_id,
               peer_topic_name((e->seen_cues >> 4)&3),b.interest);
    printf("forest-attribution actor=%s id=%u sim_ms=%" PRIu64 " stage=%s cue=%s seen=%u"
           " unknown=%u hunger=%u fatigue=%u social=%u guess=%s expectation=%.6f\n",
           species[i], e->event_id, now_ms, stage, seen == CUE_EATING ? "eat" : seen == CUE_RESTING ? "rest" : "none",
           e->seen_cues, b.unknown, b.hunger, b.fatigue, b.social, forest_attribution_name(forest_attribution_guess(b)),
           forest_peer_expectation(m, forest->memories[1-i].owner_uid, now_ms));
}

// Read the two completed actions together. Never feed a model intention or private cause to the observer.
static void observe_peer_actions(forest_t *forest, uint64_t now_ms) {
    for (int i = 0; i < ACTOR_COUNT; i++) {
        forest_attribution_t *w = &forest->attribution[i];
        phase_t phase = forest->actors[1-i].phase;
        if (forest->peer_mode) {
            const tank_t *t = &forest->senses;
            const fish_t *me = &t->fish[i], *other = &t->fish[1-i];
            float d = partner_distance(forest);
            peer_sight_t sight = {0};
            if (forest->actors[i].phase != RESTING && d <= FOREST_OBSERVATION_PX)
                sight = (peer_sight_t){
                    .visible=true, .joint=forest->actors[i].joint_play, .idle=phase==IDLE,
                    .play=phase==PLAYING, .walking=phase==WALK, .distance=d,
                    .x=other->x, .y=other->y, .self_x=me->x, .self_y=me->y,
                    .pond=hypotf(other->x-t->bubble_x,other->y-t->bubble_y),
                    .stump=hypotf(other->x-t->reef_x,other->y-t->reef_y),
                };
            peer_update_t u = peer_observe(&forest->peer[i],now_ms,sight);
            if (u.topic && forest->panel) {
                forest->panel->last_interest = u;
                forest->panel->observer = i;
            }
            if (u.topic && forest->recorder) forest_record_interest(forest->recorder,i,now_ms,u,sight);
            if (u.topic && advisor_llm_trace_decisions)
                printf("forest-peer sim_ms=%" PRIu64 " actor=%s topic=%s cue=%s estimate=%.4f->%.4f confidence=%.4f\n",
                       now_ms,species[i],peer_topic_name(u.topic),u.cue,u.before.preference,u.after.preference,u.after.confidence);
        }
        if (!w->event_id) continue;
        forest_cue_t action = phase == EATING ? CUE_EATING : phase == RESTING ? CUE_RESTING : CUE_NONE;
        forest_cue_t seen = forest_visible_cue(forest->actors[i].phase != RESTING, partner_distance(forest), action);
        if (forest_attribution_observe(w, &forest->memories[i], now_ms, seen))
            trace_attribution(forest, i, now_ms, "revise", seen);
        else if (!w->event_id)
            trace_attribution(forest, i, now_ms, "expired", CUE_NONE);
        if (forest->peer_mode == PEER_ACTIVE && w->event_id) {
            peer_topic_t topic;
            float match = peer_match(&forest->peer[i],now_ms,&topic);
            // The activity must overlap the event or follow it almost immediately.
            const forest_memory_entry_t *fact = forest_memory_recent(&forest->memories[i],0);
            if (fact && forest->peer[i].start <= fact->sim_ms+500 &&
                forest_attribution_interest(w,&forest->memories[i],now_ms,topic,match))
                trace_attribution(forest,i,now_ms,"interest_match",CUE_NONE);
        }
    }
}

static void record_space(forest_t *forest, int i, uint64_t now, forest_space_cue_t cue,
                         float before, uint32_t reply_event) {
    if (!cue) return;
    const char *const names[] = {"none", "visible_step_back", "invited_after_follow", "invited_later"};
    const forest_space_t *s = &forest->space[i];
    if (forest->recorder)
        forest_record_space(forest->recorder, i, now, s, names[cue], before, reply_event);
    if (advisor_llm_trace_decisions)
        printf("forest-space sim_ms=%" PRIu64 " actor=%s exit=%u cue=%s before=%.3f after=%.3f"
               " follow_px=%.2f backstep_px=%.2f invitation=%u\n", now, species[i], s->event, names[cue],
               before, forest_space_estimate(s, now), s->followed, s->retreat, reply_event);
}

static void space_event(forest_t *forest, forest_social_event_t e) {
    if (e.kind == FOREST_SOCIAL_LEAVE) {
        if (e.observers & (1u << e.target))
            forest_space_begin(&forest->space[e.target], e.id, e.sim_ms);
        // Only the leaver knows their own intention. No private reason enters the observer.
        if (e.reason == FOREST_SOCIAL_WANTS_ALONE)
            forest_boundary_begin(&forest->boundary[e.actor], e.sim_ms);
    } else if (e.kind == FOREST_SOCIAL_ACCEPT || e.kind == FOREST_SOCIAL_DECLINE) {
        // The responder has actually perceived the invitation. Timeouts cannot count.
        for (int i = 0; i < ACTOR_COUNT; ++i) {
            forest_space_t *s = &forest->space[i];
            float before = forest_space_estimate(s, e.sim_ms);
            forest_space_cue_t cue = forest_space_return(s, e.sim_ms, e.actor == i);
            record_space(forest, i, e.sim_ms, cue, before, e.id);
        }
    } else if (e.kind == FOREST_SOCIAL_UNANSWERED) {
        forest_space_return(&forest->space[e.actor], e.sim_ms, false);
    }
}

static void apply_social_event(forest_t *forest, forest_social_event_t event, float distance) {
    if (!event.kind) return;
    if (event.kind == FOREST_SOCIAL_ACCEPT) {
        // A new mutual activity ends the previous interpretation window.
        for (int i = 0; i < ACTOR_COUNT; i++) {
            if (forest->attribution[i].event_id) trace_attribution(forest, i, event.sim_ms, "closed", CUE_NONE);
            forest->attribution[i] = (forest_attribution_t){0};
        }
    }
    forest_social_record_t record = forest_interaction_record(event, forest->memories, &forest->relationships);
    for (int i = 0; i < ACTOR_COUNT; i++)
        if (record.remembered[i] && forest_attribution_begin(&forest->attribution[i], &forest->memories[i]))
            trace_attribution(forest, i, event.sim_ms, "begin", CUE_NONE);

    static const char *const events[] = {
        "none", "invite", "accept", "decline", "unanswered", "stay_completed", "leave", "stay_interrupted",
    };
    static const char *const reasons[] = {
        "none", "hunger", "tired", "wants_alone", "occupied", "timeout", "separated", "not_executed", "stump_play",
    };
    const char *reason = reasons[event.reason];
    if (event.reason == FOREST_SOCIAL_HOBBY && event.actor == RABBIT)
        reason = forest->hobby[RABBIT].kind == HOBBY_POND ? "pond_watch" : "solo_hop";
    if (forest->recorder) {
        forest_record_event(forest->recorder, &forest->senses, event, record, events[event.kind], reason, distance);
        for (int i = 0; i < ACTOR_COUNT; i++)
            if (record.remembered[i] && !forest_memory_recent(&forest->memories[i], 0)->prior_social)
                forest_record_observation(forest->recorder, i, event.sim_ms, forest_memory_recent(&forest->memories[i], 0),
                                          "memory", CUE_NONE, forest_peer_expectation(&forest->memories[i],
                                          forest->memories[1-i].owner_uid, event.sim_ms));
    }
    if (forest->learn_space) space_event(forest, event);
    if (forest->panel)
        forest_panel_record_event(forest->panel, (forest_panel_event_t){event, record, events[event.kind], reason});
    if (advisor_llm_trace_decisions) {
        for (int i = 0; i < ACTOR_COUNT; i++) {
            if (!record.remembered[i]) continue;
            printf("forest-experience sim_ms=%" PRIu64 " actor=%s id=%u peer_left=%d expectation=%.6f\n",
                   event.sim_ms, species[i], event.id, forest_memory_recent(&forest->memories[i], 0)->peer_left,
                   forest_peer_expectation(&forest->memories[i], forest->memories[1-i].owner_uid, event.sim_ms));
        }
    }
    if (!advisor_llm_trace_decisions && !advisor_llm_narrate) return;
    const fish_t *actor = &forest->senses.fish[event.actor];
    printf("forest-social id=%" PRIu32 " sim_ms=%" PRIu64 " source=social_rule event=%s actor=%s target=%s"
           " reason=%s distance=%.2f together_ms=%" PRIu64 " actor_hunger=%.3f actor_energy=%.3f"
           " bear_remembered=%d rabbit_remembered=%d bear_familiarity_delta=%" PRId32 " rabbit_familiarity_delta=%" PRId32 "\n",
           event.id, event.sim_ms, events[event.kind], species[event.actor], species[event.target],
           reason, distance, event.together_ms, actor->hunger, actor->energy,
           record.remembered[BEAR], record.remembered[RABBIT], record.familiarity_delta[BEAR], record.familiarity_delta[RABBIT]);
}

static int band(float value) { return value < 3.5f ? 0 : value < 7 ? 1 : 2; }

static void adopt_goal(fish_t *f, goal_t next) {
    if (next.id != f->goal.id) {
        if (next.id != f->goal_prev) f->bored = fmaxf(0, f->bored - BORED_NEW_GOAL);
        f->goal_prev = f->goal.id;
        f->goal_age = 0;
        f->explore_set = false;
    }
    f->goal = next;
}

static point_t explore_target(fish_t *f, float clock, bool play) {
    if (!f->explore_set || tank_dist(f->x, f->y, f->explore_x, f->explore_y) < 2) {
        int oldest = 0;
        for (int zone = 1; zone < 6; zone++)
            if (f->zone_seen[zone] < f->zone_seen[oldest]) oldest = zone;
        f->zone_seen[oldest] = clock;
        f->explore_x = (oldest % 3 + .5f) * TANK_W / 3;
        f->explore_y = (oldest / 3 + .5f) * TANK_BOT / 2;
        if (play) f->explore_x = (f->explore_x + f->x) * .5f;
        f->explore_set = true;
    }
    return (point_t){f->explore_x, f->explore_y};
}

static point_t action_target(forest_t *forest, int i, goal_id_t goal, int food, int friend_idx) {
    tank_t *t = &forest->senses;
    fish_t *f = &t->fish[i];
    float gap = forest->actors[i].foot_radius;
    float side = i == BEAR ? -1 : 1;
    switch (goal) {
    case GOAL_SEEK_FOOD: return (point_t){t->food[food].x, t->food[food].y};
    case GOAL_FOLLOW_FRIEND: {
        const fish_t *other = &t->fish[friend_idx];
        gap += forest->actors[friend_idx].foot_radius + 12;
        float dx = f->x - other->x, dy = f->y - other->y;
        float d = hypotf(dx, dy);
        if (d < .01f) return (point_t){other->x + side * gap, other->y};
        if (d <= gap) return (point_t){f->x, f->y};
        return (point_t){other->x + dx * gap / d, other->y + dy * gap / d};
    }
    case GOAL_INSPECT_REEF: return (point_t){t->reef_x + side * (gap + 4), t->reef_y};
    case GOAL_VISIT_BUBBLES: return (point_t){t->bubble_x + side * (gap + 4), t->bubble_y};
    case GOAL_REST: return forest->rest[i];
    case GOAL_DART_PLAY: case GOAL_EXPLORE: return explore_target(f, t->clock, goal == GOAL_DART_PLAY);
    default: return (point_t){f->x, f->y};
    }
}

// Keep Bear's feet beside the existing stump sprite, separate from inspect_reef.
static point_t stump_target(const tank_t *t) {
    return (point_t){t->reef_x - 40, t->reef_y + 5};
}

static point_t pond_target(const tank_t *t) {
    return land_bounds((point_t){t->bubble_x + 38, t->bubble_y + 12}, 11);
}

static goal_t step_action(forest_t *forest, int i, float dt, goal_t action, forest_motion_t motion) {
    tank_t *t = &forest->senses;
    fish_t *f = &t->fish[i];
    land_actor_t *actor = &forest->actors[i];
    int food = tank_nearest_food(t, f, NULL), friend_idx = tank_nearest_friend(t, i, NULL);
    bool solo_walk = motion == FOREST_WALK_ALONE || motion == FOREST_STEP_BACK;
    actor->phase = IDLE;
    actor->joint_play = false;
    actor->solo_jump = false;
    f->speed = f->target_speed = 0;

    if (actor->eat_left > 0) {
        actor->eat_left -= dt;
        actor->phase = EATING;
        action.id = GOAL_SEEK_FOOD;
    } else if (motion == FOREST_PLAY_TOGETHER) {
        actor->phase = PLAYING;
        actor->joint_play = true;
        action.id = GOAL_COUNT;
    } else if (motion == FOREST_POND_WATCH) {
        actor->phase = IDLE;
    } else if (motion == FOREST_STUMP_PLAY || motion == FOREST_HOP) {
        actor->phase = PLAYING;
        actor->solo_jump = true;
    } else if (motion == FOREST_STUMP_WALK || motion == FOREST_POND_WALK || solo_walk || forest_goal_executable(action.id, food >= 0, friend_idx >= 0)) {
        const forest_boundary_t *b = &forest->boundary[i];
        point_t target = motion == FOREST_POND_WALK ? pond_target(t) :
                         motion == FOREST_STUMP_WALK ? stump_target(t) :
                         motion == FOREST_STEP_BACK ? (point_t){f->x + 16*b->dx, f->y + 16*b->dy} :
                         solo_walk ? explore_target(f, t->clock, false) : action_target(forest, i, action.id, food, friend_idx);
        target = land_bounds(target, actor->foot_radius);
        if (solo_walk) action.id = GOAL_COUNT;
        float dx = target.x - f->x, dy = target.y - f->y, d = hypotf(dx, dy);
        const bool playing = action.id == GOAL_DART_PLAY;
        if (d > .25f) {
            f->heading = atan2f(dy, dx);
            float urgency = solo_walk ? f->goal.urgency : action.urgency;
            f->target_speed = (playing ? 62.0f : 34.0f) * (.8f + urgency * .05f);
            float step = fminf(d, f->target_speed * dt);
            f->x += dx * step / d;
            f->y += dy * step / d;
            f->speed = step / dt;
            actor->distance += step;
            actor->phase = playing ? PLAYING : WALK;
        }

        if (action.id == GOAL_SEEK_FOOD &&
            tank_dist(f->x, f->y, t->food[food].x, t->food[food].y) <= actor->foot_radius + 4) {
            t->food[food].alive = false;
            t->food[food].age = 0;
            f->eaten++;
            f->hunger = fmaxf(0, f->hunger - 4.3f);
            f->energy = fminf(10, f->energy + 1);
            actor->eat_left = .8f;
            actor->phase = EATING;
        }
        if (action.id == GOAL_REST && d <= .25f) actor->phase = RESTING;
    } else {
        action.id = GOAL_COUNT;
    }

    f->hunger = clamp(f->hunger + dt * forest_metabolism(forest->diet, f->bold), 0, 10);
    f->energy = clamp(f->energy + dt * (actor->phase == RESTING ? .30f : -.012f - f->speed / 4000), 0, 10);
    f->curiosity = clamp(f->curiosity + dt * (action.id == GOAL_EXPLORE || solo_walk ? .08f : -.025f), 0, 10);
    f->stress = fmaxf(0, f->stress - dt * (actor->phase == RESTING ? .48f : .18f));
    f->bored = clamp(f->bored + dt * (actor->phase == EATING ? -BORED_RELIEF_PER_S : BORED_PER_S), 0, 10);
    int zone = (int)(f->x * 3 / TANK_W) + 3 * (int)(f->y * 2 / TANK_BOT);
    if (zone != f->zone_last && t->clock - f->zone_seen[zone] > BORED_ZONE_STALE_S)
        f->bored = fmaxf(0, f->bored - BORED_NEW_ZONE);
    f->zone_last = zone;
    f->zone_seen[zone] = t->clock;
    return action;
}

static const char *goal_name(goal_id_t id) {
    return (unsigned)id < GOAL_COUNT ? GOAL_NAMES[id] : "none";
}

static bool poll_model(forest_t *forest, int i, float dt, goal_t *goal, advisor_llm_reply_t *reply) {
    tank_t *t = &forest->senses;
    fish_t *f = &t->fish[i];
    land_actor_t *actor = &forest->actors[i];
    f->goal_age += dt;
    f->ask_age += dt;
    float distance;
    int food = tank_nearest_food(t, f, &distance);
    int friend_idx = tank_nearest_friend(t, i, NULL);
    unsigned food_band = food < 0 || band(f->hunger) == 0 ? 0 : distance < 70 ? 2 : 1;
    unsigned signature = (unsigned)band(f->hunger) | (unsigned)band(f->energy) << 2 |
                         (unsigned)band(f->stress) << 4 | food_band << 6 |
                         (unsigned)band(f->curiosity) << 8 | (unsigned)band(f->bored) << 10;
    bool urgent = f->hunger > FOREST_HUNGER_LIMIT && food >= 0 && f->goal.id != GOAL_SEEK_FOOD &&
                  f->goal_age > .8f && f->ask_age > .5f;
    bool unavailable = !forest_goal_executable(f->goal.id, food >= 0, friend_idx >= 0);
    bool request = f->ask_age > ADVISOR_IDLE_CEILING || urgent ||
                   (f->ask_age > ADVISOR_MIN_INTERVAL && (signature != f->sig || unavailable));
    if (reply) {
        goal_id_t need = forest_priority_goal(f->hunger, f->energy, food >= 0, actor->recovering_energy);
        bool needs_reply = need < GOAL_COUNT && f->ask_age > ADVISOR_MIN_INTERVAL &&
                           (!actor->personal_request || f->goal.id != need || actor->personal_context != actor->context);
        bool meal_finished = actor->phase == EATING && actor->eat_left <= 0;
        if (actor->deferred_request && f->ask_age > ADVISOR_MIN_INTERVAL) request = true;
        request = request || actor->refresh_model || need != actor->need || needs_reply || meal_finished;
        actor->need = need;
        actor->refresh_model = false;
    }
    advisor_llm_observation_t observation = {0};
    advisor_llm_capture_t capture;
    capture.dispatched = 0;
    bool delivered = advisor_llm_poll_context(t, i, request, actor->context, goal, reply,
                                               forest->panel || forest->recorder ? &observation : NULL,
                                               forest->recorder ? &capture : NULL);
    if (forest->recorder && (delivered || capture.dispatched))
        forest_record_poll(forest->recorder, i, t, actor->context, &capture, &observation,
                           delivered ? *goal : (goal_t){.id = GOAL_COUNT});
    if (observation.request_id && forest->panel)
        forest->panel->models[i] = (forest_panel_model_t){.inference = observation};
    if (request) { f->sig = signature; f->ask_age = 0; }
    if (delivered) actor->replies++;
    return delivered;
}

static void refresh_after_play(forest_t *forest, uint32_t interaction_id) {
    for (int i = 0; i < ACTOR_COUNT; i++) {
        land_actor_t *actor = &forest->actors[i];
        actor->context++;
        actor->refresh_model = true;
        actor->recovery_id = interaction_id;
    }
}

static const char *action_name(forest_motion_t motion, goal_id_t id) {
    if (motion == FOREST_POND_WALK) return "approach_pond";
    if (motion == FOREST_POND_WATCH) return "watch_pond";
    if (motion == FOREST_HOP) return "solo_hop";
    if (motion == FOREST_STUMP_WALK) return "approach_stump";
    if (motion == FOREST_STUMP_PLAY) return "play_stump";
    if (motion == FOREST_PLAY_TOGETHER) return "play_together";
    if (motion == FOREST_STEP_BACK) return "step_back";
    if (motion == FOREST_WALK_ALONE) return "walk_alone";
    return id == GOAL_COUNT ? "idle" : goal_name(id);
}

static void observe_action(forest_t *forest, int i, forest_panel_action_t action,
                           uint64_t observed_request, const char *model_status) {
    if (!forest->panel) return;
    forest_panel_t *panel = forest->panel;
    panel->actions[i] = action;
    if (observed_request && panel->models[i].inference.request_id == observed_request)
        panel->models[i].status = model_status;
}

static void trace_social_decision(forest_t *forest, int i, forest_plan_t plan, goal_t actual,
                                  forest_decision_input_t input, uint64_t now_ms, uint32_t interaction_id,
                                  forest_view_t before, forest_follow_check_t follow, forest_food_check_t food_check,
                                  forest_hobby_check_t hobby_check) {
    land_actor_t *actor = &forest->actors[i];
    const fish_t *f = &forest->senses.fish[i];
    forest_plan_t executed = plan;
    if (plan.motion == FOREST_PERSONAL && actual.id != plan.goal.id) {
        executed = (forest_plan_t){.goal = actual, .source = FOREST_SOURCE_FALLBACK,
                                   .reason = FOREST_REASON_TARGET_UNAVAILABLE};
    }
    static const char *const sources[] = {"fallback", "model", "social_rule", "food_rule", "interest_rule"};
    static const char *const reasons[] = {
        "no_executable_goal", "continue_goal", "fresh_valid_reply", "finish_eating", "continue_resting",
        "mutual_consent", "solitude", "urgent_hunger", "urgent_fatigue", "target_unavailable", "give_space", "make_space", "food_interest", "satiated", "stump_hobby", "pond_hobby", "hop_hobby",
    };
    const char *reply_status = !input.reply_request ? "none" : !input.reply_current ? "stale_context" :
        forest_goal_executable(input.reply.id, input.food, input.friend_present) ? "eligible" : "unavailable";
    const char *model_status = !input.reply_current ? "stale" : input.reply_request == executed.request_id ? "adopted" :
        forest_goal_executable(input.reply.id, input.food, input.friend_present) ? "overridden" : "unavailable";
    if (forest->recorder)
        forest_record_action(forest->recorder, i, now_ms, before, f, (forest_action_audit_t){
            .hobby_check = hobby_check, .hobby_after = &forest->hobby[i],
            .input = input, .follow = follow, .food_check = food_check, .selected = action_name(plan.motion, plan.goal.id),
            .executed = action_name(executed.motion, actual.id), .phase = phases[actor->phase],
            .source = sources[executed.source], .reason = reasons[executed.reason],
            .reply_status = input.reply_request ? model_status : "none",
            .action_request = executed.request_id, .interaction = interaction_id,
        });
    observe_action(forest, i, (forest_panel_action_t){
        .action = action_name(executed.motion, actual.id), .phase = phases[actor->phase], .source = sources[executed.source],
        .reason = reasons[executed.reason], .request_id = executed.request_id, .interaction_id = interaction_id,
    }, input.reply_request, model_status);
    if (!advisor_llm_narrate && !advisor_llm_trace_decisions) return;
    if (actor->traced && !input.reply_request && actor->last_goal == actual.id &&
        actor->last_motion == executed.motion && actor->last_source == executed.source && actor->last_phase == actor->phase)
        return;
    printf("forest-decision species=%s uid=%08" PRIx32 " sim_ms=%" PRIu64 " interaction=%" PRIu32
           " model_goal=%s request=%" PRIu64 " reply=%s social_goal=%s selected=%s executed=%s source=%s"
           " action_request=%" PRIu64 " reason=%s phase=%s x=%.2f y=%.2f hunger=%.3f energy=%.3f\n",
           species[i], f->uid, now_ms, interaction_id, input.reply_request ? goal_name(input.reply.id) : "none",
           input.reply_request, reply_status, input.together ? "play_together" : plan.motion == FOREST_STEP_BACK ? "step_back" : input.alone ? "solitude" : input.defer_follow ? "give_space" : "none",
           action_name(plan.motion, plan.goal.id), action_name(executed.motion, actual.id), sources[executed.source],
           executed.request_id, reasons[executed.reason], phases[actor->phase], f->x, f->y, f->hunger, f->energy);
    actor->traced = true;
    actor->last_goal = actual.id;
    actor->last_source = executed.source;
    actor->last_motion = executed.motion;
    actor->last_phase = actor->phase;
}

static void social_snapshot(forest_t *forest, forest_social_actor_t snapshot[ACTOR_COUNT]) {
    tank_t *t = &forest->senses;
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &t->fish[i];
        land_actor_t *actor = &forest->actors[i];
        actor->recovering_energy = f->energy <= FOREST_TIRED_LIMIT ||
                                   (actor->recovering_energy && f->energy < FOREST_RECOVERED_ENERGY);
        const forest_relationship_t *outgoing = forest_relationship_get(
            &forest->relationships, f->uid, t->fish[1 - i].uid);
        peer_topic_t topic;
        snapshot[i] = (forest_social_actor_t){
            .peer_match = forest->peer_mode == PEER_ACTIVE ?
                peer_match(&forest->peer[i],(uint64_t)(t->clock*1000),&topic) : 0,
            .familiarity = outgoing->axes.familiarity,
            .hunger = f->hunger, .energy = f->energy, .bold = f->bold, .sociable = f->sociable, .bored = f->bored,
            .hobby_focus = forest->enable_hobby[i] ? forest_hobby_focus(&forest->hobby[i]) : 0,
            .busy = actor->eat_left > 0 || actor->phase == RESTING, .recovering_energy = actor->recovering_energy,
        };
    }
}

// Compare both displacements against the same pre-tick positions. Moving oneself
// must not make a stationary visitor appear to be approaching.
static void space_after_tick(forest_t *forest, uint64_t now, const point_t start[],
                             const forest_plan_t plans[]) {
    float distance = partner_distance(forest);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        int peer = 1-i;
        forest_space_t *s = &forest->space[i];
        if (!forest_space_recent(s, now)) continue;
        const fish_t *me = &forest->senses.fish[i], *other = &forest->senses.fish[peer];
        float dx = start[peer].x - start[i].x, dy = start[peer].y - start[i].y;
        float d = hypotf(dx, dy);
        if (d < .01f) continue;
        float inward = ((me->x-start[i].x)*dx + (me->y-start[i].y)*dy) / d;
        float outward = ((other->x-start[peer].x)*dx + (other->y-start[peer].y)*dy) / d;
        bool visitor_walked = forest->actors[i].phase == WALK;
        bool available = forest->actors[peer].phase != RESTING && forest->actors[peer].phase != EATING &&
                         plans[peer].goal.id != GOAL_SEEK_FOOD && plans[peer].goal.id != GOAL_REST;
        forest_boundary_notice(&forest->boundary[peer], now, visitor_walked ? inward : 0,
                               other->x-me->x, other->y-me->y, other->sociable, available);
        bool following = visitor_walked && plans[i].goal.id == GOAL_FOLLOW_FRIEND;
        bool visible = forest->actors[i].phase != RESTING && distance <= FOREST_OBSERVATION_PX;
        bool backstep = plans[peer].motion == FOREST_STEP_BACK && forest->actors[peer].phase == WALK;
        float before = forest_space_estimate(s, now);
        forest_space_cue_t cue = forest_space_watch(s, now, visible, following ? inward : 0, backstep ? outward : 0);
        record_space(forest, i, now, cue, before, 0);
    }
}

static void social_tick(forest_t *forest, float dt, goal_t actions[N_FISH_SLOTS]) {
    tank_t *t = &forest->senses;
    uint64_t now_ms = (uint64_t)(t->clock * 1000.0f);
    forest_social_actor_t snapshot[ACTOR_COUNT];
    social_snapshot(forest, snapshot);
    float distance = partner_distance(forest);
    bool was_staying = forest_interaction_is_staying(&forest->interaction);
    forest_invite_probe_t probes[ACTOR_COUNT] = {0};
    bool was_alone[ACTOR_COUNT];
    if (forest->recorder)
        for (int i = 0; i < ACTOR_COUNT; i++)
            was_alone[i] = forest_interaction_is_alone(&forest->interaction, i, now_ms);
    forest_social_event_t event = {0};
    if (forest->social)
        event = forest_interaction_decide(&forest->interaction, now_ms, distance, snapshot, forest->memories,
                                          advisor_llm_trace_decisions || forest->recorder ? probes : NULL);
    if (forest->recorder) {
        for (int i = 0; i < ACTOR_COUNT; i++) {
            if (!probes[i].check) continue;
            char perception[ADVISOR_PROMPT_BYTES];
            forest_record_check(forest->recorder, i, now_ms, private_view(forest, i, was_alone[i], perception),
                                probes[i], event, forest->interaction.id);
        }
    }
    if (advisor_llm_trace_decisions) {
        static const char *const gate[] = {"skip", "alone", "memory", "eligible"};
        for (int i = 0; i < ACTOR_COUNT; i++) {
            forest_invite_probe_t p = probes[i];
            if (!p.gate) continue;
            printf("forest-offer sim_ms=%" PRIu64 " actor=%s gate=%s", now_ms, species[i], gate[p.gate]);
            if (p.gate == FOREST_ELIGIBLE)
                printf(" willingness=%.9g roll=%.9g candidate=%d", p.willingness, p.roll, p.willingness > p.roll);
            if (forest->peer_mode && p.sampled)
                printf(" before=%.9g winner_before=%d", p.before_timing, p.would_invite);
            printf(" expectation=%.6f\n", forest_peer_expectation(&forest->memories[i],
                    t->fish[1-i].uid, now_ms));
        }
    }
    bool staying = forest_interaction_is_staying(&forest->interaction);
    apply_social_event(forest, event, distance);
    if (was_staying && !staying) refresh_after_play(forest, event.id);

    point_t start[ACTOR_COUNT];
    forest_plan_t plans[ACTOR_COUNT];
    goal_t replies[ACTOR_COUNT] = {{.id = GOAL_COUNT}, {.id = GOAL_COUNT}};
    advisor_llm_reply_t metadata[ACTOR_COUNT] = {0};
    for (int i = 0; i < ACTOR_COUNT; i++) {
        land_actor_t *actor = &forest->actors[i];
        start[i] = (point_t){t->fish[i].x, t->fish[i].y};
        bool alone = forest_interaction_is_alone(&forest->interaction, i, now_ms);
        if (actor->was_alone && !alone) {
            actor->context++;
            actor->refresh_model = true;
        }
        actor->was_alone = alone;
        poll_model(forest, i, dt, &replies[i], &metadata[i]);
    }

    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &t->fish[i];
        land_actor_t *actor = &forest->actors[i];
        float food_distance;
        int food = tank_nearest_food(t, f, &food_distance);
        forest_decision_input_t input = {
            .previous = f->goal, .reply = replies[i], .previous_request = actor->personal_request,
            .meal_request = actor->meal_request, .recovering_energy = actor->recovering_energy,
            .reply_request = metadata[i].request_id, .previous_current = actor->personal_context == actor->context,
            .reply_current = metadata[i].context == actor->context,
            .hunger = snapshot[i].hunger, .energy = snapshot[i].energy,
            .food = food >= 0, .friend_present = tank_nearest_friend(t, i, NULL) >= 0,
            .together = staying, .alone = forest_interaction_is_alone(&forest->interaction, i, now_ms),
            .eating = actor->eat_left > 0, .resting = actor->phase == RESTING,
            .step_back = forest->learn_space && now_ms < forest->boundary[i].move_until,
        };
        // First resolve needs, consent and solitude. Only review a genuine
        // follow suggestion or its continuation. Never roll once per frame.
        forest_plan_t plan = forest_choose_action(input);
        bool has_hobby = forest->enable_hobby[i];
        forest_hobby_t *hobby = &forest->hobby[i];
        forest_hobby_check_t hobby_check = {0};
        forest_hobby_t hobby_before = *hobby;
        forest_food_check_t food_check = {0};
        if (forest->diet >= DIET_NORMAL) {
            bool occupied = forest->interaction.phase != FOREST_SOCIAL_FREE ||
                            forest_space_recent(&forest->space[i], now_ms) || actor->deferred_request ||
                            (has_hobby && hobby->phase != HOBBY_FREE);
            plan = forest_food_choice(&actor->diet, now_ms, food, food_distance, occupied, input, plan, &food_check);
            if (advisor_llm_trace_decisions && food_check.event && (food_check.event >= FOOD_MODEL_CHECK || input.reply_request))
                printf("forest-food sim_ms=%" PRIu64 " actor=%s interest=%s check=%s spot=%d distance=%.2f"
                       " hunger=%.4f p=%.5f roll=%.6f request=%" PRIu64 "\n", now_ms, species[i],
                       actor->diet.high ? "high" : "normal", forest_food_event_name(food_check.event), food,
                       food_distance, f->hunger, food_check.probability,
                       food_check.event < FOOD_MODEL_CHECK ? -1.f : food_check.roll, input.reply_request);
        }
        bool fresh_follow = plan.reason == FOREST_REASON_REPLY && plan.goal.id == GOAL_FOLLOW_FRIEND;
        bool continued = (plan.reason == FOREST_REASON_CONTINUE &&
                          (actor->deferred_request || (plan.goal.id == GOAL_FOLLOW_FRIEND && plan.request_id))) ||
                         (plan.reason == FOREST_REASON_NO_GOAL && actor->deferred_request);
        uint64_t reviewed = fresh_follow ? input.reply_request :
                            actor->deferred_request ? actor->deferred_request : input.previous_request;
        forest_follow_check_t follow = {0};
        if (forest->social && (fresh_follow || continued)) {
            float expectation = forest_peer_expectation(&forest->memories[i], t->fish[1-i].uid, now_ms);
            float chance = forest_follow_deferral(expectation, f->sociable);
            float roll = forest_follow_roll(&forest->interaction, i, fresh_follow);
            follow = (forest_follow_check_t){.request=reviewed, .base=chance, .roll=roll, .fresh=fresh_follow};
            forest_space_t *s = &forest->space[i];
            if (forest->learn_space && forest_space_recent(s, now_ms)) {
                follow.exit_event = s->event;
                follow.neutral = forest_space_defer(chance, 50, f->sociable);
                chance = forest_space_defer(chance, forest_space_estimate(s, now_ms), f->sociable);
                if (roll < chance) s->waited = true;
            }
            follow.probability = chance;
            input.defer_follow = roll < chance;
            if (input.defer_follow) {
                forest_decision_input_t review = input;
                // A food reply already declined for satiety must not re-enter through a deferred old follow.
                if (food_check.event == FOOD_MODEL_CHECK || food_check.event == FOOD_COOLDOWN)
                    review.reply_request = 0;
                plan = forest_choose_action(review);
            }
            if (advisor_llm_trace_decisions && (fresh_follow || input.defer_follow != (actor->deferred_request != 0))) {
                printf("forest-follow sim_ms=%" PRIu64 " actor=%s request=%" PRIu64
                       " fresh=%d expectation=%.6f defer_p=%.6f roll=%.9g deferred=%d\n",
                       now_ms, species[i], reviewed,
                       fresh_follow, expectation, chance, roll, input.defer_follow);
                if (follow.exit_event)
                    printf("forest-space-choice sim_ms=%" PRIu64 " actor=%s exit=%u request=%" PRIu64
                           " estimate=%.3f base=%.6f neutral=%.6f defer_p=%.6f roll=%.9g deferred=%d\n",
                           now_ms, species[i], follow.exit_event, reviewed, forest_space_estimate(s, now_ms),
                           follow.base, follow.neutral, chance, roll, input.defer_follow);
            }
        }
        if (has_hobby) {
            point_t destination = i == BEAR ? stump_target(t) : pond_target(t);
            float distance_to_target = tank_dist(f->x, f->y, destination.x, destination.y);
            bool occupied = forest->interaction.phase != FOREST_SOCIAL_FREE || actor->deferred_request ||
                            forest_space_recent(&forest->space[i], now_ms);
            plan = forest_hobby_choose(hobby, now_ms, distance_to_target, f->bored,
                                       occupied, input, plan, &hobby_check);
        }
        // Freeze before adoption resets boredom, and before step_action moves the actor.
        forest_view_t before = {0};
        fish_t previous;
        char perception[ADVISOR_PROMPT_BYTES];
        if (forest->recorder) {
            previous = *f;
            before = private_view(forest, i, input.alone, perception);
            before.self = &previous;
            if (has_hobby) before.hobby = hobby_before;
        }
        actor->deferred_request = plan.reason == FOREST_REASON_EXPERIENCE ? reviewed : 0;
        if (plan.reason == FOREST_REASON_REPLY) {
            adopt_goal(f, plan.goal);
            actor->personal_request = plan.request_id;
            actor->personal_context = metadata[i].context;
        }
        plans[i] = plan;
        actions[i] = step_action(forest, i, dt, plan.goal, plan.motion);
        if (actor->phase == EATING && !input.eating) actor->meal_request = plan.request_id;
        uint32_t id = forest->interaction.phase != FOREST_SOCIAL_FREE || input.alone ? forest->interaction.id : actor->recovery_id;
        if (has_hobby && (actor->solo_jump || plan.motion == FOREST_POND_WATCH)) {
            forest_hobby_play(hobby, now_ms, dt, &f->bored, &hobby_check);
            if (hobby->phase == HOBBY_FREE) actor->refresh_model = true;
        }
        if (advisor_llm_trace_decisions && hobby_check.event)
            printf("forest-hobby sim_ms=%" PRIu64 " actor=%s activity=%s episode=%u event=%s preference=%.5f->%.5f"
                   " played=%.3f relief=%.3f bored=%.3f p=%.5f roll=%.5f\n",
                   now_ms, species[i], forest_activity_name(hobby->kind), hobby->episode, hobby_check.event,
                   hobby->kind == HOBBY_HOP ? hobby_before.hop.preference : hobby_before.main.preference,
                   hobby->kind == HOBBY_HOP ? hobby->hop.preference : hobby->main.preference,
                   hobby->played, hobby->relief, f->bored,
                   hobby_check.probability, hobby_check.sampled ? hobby_check.roll : -1.f);
        trace_social_decision(forest, i, plan, actions[i], input, now_ms, id, before, follow, food_check, hobby_check);
        if (forest->diet >= DIET_NORMAL && actor->phase == EATING && !input.eating)
            forest_diet_ate(&actor->diet, now_ms, plan.source, plan.request_id);
        if (plan.reason == FOREST_REASON_REPLY && actions[i].id == plan.goal.id) actor->recovery_id = 0;
    }
    if (staying) {
        distance = partner_distance(forest);
        bool played = forest->actors[BEAR].joint_play && forest->actors[RABBIT].joint_play;
        event = forest_interaction_after_tick(&forest->interaction, now_ms, distance, played);
        apply_social_event(forest, event, distance);
        if (event.kind) refresh_after_play(forest, event.id);
    }
    if (forest->learn_space) space_after_tick(forest, now_ms, start, plans);
    observe_peer_actions(forest, now_ms);
}

static void forest_tick(forest_t *forest, float dt) {
    tank_t *t = &forest->senses;
    t->clock += dt;
    for (int i = 0; i < FOOD_COUNT; i++) {
        food_t *pellet = &t->food[i];
        if (!pellet->alive && (pellet->age += dt) >= 18) pellet->alive = true;
    }

    goal_t actions[N_FISH_SLOTS] = {0};
    if (forest->social || forest->diet >= DIET_NORMAL) {
        social_tick(forest, dt, actions);
    } else {
        goal_t replies[ACTOR_COUNT];
        bool delivered[ACTOR_COUNT], adopted[ACTOR_COUNT] = {false};
        uint64_t incoming[ACTOR_COUNT] = {0};
        for (int i = 0; i < ACTOR_COUNT; i++) {
            fish_t *f = &t->fish[i];
            land_actor_t *actor = &forest->actors[i];
            delivered[i] = poll_model(forest, i, dt, &replies[i], NULL);
            if (delivered[i]) {
                if (forest->panel) incoming[i] = forest->panel->models[i].inference.request_id;
                adopted[i] = forest_goal_executable(replies[i].id, tank_nearest_food(t, f, NULL) >= 0,
                                                    tank_nearest_friend(t, i, NULL) >= 0);
                if (adopted[i]) {
                    adopt_goal(f, replies[i]);
                    actor->personal_request = incoming[i];
                }
            }
        }
        for (int i = 0; i < ACTOR_COUNT; i++) {
            const fish_t *f = &t->fish[i];
            land_actor_t *actor = &forest->actors[i];
            bool was_eating = actor->eat_left > 0;
            actions[i] = step_action(forest, i, dt, f->goal, FOREST_PERSONAL);
            if (forest->panel) {
                uint64_t request = was_eating ? actor->meal_request :
                    actions[i].id == GOAL_COUNT ? 0 : actor->personal_request;
                if (!was_eating && actor->phase == EATING) actor->meal_request = request;
                observe_action(forest, i, (forest_panel_action_t){
                    .action = action_name(FOREST_PERSONAL, actions[i].id), .phase = phases[actor->phase],
                    .source = request ? "model" : "fallback", .request_id = request,
                    .reason = was_eating ? "finish_eating" : actions[i].id == GOAL_COUNT ? "no_executable_goal" : "personal_goal",
                }, incoming[i], !adopted[i] ? "unavailable" : incoming[i] == request ? "adopted" : "overridden");
            }
            if (delivered[i] && (advisor_llm_narrate || advisor_llm_trace_decisions)) {
                printf("forest-decision species=%s uid=%08" PRIx32
                       " source=%s model_goal=%s action_goal=%s phase=%s x=%.2f y=%.2f hunger=%.3f energy=%.3f\n",
                       species[i], f->uid, adopted[i] ? "model" : "fallback", goal_name(replies[i].id),
                       goal_name(actions[i].id), phases[forest->actors[i].phase], f->x, f->y, f->hunger, f->energy);
            }
        }
    }
    if (advisor_llm_trace_decisions) advisor_llm_trace_after_tick_with_actions(t, actions);
}

static void patch(uint16_t *pixels, int x, int y, int width, int height, uint16_t color) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + width > TANK_W ? TANK_W : x + width;
    int y1 = y + height > TANK_H ? TANK_H : y + height;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) pixels[j * TANK_W + i] = color;
}

static void footprint(uint16_t *pixels, int x, int y, int radius, uint16_t color) {
    int outer = radius * radius, inner = (radius - 1) * (radius - 1);
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 > inner && d2 <= outer) patch(pixels, x + dx, y + dy, 1, 1, color);
        }
    }
}

static bool forest_draw(const forest_t *forest, forest_sprites_t *sprites, uint16_t *pixels, uint64_t now_ms) {
    const tank_t *t = &forest->senses;
    bool overlay = advisor_llm_trace_decisions && (!forest->panel || !forest->panel->window);
    static const forest_food_sprite_t food_art[FOOD_COUNT] = {FOOD_DUMPLING, FOOD_DUMPLING, FOOD_NIAN_GAO};
    patch(pixels, 0, 0, TANK_W, TANK_H, 0x10a3);
    if (!forest_trees_draw(sprites) ||
        !forest_prop_draw(sprites, FOREST_STUMP, (int)t->reef_x, (int)t->reef_y) ||
        !forest_prop_draw(sprites, FOREST_POND, (int)t->bubble_x, (int)t->bubble_y) ||
        !forest_prop_draw(sprites, FOREST_BEAR_LEAVES, (int)forest->rest[BEAR].x, (int)forest->rest[BEAR].y) ||
        !forest_prop_draw(sprites, FOREST_RABBIT_LEAVES, (int)forest->rest[RABBIT].x, (int)forest->rest[RABBIT].y))
        return false;
    for (int i = 0; i < FOOD_COUNT; i++) {
        const food_t *food = &t->food[i];
        if (food->alive && !forest_food_draw(sprites, food_art[i], (int)food->x, (int)food->y))
            return false;
    }
    if (overlay) {
        for (int i = 0; i < ACTOR_COUNT; i++) {
            const fish_t *f = &t->fish[i];
            footprint(pixels, (int)f->x, (int)f->y, (int)forest->actors[i].foot_radius, 0x7bef);
        }
    }

    // Draw the character whose feet are farther up the screen first.
    const int first = t->fish[BEAR].y <= t->fish[RABBIT].y ? BEAR : RABBIT;
    const int draw_order[] = {first, first == BEAR ? RABBIT : BEAR};
    for (int i = 0; i < ACTOR_COUNT; i++) {
        int actor = draw_order[i];
        const fish_t *f = &t->fish[actor];
        const land_actor_t *land = &forest->actors[actor];
        if (!forest_sprite_draw(sprites, actor, land->phase, land->joint_play || land->solo_jump, (int)f->x, (int)f->y, now_ms))
            return false;
    }

    if (!overlay) return true;
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &t->fish[i];
        const land_actor_t *actor = &forest->actors[i];
        int x = (int)f->x, y = (int)f->y, radius = (int)actor->foot_radius;
        char label[24];
        snprintf(label, sizeof label, "%s %s", species[i], phases[actor->phase]);
        int label_width = (int)strlen(label) * 6;
        int label_x = (int)clamp(x - label_width / 2, 0, TANK_W - label_width);
        render_text(pixels, TANK_W, label_x, y + radius + 5, 1, 0xeeeeee, label);
    }
    return true;
}

static bool forest_window_event(forest_t *forest, SDL_Window *window, const SDL_Event *event) {
    forest_panel_t *panel = forest->panel;
    if (forest_panel_handle_event(panel, event, forest->memories)) return true;
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_D && !event->key.repeat) {
        if (panel->window) forest_panel_close(panel);
        else if (!forest_panel_open(panel, window))
            fprintf(stderr, "Pocket Forest: cannot open debug panel: %s\n", SDL_GetError());
        return true;
    }
    if (event->type == SDL_EVENT_QUIT ||
        (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event->window.windowID == SDL_GetWindowID(window)))
        return false;
    return event->type != SDL_EVENT_KEY_DOWN || (event->key.key != SDLK_ESCAPE && event->key.key != SDLK_Q);
}

#include "forest_trial.inc"
#include "forest_life.inc"

int forest_run(int argc, char **argv, uint16_t *pixels, SDL_Window *(*open_window)(void), void (*present)(void)) {
    const forest_relationship_axes_t unset = {
        .familiarity = {.min = 0, .max = 100},
        .trust = {.min = -100, .max = 100},
    };
    options_t options = {
        .peer_mode = PEER_ACTIVE,
        .diet = DIET_PREFERENCES,
        .bold = {[BEAR] = 8, [RABBIT] = 2},
        .social = {[BEAR] = 2, [RABBIT] = 8},
        .opening = {[BEAR] = unset, [RABBIT] = unset},
    };
    if (argc >= 5 && !strcmp(argv[1], "--forest") && !strcmp(argv[2], "--trial")) {
        if (argc == 7 && !strcmp(argv[5], "--record-decisions")) options.record_dir = argv[6];
        else if (argc != 5) return 2;
        return forest_trial(options, argv[3], argv[4]);
    }
    if (!read_options(&options, argc, argv)) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!advisor_llm_init("../model/out/model_q4.bin", "../model/out/tokenizer.bin") || advisor_core_schema() != 4) {
        fputs("Pocket Forest: the original v4 weights and tokenizer are required. Start from sim/.\n", stderr);
        return 1;
    }
    forest_sprites_t sprites = {0};
    SDL_Window *window = NULL;
    if (!options.headless && (!forest_sprites_open(&sprites, pixels) || !(window = open_window()))) {
        forest_sprites_close(&sprites);
        return 1;
    }

    forest_t forest = {0};
    forest_panel_t panel = {0};
    if (!forest_init(&forest, &options)) {
        fputs("Pocket Forest: invalid opening relationship configuration.\n", stderr);
        if (!options.headless) forest_sprites_close(&sprites);
        return 1;
    }
    uint32_t seed = forest.senses.rng, model_seed = 0x1234567u;
    if (options.life_seed) {
        seed = (uint32_t)options.life_seed;
        model_seed ^= seed * 0x9e3779b9u;
        forest_interaction_init(&forest.interaction, seed);
        advisor_core_reseed(model_seed);
    }
    forest.diet = options.diet;
    forest.enable_hobby[BEAR] = !options.no_hobby && options.diet == DIET_PREFERENCES;
    forest.enable_hobby[RABBIT] = forest.enable_hobby[BEAR] && !options.no_rabbit_hobby;
    if (forest.social && forest.enable_hobby[RABBIT]) forest.peer_mode = options.peer_mode;
    if (forest.enable_hobby[BEAR])
        forest_hobby_init(&forest.hobby[BEAR], seed ^ forest.senses.fish[BEAR].uid ^ 0x31c49aefu);
    if (forest.enable_hobby[RABBIT])
        forest_rabbit_hobby_init(&forest.hobby[RABBIT], seed ^ forest.senses.fish[RABBIT].uid ^ 0x8e215d43u);
    for (int i = 0; i < ACTOR_COUNT; i++)
        forest_diet_init(&forest.actors[i].diet, options.diet == DIET_PREFERENCES && i == RABBIT,
                         seed ^ forest.senses.fish[i].uid ^ 0x7f4a7c15u);
    forest.learn_space = forest.social && !options.no_space;
    for (int i = 0; i < ACTOR_COUNT; i++) forest.boundary[i].rng = seed ^ forest.senses.fish[i].uid;
    if (options.record_dir) {
        forest.recorder = forest_recorder_open(options.record_dir, &forest.senses,
                                               options.life_seed ? "natural" : NULL, seed,
                                               model_seed, &forest.interaction, forest.learn_space, forest.diet,
                                               forest.enable_hobby[BEAR], forest.enable_hobby[RABBIT], forest.peer_mode);
        if (!forest.recorder) {
            if (!options.headless) forest_sprites_close(&sprites);
            return 1;
        }
    }
    if (window) forest.panel = &panel;
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &forest.senses.fish[i];
        int width, height;
        forest_sprite_size(i, &width, &height);
        printf("forest-start species=%s uid=%08" PRIx32 " bold=%d social=%d footprint=%.0f visual=%dx%d x=%.2f y=%.2f\n",
               species[i], f->uid, options.bold[i], options.social[i], forest.actors[i].foot_radius,
               width, height, f->x, f->y);
        if (advisor_llm_trace_decisions) {
            trace_opening_relationship(&forest, i);
            trace_memory(&forest, i, "start");
        }
    }

    int status = 0;
    if (options.observe_life) {
        status = observe_life(&forest, &options);
        goto done;
    }
    uint64_t started = SDL_GetTicksNS(), previous = started;
    for (;;) {
        if (!options.headless) {
            SDL_Event event;
            while (SDL_PollEvent(&event))
                if (!forest_window_event(&forest, window, &event)) goto done;
        }
        uint64_t now = SDL_GetTicksNS();
        float dt = (float)(now - previous) / 1000000000.0f;
        if (dt >= 1.0f / 60) {
            previous = now;
            forest_tick(&forest, fminf(dt, .05f));
            if (!options.headless) {
                if (!forest_draw(&forest, &sprites, pixels, now / 1000000u)) {
                    fprintf(stderr, "Pocket Forest: sprite draw failed: %s\n", SDL_GetError());
                    status = 1;
                    break;
                }
                present();
                uint64_t now_ms = now / 1000000u;
                if (panel.window && now_ms >= panel.next_draw_ms) {
                    if (!forest_panel_draw(&panel, &forest.senses, &forest.relationships, forest.memories, forest.peer, forest.peer_mode) ||
                        !SDL_RenderPresent(panel.renderer)) {
                        fprintf(stderr, "Pocket Forest: debug panel draw failed: %s\n", SDL_GetError());
                        forest_panel_close(&panel);
                    }
                    panel.next_draw_ms = now_ms + 100;
                }
            }
        }
        if (options.seconds && now - started >= (uint64_t)options.seconds * 1000000000u) break;
        SDL_Delay(2);
    }

done:
    if (!forest_recorder_close(forest.recorder, &forest.senses)) status = 1;
    forest_panel_close(&panel);
    if (!options.headless) forest_sprites_close(&sprites);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &forest.senses.fish[i];
        printf("forest-summary species=%s uid=%08" PRIx32
               " replies=%u traveled=%.2f x=%.2f y=%.2f hunger=%.3f energy=%.3f eaten=%d\n",
               species[i], f->uid, forest.actors[i].replies, forest.actors[i].distance,
               f->x, f->y, f->hunger, f->energy, f->eaten);
        if (advisor_llm_trace_decisions) trace_memory(&forest, i, "end");
    }
    return status;
}

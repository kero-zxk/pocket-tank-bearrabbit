/* Step 8. One isolated process per arm. Only the fixture preparation freezes
 * the actors. Every measured frame uses the normal forest_tick. */
enum { TRIAL_START_MS = 60000, TRIAL_HZ = 60 };

static bool trial_prepare_offer(forest_t *forest, int history_age_s) {
    forest_social_actor_t snapshot[ACTOR_COUNT];
    social_snapshot(forest, snapshot);
    forest_interaction_t *state = &forest->interaction;
    float distance = partner_distance(forest);
    // B uses the same historical fixture in both arms. C lets both volunteer.
    if (history_age_s) snapshot[BEAR].hunger = 8.2f;
    for (unsigned ms = 0; ms < 29000; ms += 700) {
        forest_social_event_t offer = forest_interaction_decide(state, ms, distance, snapshot, forest->memories, NULL);
        if (offer.kind != FOREST_SOCIAL_INVITE) continue;
        // Align the first real offer to 450 ms before the desired response.
        uint64_t response_ms = TRIAL_START_MS - history_age_s * 1000;
        state->offered_ms = response_ms - 450;
        state->next_check_ms += state->offered_ms - ms;
        printf("fixture-offer checks=%u actor=%s target=%s id=%u offered_ms=%" PRIu64 " rng=%u,%u\n",
               ms / 700 + 1, species[offer.actor], species[offer.target], offer.id, state->offered_ms,
               state->rng[BEAR], state->rng[RABBIT]);
        if (!history_age_s) return true;

        forest_social_event_t refusal = forest_interaction_decide(state, response_ms, distance, snapshot, forest->memories, NULL);
        if (refusal.kind != FOREST_SOCIAL_DECLINE || refusal.actor != BEAR) return false;
        forest_social_record_t record = forest_interaction_record(refusal, forest->memories, &forest->relationships);
        printf("fixture-history id=%u actor=Rabbit target=Bear outcome=declined sim_ms=%" PRIu64 "\n",
               refusal.id, refusal.sim_ms);
        // All cooldowns expired. Normalize timers and restart the experimental streams.
        state->offered_ms = state->next_check_ms = 0;
        state->invite_after[BEAR] = state->invite_after[RABBIT] = 0;
        return record.remembered[BEAR] && record.remembered[RABBIT];
    }
    return false;
}

// Step 8.1 history preparation only. Select a reproducible example of the
// requested prior event, then keep just the observations. Never select a
// measurement seed. No fabricated model replies or writes to the live world.
static bool trial_history_event(forest_t *forest, int subject, uint32_t end_ms,
                                forest_social_event_kind_t wanted) {
    const int peer = 1 - subject;
    const int initiator = wanted == FOREST_SOCIAL_LEAVE ? subject : peer;
    const int play_ms = wanted == FOREST_SOCIAL_COMPLETED ? 5000 : wanted == FOREST_SOCIAL_LEAVE ? 1000 : 0;
    for (unsigned setup_seed = 1; setup_seed <= 4096; setup_seed++) {
        forest_t scene = *forest;
        forest_interaction_t *s = &scene.interaction;
        forest_interaction_t streams;
        forest_interaction_init(&streams, setup_seed);
        memcpy(s->rng, streams.rng, sizeof s->rng);
        forest_social_actor_t actors[ACTOR_COUNT];
        social_snapshot(&scene, actors);
        float distance = partner_distance(&scene);
        uint32_t start_ms = end_ms - play_ms;
        forest_social_event_t event = forest_interaction_decide(s, start_ms - 450, distance,
                                                               actors, scene.memories, NULL);
        if (event.kind != FOREST_SOCIAL_INVITE || event.actor != initiator) continue;
        if (wanted == FOREST_SOCIAL_DECLINE) scene.senses.fish[subject].hunger = 8.2f;
        for (int frame = 0; frame <= play_ms * TRIAL_HZ / 1000; frame++) {
            uint32_t ms = start_ms + frame * 1000 / TRIAL_HZ;
            scene.senses.clock = ms / 1000.;
            if (wanted == FOREST_SOCIAL_LEAVE && ms == end_ms) scene.senses.fish[peer].energy = 3.3f;
            social_snapshot(&scene, actors);
            event = forest_interaction_decide(s, ms, distance, actors, scene.memories, NULL);
            if (!forest_interaction_is_staying(s)) break;
            for (int i = 0; i < ACTOR_COUNT; i++) {
                forest_plan_t plan = forest_choose_action((forest_decision_input_t){
                    .together = true, .hunger = actors[i].hunger, .energy = actors[i].energy, .food = true,
                });
                step_action(&scene, i, 1.f / TRIAL_HZ, plan.goal, plan.motion);
            }
            bool played = scene.actors[BEAR].joint_play && scene.actors[RABBIT].joint_play;
            event = forest_interaction_after_tick(s, ms, partner_distance(&scene), played);
            if (event.kind) break;
        }
        if (event.kind != wanted || event.sim_ms != end_ms) continue;
        if (wanted == FOREST_SOCIAL_LEAVE && (event.actor != peer || event.reason != FOREST_SOCIAL_TIRED)) continue;
        if (wanted == FOREST_SOCIAL_DECLINE && (event.actor != subject || event.reason != FOREST_SOCIAL_HUNGER)) continue;
        forest_social_record_t recorded = forest_interaction_record(event, forest->memories, &forest->relationships);
        if (!recorded.remembered[0] || !recorded.remembered[1]) return false;
        forest->interaction = *s;
        printf("fixture-learning seed=%u sim_ms=%u id=%u inviter=%s outcome=%s together_ms=%" PRIu64
               " subject=%s expectation=%.6f\n", setup_seed, end_ms, event.id, species[initiator],
               wanted == FOREST_SOCIAL_LEAVE ? "peer_left_tired" :
               wanted == FOREST_SOCIAL_DECLINE ? "declined_hungry" : "completed",
               event.together_ms, species[subject],
               forest_peer_expectation(&forest->memories[subject], forest->memories[peer].owner_uid, end_ms));
        return true;
    }
    return false;
}

static bool trial_prepare_learning(forest_t *forest, int subject, char arm) {
    if (arm == 'A') return true;
    for (int i = 0; i < 3; i++)
        if (!trial_history_event(forest, subject, 6000 + 12000*i,
                                 arm == 'D' ? FOREST_SOCIAL_COMPLETED : FOREST_SOCIAL_LEAVE)) return false;
    return arm != 'C' || trial_history_event(forest, subject, 41000, FOREST_SOCIAL_DECLINE);
}

#include "forest_attribution_trial.inc"

static int forest_trial(options_t options, const char *arm, const char *seed_text) {
    int seed;
    if (!read_number(seed_text, 1, 1000000, &seed)) return 2;
    bool relationship = !strcmp(arm, "A20") || !strcmp(arm, "A80");
    bool memory = !strcmp(arm, "B12") || !strcmp(arm, "B30");
    bool response = !strcmp(arm, "Cnormal") || !strcmp(arm, "Chungry") || !strcmp(arm, "Ctired");
    bool learning = strlen(arm) == 3 && (arm[0] == 'L' || arm[0] == 'S') &&
                    (arm[1] == 'R' || arm[1] == 'B') &&
                    arm[2] >= 'A' && arm[2] <= 'D';
    bool attribution = strlen(arm) == 3 && arm[0] == 'T' && (arm[1] == 'R' || arm[1] == 'B') &&
                       arm[2] >= 'A' && arm[2] <= 'E';
    int subject = (learning || attribution) && arm[1] == 'R' ? RABBIT : BEAR;
    if (!attribution && !learning && !relationship && !memory && !response && strcmp(arm, "Cfree") && strcmp(arm, "Calone")) return 2;
    options.enable_social = true;
    if (relationship) {
        options.opening[BEAR].familiarity.known = true;
        options.opening[BEAR].familiarity.value = !strcmp(arm, "A20") ? 20 : 80;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    advisor_core_sample = learning && arm[0] == 'S';
    advisor_llm_trace_decisions = true;
    if (!advisor_llm_init("../model/out/model_q4.bin", "../model/out/tokenizer.bin") || advisor_core_schema() != 4)
        return 1;
    uint32_t model_seed = 0x1234567u;
    if (advisor_core_sample) {
        model_seed = 0x1234567u ^ ((uint32_t)seed * 0x9e3779b9u);
        advisor_core_reseed(model_seed);
        printf("trial-sampling model_seed=%u\n", model_seed);
    }
    forest_t forest = {0};
    if (!forest_init(&forest, &options)) return 1;
    tank_t *t = &forest.senses;
    int start_ms = attribution ? TRIAL_START_MS + FOREST_ATTRIBUTION_MS : learning ? 66000 : TRIAL_START_MS;
    t->clock = start_ms / 1000.0;
    t->fish[BEAR].x = 200;
    t->fish[RABBIT].x = 234;
    t->fish[BEAR].y = t->fish[RABBIT].y = 196;
    forest_interaction_t *state = &forest.interaction;
    if (learning) {
        if (!trial_prepare_learning(&forest, subject, arm[2])) {
            fprintf(stderr, "Cannot prepare history for %s\n", arm);
            return 1;
        }
        // All protections have expired. Keep the same tie breaker and RNG
        // streams in all four arms, starting with the next free event ID.
        forest_interaction_init(state, seed);
        state->id = 4;
    }
    if (attribution && !trial_prepare_attribution(&forest, subject, arm[2])) {
        fprintf(stderr, "Cannot prepare attribution for %s\n", arm);
        return 1;
    }
    if (memory && !trial_prepare_offer(&forest, !strcmp(arm, "B12") ? 12 : 30)) return 1;
    forest_interaction_t seeded;
    forest_interaction_init(&seeded, seed);
    memcpy(state->rng, seeded.rng, sizeof state->rng);
    memcpy(state->follow_rng, seeded.follow_rng, sizeof state->follow_rng);
    if (response) {
        if (!trial_prepare_offer(&forest, 0)) return 1;
        fish_t *recipient = &t->fish[1 - state->inviter];
        if (!strcmp(arm, "Chungry")) recipient->hunger = 8.2f;
        if (!strcmp(arm, "Ctired")) recipient->energy = 3.3f;
    }
    if (!strcmp(arm, "Calone")) state->alone_until[BEAR] = TRIAL_START_MS + 10000;
    // Exclude controlled history generation. The first view includes the retained private facts.
    if (options.record_dir) {
        forest.recorder = forest_recorder_open(options.record_dir, t, arm, seed, model_seed, state, false, DIET_LEGACY, false, false, PEER_OFF);
        if (!forest.recorder) return 1;
    }
    int seconds = (relationship || learning || attribution) ? 30 : memory ? 35 : 20;
    printf("trial-start arm=%s seed=%d world=%u sim_ms=%d hz=%d seconds=%d alone_until=%" PRIu64 "\n",
           arm, seed, t->rng, start_ms, TRIAL_HZ, seconds, state->alone_until[BEAR]);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &t->fish[i];
        trace_opening_relationship(&forest, i);
        trace_memory(&forest, i, "start");
        printf("trial-actor species=%s x=%.1f y=%.1f hunger=%.2f energy=%.2f bold=%d social=%d rng=%u\n",
               species[i], f->x, f->y, f->hunger, f->energy, options.bold[i], options.social[i], state->rng[i]);
    }
    double sum_distance = 0, early_distance = 0;
    int follow_frames = 0, give_space_frames = 0;
    for (int frame = 0; frame < seconds * TRIAL_HZ; frame++) {
        float before[ACTOR_COUNT] = {t->fish[BEAR].energy, t->fish[RABBIT].energy};
        forest_tick(&forest, 1.0f / TRIAL_HZ);
        for (int i = 0; i < ACTOR_COUNT; i++)
            if (before[i] < FOREST_RECOVERED_ENERGY && t->fish[i].energy >= FOREST_RECOVERED_ENERGY)
                printf("trial-recovered species=%s sim_ms=%" PRIu64 " energy=%.5f\n",
                       species[i], (uint64_t)(t->clock * 1000), t->fish[i].energy);
        advisor_llm_wait_for_trial();
        if (learning || attribution) {
            float distance = partner_distance(&forest);
            sum_distance += distance;
            if (frame < 10 * TRIAL_HZ) early_distance += distance;
            const land_actor_t *actor = &forest.actors[subject];
            if (actor->last_goal == GOAL_FOLLOW_FRIEND && actor->last_phase == WALK) follow_frames++;
            if (actor->deferred_request) give_space_frames++;
        }
    }
    if (!forest_recorder_close(forest.recorder, t)) return 1;
    if (learning || attribution)
        printf("trial-learning subject=%s mean_distance=%.5f first10_distance=%.5f follow_frames=%d space_frames=%d\n",
               species[subject], sum_distance / (seconds * TRIAL_HZ), early_distance / (10 * TRIAL_HZ),
               follow_frames, give_space_frames);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &t->fish[i];
        trace_memory(&forest, i, "end");
        printf("trial-end species=%s replies=%u eaten=%d hunger=%.4f energy=%.4f\n",
               species[i], forest.actors[i].replies, f->eaten, f->hunger, f->energy);
        if (!forest.actors[i].replies) return 1;
    }
    return advisor_core_damaged() ? 1 : 0;
}

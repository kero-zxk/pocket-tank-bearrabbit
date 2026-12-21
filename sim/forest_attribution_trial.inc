/* Step 8.2 controlled history only. No advisor requests during setup.
 * Use the real interaction state machine, action executor and observation filter.
 * Only the two memories pass into the independently seeded measurement. */
static void trial_step_personal(forest_t *scene, uint32_t ms, bool together) {
    scene->senses.clock = ms / 1000.;
    forest_social_actor_t actors[ACTOR_COUNT];
    social_snapshot(scene, actors);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &scene->senses.fish[i];
        land_actor_t *a = &scene->actors[i];
        forest_plan_t plan = forest_choose_action((forest_decision_input_t){
            .previous = f->goal, .hunger = f->hunger, .energy = f->energy,
            .recovering_energy = a->recovering_energy, .together = together,
            .food = tank_nearest_food(&scene->senses, f, NULL) >= 0, .friend_present = true,
            .alone = forest_interaction_is_alone(&scene->interaction, i, ms),
            .eating = a->eat_left > 0, .resting = a->phase == RESTING,
        });
        step_action(scene, i, 1.f / TRIAL_HZ, plan.goal, plan.motion);
        // The fixture supplies at most one previous meal goal.
        if (f->eaten) f->goal.id = GOAL_COUNT;
    }
}

static bool trial_prepare_attribution(forest_t *base, int subject, char arm) {
    const int peer = 1 - subject;
    const bool meal = arm == 'C' || arm == 'D';
    forest_social_reason_t cause = arm <= 'B' ? FOREST_SOCIAL_TIRED :
                                   arm == 'C' ? FOREST_SOCIAL_HUNGER : FOREST_SOCIAL_WANTS_ALONE;
    const uint32_t end = TRIAL_START_MS, start = end - 1600;
    for (unsigned setup = 1; setup <= 16384; setup++) {
        forest_t scene = *base;
        forest_interaction_t *s = &scene.interaction;
        forest_interaction_init(s, setup);
        fish_t *me = &scene.senses.fish[subject], *other = &scene.senses.fish[peer];
        me->goal.id = ((peer == BEAR) != (arm == 'B')) ? GOAL_INSPECT_REEF : GOAL_VISIT_BUBBLES;
        point_t here = action_target(&scene, subject, me->goal.id, -1, peer);
        me->x = here.x;
        other->x = here.x + (peer == BEAR ? -34 : 34);
        me->y = other->y = here.y;
        // D resumes the same food goal as C, despite leaving to be alone.
        other->goal.id = meal ? GOAL_SEEK_FOOD : GOAL_EXPLORE;
        other->goal.urgency = 8;
        forest_social_actor_t actors[ACTOR_COUNT];
        social_snapshot(&scene, actors);
        forest_social_event_t event = forest_interaction_decide(s, start-450, partner_distance(&scene),
                                                               actors, scene.memories, NULL);
        if (event.kind != FOREST_SOCIAL_INVITE || event.actor != subject) continue;
        for (unsigned frame = 0; frame <= 96; frame++) {
            uint32_t ms = start + frame * 1000 / TRIAL_HZ;
            if (ms == end && cause == FOREST_SOCIAL_TIRED) other->energy = 3.3f;
            if (ms == end && cause == FOREST_SOCIAL_HUNGER) other->hunger = 8.2f;
            social_snapshot(&scene, actors);
            event = forest_interaction_decide(s, ms, partner_distance(&scene), actors, scene.memories, NULL);
            if (!forest_interaction_is_staying(s)) break;
            trial_step_personal(&scene, ms, true);
            event = forest_interaction_after_tick(s, ms, partner_distance(&scene),
                scene.actors[0].joint_play && scene.actors[1].joint_play);
            if (event.kind) break;
        }
        if (event.kind != FOREST_SOCIAL_LEAVE || event.actor != peer ||
            event.reason != cause || event.sim_ms != end) continue;
        printf("fixture-attribution setup=%u subject=%s peer=%s energy=%.3f hunger=%.3f\n",
               setup, species[subject], species[peer], other->energy, other->hunger);
        apply_social_event(&scene, event, partner_distance(&scene));
        if (!scene.attribution[subject].event_id || scene.attribution[peer].event_id) return false;
        unsigned visible_frames = 0, actual_frames = 0;
        forest_cue_t last = CUE_NONE;
        for (unsigned frame = 0; frame < FOREST_ATTRIBUTION_MS * TRIAL_HZ / 1000; frame++) {
            uint32_t ms = end + frame * 1000 / TRIAL_HZ;
            trial_step_personal(&scene, ms, false);
            observe_peer_actions(&scene, ms);
            phase_t p = scene.actors[peer].phase;
            forest_cue_t action = p == RESTING ? CUE_RESTING : p == EATING ? CUE_EATING : CUE_NONE;
            forest_cue_t visible = scene.attribution[subject].cue;
            if (visible) visible_frames++;
            if (action) actual_frames++;
            if (action != last)
                printf("fixture-cue sim_ms=%u action=%s distance=%.3f visible=%d\n",
                       ms, action == CUE_EATING ? "eat" : action == CUE_RESTING ? "rest" : "none",
                       partner_distance(&scene), visible != CUE_NONE);
            last = action;
        }
        observe_peer_actions(&scene, end + FOREST_ATTRIBUTION_MS);
        if (scene.attribution[subject].event_id || scene.memories[peer].count != 1 ||
            scene.memories[subject].count != 1) return false;
        printf("fixture-exposure actual_frames=%u visible_frames=%u\n", actual_frames, visible_frames);
        memcpy(base->memories, scene.memories, sizeof scene.memories);
        base->interaction.id = event.id;
        return true;
    }
    return false;
}

#include "forest_interaction.h"

enum {
    CONTACT_DISTANCE = 56,
    CHECK_MS = 700,
    RESPONSE_DELAY_MS = 450,
    INVITATION_TIMEOUT_MS = 2500,
    STAY_MS = 5000,
    FIRST_EXIT_CHECK_MS = 1600,
    NEXT_INVITE_MS = 6000,
    RETRY_UNANSWERED_MS = 16000,
    REMEMBER_REFUSAL_MS = 24000,
    ALONE_MS = 10000,
    BOTH_OBSERVE = 3,
};

static const forest_social_event_t no_event = {0};

void forest_interaction_init(forest_interaction_t *interaction, uint32_t seed) {
    *interaction = (forest_interaction_t){
        .follow_rng = {(seed * 0x27d4eb2du) | 1u, ((seed + 1u) * 0x165667b1u) | 1u},
        .rng = {(seed * 0x9e3779b9u) | 1u, ((seed + 1u) * 0x85ebca6bu) | 1u},
    };
}

bool forest_interaction_is_staying(const forest_interaction_t *interaction) {
    return interaction->phase == FOREST_SOCIAL_STAYING;
}

bool forest_interaction_is_alone(const forest_interaction_t *interaction, int actor, uint64_t now_ms) {
    return now_ms < interaction->alone_until[actor];
}

static float next_draw(uint32_t *stream) {
    uint32_t rng = *stream;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    *stream = rng;
    return (float)(rng >> 8) / 16777216.0f;
}

static float draw(forest_interaction_t *interaction, int actor) {
    return next_draw(&interaction->rng[actor]);
}

// Separate stream: consulting a model suggestion never changes an offer roll.
float forest_follow_roll(forest_interaction_t *interaction, int actor, bool fresh) {
    uint32_t *stream = &interaction->follow_rng[actor];
    return fresh ? next_draw(stream) : (float)(*stream >> 8) / 16777216.0f;
}

float forest_follow_deferral(float expectation, float sociable) {
    if (expectation >= 0) return 0;
    float chance = -expectation * (.45f - .15f * sociable);
    return chance > .85f ? .85f : chance;
}

static forest_social_reason_t current_need(forest_social_actor_t actor) {
    if (actor.busy) return FOREST_SOCIAL_OCCUPIED;
    if (actor.hunger > FOREST_HUNGER_LIMIT) return FOREST_SOCIAL_HUNGER;
    if (actor.energy <= FOREST_TIRED_LIMIT || (actor.recovering_energy && actor.energy < FOREST_RECOVERED_ENERGY))
        return FOREST_SOCIAL_TIRED;
    return FOREST_SOCIAL_NO_REASON;
}

static bool recently_declined(const forest_memory_t *memory, uint64_t now_ms) {
    for (size_t i = 0; i < forest_memory_count(memory); i++) {
        const forest_memory_entry_t *entry = forest_memory_recent(memory, i);
        if (now_ms - entry->sim_ms >= REMEMBER_REFUSAL_MS) return false;
        if (entry->outcome == FOREST_MEMORY_INVITE_DECLINED && entry->actor_uid == memory->owner_uid)
            return true;
    }
    return false;
}

static forest_social_event_t event_at(const forest_interaction_t *interaction, uint64_t now_ms, int actor,
                                      forest_social_event_kind_t kind, forest_social_reason_t reason,
                                      uint8_t observers) {
    return (forest_social_event_t){
        .kind = kind, .reason = reason, .id = interaction->id, .sim_ms = now_ms,
        .together_ms = forest_interaction_is_staying(interaction) ? now_ms - interaction->accepted_ms : 0,
        .actor = actor, .target = 1 - actor, .observers = observers,
    };
}

static forest_social_event_t finish(forest_interaction_t *interaction, forest_social_event_t event) {
    interaction->phase = FOREST_SOCIAL_FREE;
    // A response to a reverse invitation cannot shorten an unanswered offer's cooldown.
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++)
        if (interaction->invite_after[i] < event.sim_ms + NEXT_INVITE_MS)
            interaction->invite_after[i] = event.sim_ms + NEXT_INVITE_MS;
    if (event.kind == FOREST_SOCIAL_UNANSWERED)
        interaction->invite_after[event.actor] = event.sim_ms + RETRY_UNANSWERED_MS;
    if (event.kind == FOREST_SOCIAL_LEAVE) interaction->alone_until[event.actor] = event.sim_ms + ALONE_MS;
    return event;
}

static forest_social_event_t consider_invite(forest_interaction_t *interaction, uint64_t now_ms, float distance,
                                            const forest_social_actor_t actors[], const forest_memory_t memories[],
                                            forest_invite_probe_t *probes) {
    if (distance > CONTACT_DISTANCE || now_ms < interaction->next_check_ms) return no_event;
    interaction->next_check_ms = now_ms + CHECK_MS;
    int inviter = -1, original = -1;
    float best = 0, original_best = 0;
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) {
        int peer = 1 - i;
        const char *blocked = now_ms < interaction->invite_after[i] ? "cooldown" :
                              current_need(actors[i]) ? "own_need" : actors[i].hobby_focus > 0 ? "playing_alone" :
                              actors[peer].busy ? "peer_busy" : NULL;
        if (probes) {
            probes[i].check = CHECK_INVITE;
            probes[i].blocked = blocked;
        }
        if (blocked) continue;
        if (forest_interaction_is_alone(interaction, i, now_ms) ||
            forest_interaction_is_alone(interaction, peer, now_ms)) {
            if (probes) probes[i].gate = FOREST_SOLO_BLOCK;
            continue;
        }
        if (recently_declined(&memories[i], now_ms)) {
            if (probes) probes[i].gate = FOREST_MEMORY_BLOCK;
            continue;
        }
        // Keep both opening traits. Later observations shift either role's estimate gradually.
        float hesitation = i == 0 ? .13f : .23f;
        float willingness = .20f + .22f * actors[i].sociable + .08f * actors[i].bold - hesitation;
        // Step 8: +1.5 percentage points per 10 known familiarity points (0..100).
        forest_relationship_axis_t familiarity = actors[i].familiarity;
        if (familiarity.known && familiarity.value > 0)
            willingness += .0015f * (familiarity.value > 100 ? 100 : familiarity.value);
        float expectation = forest_peer_expectation(&memories[i], memories[peer].owner_uid, now_ms);
        willingness += .08f * expectation;
        if (willingness < .03f) willingness = .03f;
        if (willingness > .95f) willingness = .95f;
        float before = willingness;
        willingness -= .08f * actors[i].peer_match;
        if (willingness < .03f) willingness = .03f;
        float roll = draw(interaction, i);
        if (before-roll > original_best || (before-roll == original_best && before > roll && i == (int)(interaction->id % 2))) {
            original_best = before-roll;
            original = i;
        }
        if (probes) probes[i] = (forest_invite_probe_t){
            .gate = FOREST_ELIGIBLE, .before_timing = before, .willingness = willingness, .roll = roll, .check = CHECK_INVITE, .sampled = true};
        float margin = willingness - roll;
        if (margin > best || (margin == best && margin > 0 && i == (int)(interaction->id % 2))) {
            best = margin;
            inviter = i;
        }
    }
    if (probes && original >= 0) probes[original].would_invite = true;
    if (inviter < 0) return no_event;
    interaction->id++;
    interaction->inviter = inviter;
    interaction->offered_ms = now_ms;
    interaction->phase = FOREST_SOCIAL_WAITING;
    return event_at(interaction, now_ms, inviter, FOREST_SOCIAL_INVITE, FOREST_SOCIAL_NO_REASON, 0);
}

static forest_social_event_t respond(forest_interaction_t *interaction, uint64_t now_ms, float distance,
                                     const forest_social_actor_t actors[], forest_invite_probe_t *probes) {
    int inviter = interaction->inviter, recipient = 1 - inviter;
    uint64_t elapsed = now_ms - interaction->offered_ms;
    if (elapsed >= INVITATION_TIMEOUT_MS)
        return finish(interaction, event_at(interaction, now_ms, inviter, FOREST_SOCIAL_UNANSWERED,
                                            FOREST_SOCIAL_TIMEOUT, 1u << inviter));
    if (elapsed < RESPONSE_DELAY_MS || distance > CONTACT_DISTANCE || actors[recipient].busy || current_need(actors[inviter]))
        return no_event;

    forest_social_reason_t reason = current_need(actors[recipient]);
    float wants_alone = .06f + .22f * (1 - actors[recipient].sociable);
    float decline = wants_alone + (1 - wants_alone) * actors[recipient].hobby_focus;
    float roll = reason ? 0 : draw(interaction, recipient);
    if (probes) probes[recipient] = (forest_invite_probe_t){
        .check = CHECK_RESPONSE, .sampled = !reason, .roll = roll, .willingness = decline};
    if (!reason && roll < decline)
        reason = roll < wants_alone ? FOREST_SOCIAL_WANTS_ALONE : FOREST_SOCIAL_HOBBY;
    if (reason)
        return finish(interaction, event_at(interaction, now_ms, recipient, FOREST_SOCIAL_DECLINE, reason, BOTH_OBSERVE));

    interaction->phase = FOREST_SOCIAL_STAYING;
    interaction->accepted_ms = now_ms;
    interaction->next_check_ms = now_ms + FIRST_EXIT_CHECK_MS;
    return event_at(interaction, now_ms, recipient, FOREST_SOCIAL_ACCEPT, FOREST_SOCIAL_NO_REASON, 0);
}

static forest_social_event_t consider_exit(forest_interaction_t *interaction, uint64_t now_ms,
                                           const forest_social_actor_t actors[], forest_invite_probe_t *probes) {
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) {
        forest_social_reason_t reason = current_need(actors[i]);
        if (reason && probes) probes[i].check = CHECK_EXIT;
        if (reason == FOREST_SOCIAL_OCCUPIED)
            return finish(interaction, event_at(interaction, now_ms, i, FOREST_SOCIAL_INTERRUPTED,
                                                reason, actors[1 - i].busy ? 0 : 1u << (1 - i)));
        if (reason)
            return finish(interaction, event_at(interaction, now_ms, i, FOREST_SOCIAL_LEAVE, reason, BOTH_OBSERVE));
    }
    if (now_ms < interaction->next_check_ms || now_ms - interaction->accepted_ms >= STAY_MS) return no_event;
    interaction->next_check_ms = now_ms + CHECK_MS;
    int leaver = -1;
    float best = 0;
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) {
        float wants_alone = (.12f + .025f * actors[i].bored) * (1 - actors[i].sociable);
        float roll = draw(interaction, i);
        if (probes) probes[i] = (forest_invite_probe_t){
            .check = CHECK_EXIT, .sampled = true, .roll = roll, .willingness = wants_alone};
        float margin = wants_alone - roll;
        if (margin > best) {
            best = margin;
            leaver = i;
        }
    }
    if (leaver < 0) return no_event;
    return finish(interaction, event_at(interaction, now_ms, leaver, FOREST_SOCIAL_LEAVE,
                                        FOREST_SOCIAL_WANTS_ALONE, BOTH_OBSERVE));
}

forest_social_event_t forest_interaction_decide(forest_interaction_t *interaction, uint64_t now_ms, float distance,
                                               const forest_social_actor_t actors[FOREST_SOCIAL_ACTORS],
                                               const forest_memory_t memories[FOREST_SOCIAL_ACTORS],
                                               forest_invite_probe_t *probes) {
    if (probes)
        for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) probes[i] = (forest_invite_probe_t){0};
    if (interaction->phase == FOREST_SOCIAL_WAITING) return respond(interaction, now_ms, distance, actors, probes);
    if (forest_interaction_is_staying(interaction)) return consider_exit(interaction, now_ms, actors, probes);
    return consider_invite(interaction, now_ms, distance, actors, memories, probes);
}

forest_social_event_t forest_interaction_after_tick(forest_interaction_t *interaction, uint64_t now_ms,
                                                   float distance, bool held) {
    if (!forest_interaction_is_staying(interaction)) return no_event;
    int inviter = interaction->inviter;
    if (!held || distance > CONTACT_DISTANCE)
        return finish(interaction, event_at(interaction, now_ms, inviter, FOREST_SOCIAL_INTERRUPTED,
                                           held ? FOREST_SOCIAL_SEPARATED : FOREST_SOCIAL_NOT_EXECUTED,
                                           held ? BOTH_OBSERVE : 0));
    if (now_ms - interaction->accepted_ms < STAY_MS) return no_event;
    return finish(interaction, event_at(interaction, now_ms, inviter, FOREST_SOCIAL_COMPLETED,
                                        FOREST_SOCIAL_NO_REASON, BOTH_OBSERVE));
}

forest_social_record_t forest_interaction_record(forest_social_event_t event, forest_memory_t memories[FOREST_SOCIAL_ACTORS],
                                                 forest_relationships_t *relationships) {
    forest_social_record_t record = {0};
    uint8_t outcome;
    switch (event.kind) {
    case FOREST_SOCIAL_DECLINE: outcome = FOREST_MEMORY_INVITE_DECLINED; break;
    case FOREST_SOCIAL_UNANSWERED: outcome = FOREST_MEMORY_INVITE_UNANSWERED; break;
    case FOREST_SOCIAL_COMPLETED: outcome = FOREST_MEMORY_ACTIVITY_COMPLETED; break;
    case FOREST_SOCIAL_LEAVE:
    case FOREST_SOCIAL_INTERRUPTED: outcome = FOREST_MEMORY_ACTIVITY_INTERRUPTED; break;
    default: return record;
    }

    int actor = event.kind == FOREST_SOCIAL_DECLINE ? event.target : event.actor;
    forest_memory_entry_t entry = {
        .event_id = event.id, .sim_ms = event.sim_ms, .outcome = outcome,
        .actor_uid = memories[actor].owner_uid, .target_uid = memories[1 - actor].owner_uid,
    };
    for (int i = 0; i < FOREST_SOCIAL_ACTORS; i++) {
        if (!(event.observers & (1u << i))) continue;
        entry.peer_left = event.kind == FOREST_SOCIAL_LEAVE && event.actor != i;
        record.remembered[i] = forest_memory_record_outcome(&memories[i], entry);
        if (!record.remembered[i] || event.kind != FOREST_SOCIAL_COMPLETED) continue;

        uint32_t from = memories[i].owner_uid, to = memories[1 - i].owner_uid;
        const forest_relationship_t *relationship = forest_relationship_get(relationships, from, to);
        if (!relationship || !relationship->axes.familiarity.known) continue;
        forest_relationship_effect_t effect = {.event_id = event.id, .from_uid = from, .to_uid = to, .familiarity_delta = 1};
        forest_relationship_change_t applied;
        if (forest_relationship_apply(relationships, effect, &applied)) record.familiarity_delta[i] = applied.familiarity_delta;
    }
    return record;
}

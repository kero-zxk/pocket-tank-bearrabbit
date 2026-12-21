#include "forest_interaction.h"
#include "forest_attribution.h"
#include <assert.h>
#include <stdio.h>

enum { FIRST = 0, SECOND = 1, FIRST_UID = 17, SECOND_UID = 42 };

typedef struct {
    forest_interaction_t interaction;
    forest_relationships_t relationships;
    forest_memory_t memories[FOREST_SOCIAL_ACTORS];
    forest_social_actor_t actors[FOREST_SOCIAL_ACTORS];
} fixture_t;

static void setup(fixture_t *fixture, uint32_t seed) {
    *fixture = (fixture_t){
        .actors = {{.hunger = 5, .energy = 7, .bold = .9f, .sociable = .2f},
                   {.hunger = 5, .energy = 7, .bold = .2f, .sociable = .9f}},
    };
    forest_interaction_init(&fixture->interaction, seed);
    forest_memory_init(&fixture->memories[FIRST], FIRST_UID);
    forest_memory_init(&fixture->memories[SECOND], SECOND_UID);
    const forest_relationship_axes_t opening[] = {
        {.familiarity = {.min = 0, .max = 100, .value = 10, .known = true}}, {0},
    };
    assert(forest_relationships_init(&fixture->relationships, FIRST_UID, SECOND_UID, opening));
}

static forest_social_event_t decide(fixture_t *fixture, uint64_t ms, float distance) {
    return forest_interaction_decide(&fixture->interaction, ms, distance, fixture->actors, fixture->memories, NULL);
}

static forest_social_event_t invite(fixture_t *fixture) {
    for (uint64_t ms = 0; ms < 30000; ms += 700) {
        forest_social_event_t event = decide(fixture, ms, 34);
        if (event.kind == FOREST_SOCIAL_INVITE) return event;
    }
    assert(!"Expected a spontaneous invite");
    return (forest_social_event_t){0};
}

static forest_social_record_t record(fixture_t *fixture, forest_social_event_t event) {
    return forest_interaction_record(event, fixture->memories, &fixture->relationships);
}

static void either_actor_can_start_and_proximity_is_not_an_outcome(void) {
    bool invited[FOREST_SOCIAL_ACTORS] = {false};
    for (uint32_t seed = 1; seed <= 32; seed++) {
        fixture_t fixture;
        setup(&fixture, seed);
        assert(decide(&fixture, 0, 120).kind == FOREST_SOCIAL_NO_EVENT);
        forest_social_event_t event = invite(&fixture);
        invited[event.actor] = true;
        record(&fixture, event);
        assert(forest_memory_count(&fixture.memories[FIRST]) == 0);
        assert(forest_memory_count(&fixture.memories[SECOND]) == 0);
    }
    assert(invited[FIRST] && invited[SECOND]);
}

static void records_refusal_and_timeout_differently(void) {
    fixture_t fixture;
    setup(&fixture, 1);
    forest_social_event_t sent = invite(&fixture);
    fixture.actors[sent.target].hunger = 9;
    forest_social_event_t declined = decide(&fixture, sent.sim_ms + 600, 34);
    assert(declined.kind == FOREST_SOCIAL_DECLINE && declined.reason == FOREST_SOCIAL_HUNGER);
    assert(declined.id == sent.id && declined.actor == sent.target);
    forest_social_record_t result = record(&fixture, declined);
    assert(result.remembered[FIRST] && result.remembered[SECOND]);
    assert(!record(&fixture, declined).remembered[FIRST]);
    const forest_memory_entry_t *memory = forest_memory_recent(&fixture.memories[sent.actor], 0);
    assert(memory && memory->outcome == FOREST_MEMORY_INVITE_DECLINED);
    assert(memory->actor_uid == fixture.memories[sent.actor].owner_uid);
    assert(forest_relationship_get(&fixture.relationships, FIRST_UID, SECOND_UID)->axes.familiarity.value == 10);
    // Seeing a meal softens the inference but cannot waive the refusal.
    forest_attribution_t observer = {0}, other = {0};
    forest_memory_t *mine = &fixture.memories[sent.actor];
    assert(forest_attribution_begin(&observer, mine));
    assert(!forest_attribution_begin(&other, &fixture.memories[sent.target]));
    assert(!forest_attribution_observe(&observer, mine, declined.sim_ms, CUE_EATING));
    assert(forest_attribution_observe(&observer, mine, declined.sim_ms + 600, CUE_EATING));
    float score = forest_peer_expectation(mine, memory->target_uid, declined.sim_ms + 600);
    assert(score > -.18f && score < -.17f && mine->count == 1);
    // The other actor is still hungry, so only the recently refused actor could initiate.
    for (uint64_t elapsed = 7000; elapsed < 24000; elapsed += 700)
        assert(decide(&fixture, declined.sim_ms + elapsed, 34).kind == FOREST_SOCIAL_NO_EVENT);
    uint32_t retried = 0;
    for (uint64_t elapsed = 24000; elapsed < 54000 && !retried; elapsed += 700) {
        forest_social_event_t retry = decide(&fixture, declined.sim_ms + elapsed, 34);
        if (retry.kind == FOREST_SOCIAL_INVITE && retry.actor == sent.actor) retried = retry.id;
    }
    assert(retried > declined.id);

    setup(&fixture, 1);
    sent = invite(&fixture);
    fixture.actors[sent.target].busy = true;
    assert(decide(&fixture, sent.sim_ms + 600, 34).kind == FOREST_SOCIAL_NO_EVENT);
    forest_social_event_t timeout = decide(&fixture, sent.sim_ms + 2600, 34);
    assert(timeout.kind == FOREST_SOCIAL_UNANSWERED && timeout.id == sent.id);
    result = record(&fixture, timeout);
    assert(result.remembered[sent.actor] && !result.remembered[sent.target]);
    memory = forest_memory_recent(&fixture.memories[sent.actor], 0);
    assert(memory && memory->outcome == FOREST_MEMORY_INVITE_UNANSWERED);

    // A declines B's reverse invitation before A's own 16 second timeout expires.
    fixture.actors[sent.target].busy = false;
    fixture.actors[sent.actor].hunger = 9;
    fixture.interaction.rng[sent.target] = 1; // eligible peer draws below the offer threshold
    forest_social_event_t reverse = decide(&fixture, timeout.sim_ms + 6100, 34);
    assert(reverse.kind == FOREST_SOCIAL_INVITE && reverse.actor == sent.target);
    assert(decide(&fixture, timeout.sim_ms + 6700, 34).kind == FOREST_SOCIAL_DECLINE);
    assert(fixture.interaction.invite_after[sent.actor] == timeout.sim_ms + 16000);
}

static forest_social_event_t reach_agreement(fixture_t *fixture) {
    for (uint32_t seed = 1; seed <= 32; seed++) {
        setup(fixture, seed);
        forest_social_event_t sent = invite(fixture);
        forest_social_event_t reply = decide(fixture, sent.sim_ms + 600, 34);
        if (reply.kind == FOREST_SOCIAL_ACCEPT) return reply;
    }
    assert(!"Expected acceptance");
    return (forest_social_event_t){0};
}

static void confirms_actual_company_and_records_an_early_exit_once(void) {
    fixture_t fixture;
    forest_social_event_t accepted = reach_agreement(&fixture);
    record(&fixture, accepted);
    assert(forest_memory_count(&fixture.memories[FIRST]) == 0);
    assert(forest_interaction_is_staying(&fixture.interaction));
    for (uint64_t elapsed = 20; elapsed < 5000; elapsed += 20)
        assert(forest_interaction_after_tick(&fixture.interaction, accepted.sim_ms + elapsed, 34, true).kind ==
               FOREST_SOCIAL_NO_EVENT);
    forest_social_event_t completed = forest_interaction_after_tick(&fixture.interaction, accepted.sim_ms + 5000, 34, true);
    assert(completed.kind == FOREST_SOCIAL_COMPLETED && completed.id == accepted.id);
    forest_social_record_t result = record(&fixture, completed);
    assert(result.remembered[FIRST] && result.remembered[SECOND]);
    assert(result.familiarity_delta[FIRST] == 1 && result.familiarity_delta[SECOND] == 0);
    assert(!record(&fixture, completed).remembered[FIRST]);
    assert(forest_relationship_get(&fixture.relationships, FIRST_UID, SECOND_UID)->axes.familiarity.value == 11);
    assert(!forest_interaction_is_staying(&fixture.interaction));

    accepted = reach_agreement(&fixture);
    fixture.actors[accepted.actor].energy = 2;
    forest_social_event_t left = decide(&fixture, accepted.sim_ms + 20, 34);
    assert(left.kind == FOREST_SOCIAL_LEAVE && left.reason == FOREST_SOCIAL_TIRED);
    assert(left.actor == accepted.actor && left.id == accepted.id);
    assert(forest_interaction_is_alone(&fixture.interaction, left.actor, left.sim_ms));
    assert(forest_interaction_is_alone(&fixture.interaction, left.actor, left.sim_ms + 9999));
    assert(!forest_interaction_is_alone(&fixture.interaction, left.actor, left.sim_ms + 10000));
    assert(!forest_interaction_is_staying(&fixture.interaction));
    assert(decide(&fixture, left.sim_ms + 8000, 34).kind == FOREST_SOCIAL_NO_EVENT);
    result = record(&fixture, left);
    assert(result.remembered[FIRST] && result.remembered[SECOND]);
    assert(forest_memory_recent(&fixture.memories[FIRST], 0)->outcome == FOREST_MEMORY_ACTIVITY_INTERRUPTED);
    assert(forest_relationship_get(&fixture.relationships, FIRST_UID, SECOND_UID)->axes.familiarity.value == 10);

    accepted = reach_agreement(&fixture);
    forest_social_event_t interrupted = forest_interaction_after_tick(&fixture.interaction, accepted.sim_ms + 5000, 34, false);
    assert(interrupted.kind == FOREST_SOCIAL_INTERRUPTED && interrupted.id == accepted.id);
    assert(!forest_interaction_is_staying(&fixture.interaction));
}

static void familiarity_only_changes_initiation(void) {
    int extra = 0;
    for (unsigned seed = 1; seed <= 128; seed++) {
        fixture_t low, high, unknown;
        setup(&low, seed);
        low.actors[SECOND].hunger = 9; // isolate the first actor's draw
        high = unknown = low;
        low.actors[FIRST].familiarity = (forest_relationship_axis_t){0, 100, 0, true};
        high.actors[FIRST].familiarity = (forest_relationship_axis_t){0, 100, 100, true};
        unknown.actors[FIRST].familiarity = (forest_relationship_axis_t){0, 100, 100, false};
        forest_social_event_t a = decide(&low, 0, 34), b = decide(&high, 0, 34);
        assert(a.kind == decide(&unknown, 0, 34).kind);
        assert(low.interaction.rng[FIRST] == high.interaction.rng[FIRST]);
        assert(!a.kind || b.kind);
        if (!a.kind && b.kind) extra++;
        if (a.kind) {
            low.actors[SECOND].hunger = high.actors[SECOND].hunger = 5;
            high.actors[SECOND].familiarity = high.actors[FIRST].familiarity;
            assert(decide(&low, 450, 34).kind == decide(&high, 450, 34).kind);
        }
    }
    assert(extra > 0);
}

static void experience_uses_only_observed_exits(void) {
    for (int leaver = 0; leaver < 2; leaver++) {
        fixture_t f;
        setup(&f, 42);
        uint32_t first_rng = f.interaction.rng[leaver];
        float roll = forest_follow_roll(&f.interaction, leaver, true);
        for (int i = 0; i < 120; i++)
            assert(forest_follow_roll(&f.interaction, leaver, false) == roll);
        assert(first_rng == f.interaction.rng[leaver]);
        int observer = 1 - leaver;
        uint32_t peer = f.memories[leaver].owner_uid;
        forest_social_event_t e = {.actor=leaver, .target=observer, .id=1, .observers=3,
            .kind=FOREST_SOCIAL_LEAVE, .reason=FOREST_SOCIAL_TIRED};
        fixture_t voluntary = f;
        record(&f, e);
        e.reason = FOREST_SOCIAL_WANTS_ALONE;
        record(&voluntary, e);
        float score = forest_peer_expectation(&f.memories[observer], peer, 0);
        assert(score == -1 && forest_peer_expectation(&voluntary.memories[observer], peer, 0) == score);
        assert(forest_peer_expectation(&f.memories[leaver], f.memories[observer].owner_uid, 0) == 0);
        assert(forest_follow_deferral(score, f.actors[observer].sociable) > 0);
        assert(forest_follow_deferral(0, f.actors[observer].sociable) == 0);
        assert(forest_follow_deferral(-3, 0) < 1);
        e.id++;
        e.observers = 1u << leaver;
        record(&f, e);
        assert(forest_memory_count(&f.memories[observer]) == 1);
        e.id++;
        e.observers = 3;
        e.kind = FOREST_SOCIAL_INTERRUPTED;
        record(&f, e);
        assert(forest_peer_expectation(&f.memories[observer], peer, 0) == score);
        e.id++;
        e.kind = FOREST_SOCIAL_UNANSWERED;
        e.actor = observer;
        e.target = leaver;
        e.observers = 1u << observer;
        record(&f, e);
        assert(forest_peer_expectation(&f.memories[observer], peer, 0) == score);
    }
}

int main(void) {
    experience_uses_only_observed_exits();
    familiarity_only_changes_initiation();
    either_actor_can_start_and_proximity_is_not_an_outcome();
    records_refusal_and_timeout_differently();
    confirms_actual_company_and_records_an_early_exit_once();
    puts("Forest interaction: autonomous offers, refusal, timeout, observed completion and unilateral exit pass");
    printf("Interaction state: %zu bytes\n", sizeof(forest_interaction_t));
    return 0;
}

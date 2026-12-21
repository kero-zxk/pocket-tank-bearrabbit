#include "forest_history.h"
#include <assert.h>
#include <stdio.h>

enum { BEAR_UID = 17, RABBIT_UID = 42, OTHER_UID = 65 };

/* These are unit-test outcomes, never events fed into the simulator. */
static void remembers_only_observed_outcomes(void) {
    forest_memory_t bear, rabbit;
    forest_memory_init(&bear, BEAR_UID);
    forest_memory_init(&rabbit, RABBIT_UID);
    assert(forest_memory_count(&bear) == 0 && forest_memory_count(&rabbit) == 0);
    assert(!forest_memory_recent(&rabbit, 0));

    forest_memory_entry_t outcome = {
        .event_id = 1, .sim_ms = 480, .actor_uid = RABBIT_UID, .target_uid = BEAR_UID,
    };
    /* A thought or a still-pending invitation has no resolved result. */
    assert(!forest_memory_record_outcome(&rabbit, outcome));
    outcome.outcome = UINT8_MAX;
    assert(!forest_memory_record_outcome(&rabbit, outcome));
    assert(!forest_memory_recent(&rabbit, 0));

    outcome.outcome = FOREST_MEMORY_INVITE_UNANSWERED;
    assert(forest_memory_record_outcome(&rabbit, outcome));
    assert(!forest_memory_record_outcome(&bear, outcome));
    assert(!forest_memory_record_outcome(&rabbit, outcome));
    assert(forest_memory_count(&bear) == 0 && forest_memory_count(&rabbit) == 1);
    const forest_memory_entry_t *unanswered = forest_memory_recent(&rabbit, 0);
    assert(unanswered && unanswered->outcome == FOREST_MEMORY_INVITE_UNANSWERED);

    outcome.event_id = 3;
    outcome.sim_ms = 930;
    outcome.outcome = FOREST_MEMORY_INVITE_DECLINED;
    assert(forest_memory_record_outcome(&rabbit, outcome));
    assert(forest_memory_record_outcome(&bear, outcome));
    const forest_memory_entry_t *declined = forest_memory_for_partner(&bear, RABBIT_UID, 0);
    assert(declined && declined->event_id == 3 && declined->outcome == FOREST_MEMORY_INVITE_DECLINED);
    assert(declined->sim_ms == 930 && declined->actor_uid == RABBIT_UID && declined->target_uid == BEAR_UID);
    const forest_memory_entry_t *previous = forest_memory_for_partner(&rabbit, BEAR_UID, 1);
    assert(previous && previous->event_id == 1 && previous->outcome == FOREST_MEMORY_INVITE_UNANSWERED);
    assert(!forest_memory_for_partner(&rabbit, BEAR_UID, 2));
    assert(!forest_memory_for_partner(&rabbit, RABBIT_UID, 0));
    assert(!forest_memory_for_partner(&rabbit, OTHER_UID, 0));
}

static void rejects_invalid_or_out_of_order_events(void) {
    forest_memory_t bear, other;
    forest_memory_init(&bear, BEAR_UID);
    forest_memory_init(&other, OTHER_UID);
    forest_memory_entry_t outcome = {
        .event_id = 0, .sim_ms = 500, .actor_uid = BEAR_UID, .target_uid = RABBIT_UID,
        .outcome = FOREST_MEMORY_ACTIVITY_COMPLETED,
    };
    assert(!forest_memory_record_outcome(&bear, outcome));
    outcome.event_id = 2;
    outcome.target_uid = 0;
    assert(!forest_memory_record_outcome(&bear, outcome));
    outcome.target_uid = BEAR_UID;
    assert(!forest_memory_record_outcome(&bear, outcome));
    outcome.target_uid = RABBIT_UID;
    assert(!forest_memory_record_outcome(&other, outcome));
    assert(forest_memory_record_outcome(&bear, outcome));

    outcome.event_id = 1;
    assert(!forest_memory_record_outcome(&bear, outcome));
    outcome.event_id = 3;
    outcome.sim_ms = 499;
    assert(!forest_memory_record_outcome(&bear, outcome));
    outcome.sim_ms = 500;
    assert(forest_memory_record_outcome(&bear, outcome));
    assert(forest_memory_count(&bear) == 2 && forest_memory_count(&other) == 0);
}

static void evicts_only_the_oldest_memory_of_the_owner(void) {
    forest_memory_t bear, rabbit;
    forest_memory_init(&bear, BEAR_UID);
    forest_memory_init(&rabbit, RABBIT_UID);
    forest_memory_entry_t outcome = {
        .event_id = 1, .sim_ms = 1, .actor_uid = BEAR_UID, .target_uid = RABBIT_UID,
        .outcome = FOREST_MEMORY_ACTIVITY_COMPLETED,
    };
    assert(forest_memory_record_outcome(&rabbit, outcome));
    const uint32_t total = 3 * FOREST_MEMORY_CAPACITY + 1;
    for (uint32_t id = 1; id <= total; id++) {
        outcome.event_id = id;
        outcome.sim_ms = id;
        outcome.target_uid = id % 2 ? RABBIT_UID : OTHER_UID;
        assert(forest_memory_record_outcome(&bear, outcome));
    }
    assert(forest_memory_count(&bear) == FOREST_MEMORY_CAPACITY);
    for (size_t offset = 0; offset < FOREST_MEMORY_CAPACITY; offset++) {
        const forest_memory_entry_t *recent = forest_memory_recent(&bear, offset);
        assert(recent && recent->event_id == total - offset);
    }
    assert(!forest_memory_recent(&bear, FOREST_MEMORY_CAPACITY));
    const forest_memory_entry_t *second_for_rabbit = forest_memory_for_partner(&bear, RABBIT_UID, 1);
    assert(second_for_rabbit && second_for_rabbit->event_id == total - 2);
    assert(!forest_memory_for_partner(&bear, RABBIT_UID, FOREST_MEMORY_CAPACITY / 2));

    /* An old event cannot reappear even after its old slot was overwritten. */
    outcome.event_id = 1;
    outcome.sim_ms = total + 1;
    assert(!forest_memory_record_outcome(&bear, outcome));
    assert(forest_memory_count(&rabbit) == 1 && forest_memory_recent(&rabbit, 0)->event_id == 1);
}

static void experience_is_personal_and_fades(void) {
    forest_memory_t m;
    forest_memory_init(&m, RABBIT_UID);
    assert(forest_peer_expectation(&m, BEAR_UID, 0) == 0);
    forest_memory_entry_t e = {.event_id=1, .sim_ms=1000, .actor_uid=BEAR_UID, .target_uid=RABBIT_UID,
        .outcome=FOREST_MEMORY_ACTIVITY_INTERRUPTED, .peer_left=true};
    assert(forest_memory_record_outcome(&m, e));
    assert(forest_peer_expectation(&m, OTHER_UID, 1000) == 0);
    assert(forest_peer_expectation(&m, BEAR_UID, 999) == 0);
    assert(forest_peer_expectation(&m, BEAR_UID, 1000) == -1);
    assert(forest_peer_expectation(&m, BEAR_UID, 61000) == -.5f);
    assert(forest_peer_expectation(&m, BEAR_UID, 121000) == 0);
    e.event_id++; e.sim_ms += 1000;
    assert(forest_memory_record_outcome(&m, e));
    float after_two = forest_peer_expectation(&m, BEAR_UID, 3000);
    assert(after_two < -1);
    e.peer_left = false;
    e.event_id++; e.sim_ms += 1000;
    assert(forest_memory_record_outcome(&m, e)); // generic interruption
    assert(forest_peer_expectation(&m, BEAR_UID, 3000) == after_two);
    e.outcome = FOREST_MEMORY_INVITE_DECLINED; // I declined their offer
    e.event_id++;
    assert(forest_memory_record_outcome(&m, e));
    float repaired = forest_peer_expectation(&m, BEAR_UID, 3000);
    assert(repaired > after_two && repaired < 0);
    e.outcome = FOREST_MEMORY_ACTIVITY_COMPLETED;
    for (int i=0; i<10; i++) {
        e.event_id++;
        assert(forest_memory_record_outcome(&m, e));
    }
    assert(forest_peer_expectation(&m, BEAR_UID, 3000) == 3);
    assert(forest_peer_expectation(&m, BEAR_UID, 123000) == 0);
}

int main(void) {
    experience_is_personal_and_fades();
    remembers_only_observed_outcomes();
    rejects_invalid_or_out_of_order_events();
    evicts_only_the_oldest_memory_of_the_owner();
    puts("Forest memory: empty opening, observed outcomes, independent eviction, and queries pass");
    printf("Forest memory: %zu bytes per entry, %zu bytes for both roles\n",
           sizeof(forest_memory_entry_t), 2 * sizeof(forest_memory_t));
    return 0;
}

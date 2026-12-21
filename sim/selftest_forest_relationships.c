#include "forest_history.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

int main(void) {
    enum { BEAR_UID = 17, RABBIT_UID = 42 };
    const forest_relationship_axes_t opening[FOREST_RELATIONSHIP_COUNT] = {
        {
            .familiarity = {.min = 0, .max = 100, .value = 12, .known = true},
            .trust = {.min = -100, .max = 100, .value = -20, .known = true},
        },
        {
            .familiarity = {.min = 0, .max = 100},
            .trust = {.min = -100, .max = 100, .value = 70, .known = true},
        },
    };
    forest_relationships_t relationships;
    assert(forest_relationships_init(&relationships, BEAR_UID, RABBIT_UID, opening));
    const forest_relationship_t *bear = forest_relationship_get(&relationships, BEAR_UID, RABBIT_UID);
    const forest_relationship_t *rabbit = forest_relationship_get(&relationships, RABBIT_UID, BEAR_UID);
    assert(bear && rabbit && bear != rabbit);
    assert(bear->axes.familiarity.known && bear->axes.familiarity.value == 12);
    assert(!rabbit->axes.familiarity.known && rabbit->axes.trust.value == 70);
    assert(!forest_relationship_get(&relationships, BEAR_UID, BEAR_UID));

    forest_relationship_effect_t effect = {
        .event_id = 7, .from_uid = BEAR_UID, .to_uid = RABBIT_UID, .familiarity_delta = 4, .trust_delta = 5,
    };
    forest_relationship_change_t applied;
    assert(forest_relationship_apply(&relationships, effect, &applied));
    assert(applied.familiarity_delta == 4 && applied.trust_delta == 5);
    assert(bear->axes.familiarity.value == 16 && bear->axes.trust.value == -15);
    assert(rabbit->axes.trust.value == 70);
    assert(!forest_relationship_apply(&relationships, effect, &applied));
    assert(bear->axes.familiarity.value == 16 && bear->axes.trust.value == -15);

    /* The same event can affect a different direction once. */
    effect = (forest_relationship_effect_t){.event_id = 7, .from_uid = RABBIT_UID, .to_uid = BEAR_UID, .trust_delta = -3};
    assert(forest_relationship_apply(&relationships, effect, &applied));
    assert(rabbit->axes.trust.value == 67 && bear->axes.trust.value == -15);
    effect.event_id = 8;
    effect.familiarity_delta = 1;
    assert(!forest_relationship_apply(&relationships, effect, &applied));
    assert(!rabbit->axes.familiarity.known && rabbit->axes.trust.value == 67);
    assert(rabbit->last_event_id == 7);

    effect = (forest_relationship_effect_t){
        .event_id = 8, .from_uid = BEAR_UID, .to_uid = RABBIT_UID,
        .familiarity_delta = INT16_MAX, .trust_delta = INT16_MIN,
    };
    assert(forest_relationship_apply(&relationships, effect, &applied));
    assert(bear->axes.familiarity.value == 100 && bear->axes.trust.value == -100);
    assert(applied.familiarity_delta == 84 && applied.trust_delta == -85);
    effect.event_id = 6;
    assert(!forest_relationship_apply(&relationships, effect, &applied));
    effect.event_id = 9;
    effect.familiarity_delta = 0;
    effect.trust_delta = 0;
    assert(forest_relationship_apply(&relationships, effect, &applied));
    assert(bear->last_event_id == 9 && applied.familiarity_delta == 0 && applied.trust_delta == 0);

    puts("Forest relationships: independent directions, one application per event, unset values and bounds pass");
    printf("Directed relationship state: %zu bytes\n", sizeof relationships);
    return 0;
}

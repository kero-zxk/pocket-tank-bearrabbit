#include "forest_history.h"
#include "forest_attribution.h"

static bool axis_valid(forest_relationship_axis_t axis) {
    return axis.min <= axis.max && (!axis.known || (axis.value >= axis.min && axis.value <= axis.max));
}

bool forest_relationships_init(forest_relationships_t *relationships, uint32_t first, uint32_t second,
                               const forest_relationship_axes_t opening[FOREST_RELATIONSHIP_COUNT]) {
    if (!first || !second || first == second) return false;
    for (int i = 0; i < FOREST_RELATIONSHIP_COUNT; i++)
        if (!axis_valid(opening[i].familiarity) || !axis_valid(opening[i].trust)) return false;

    *relationships = (forest_relationships_t){.directions = {
        {.from_uid = first, .to_uid = second, .axes = opening[0]},
        {.from_uid = second, .to_uid = first, .axes = opening[1]},
    }};
    return true;
}

static int direction_index(const forest_relationships_t *relationships, uint32_t from, uint32_t to) {
    for (int i = 0; i < FOREST_RELATIONSHIP_COUNT; i++) {
        const forest_relationship_t *relationship = &relationships->directions[i];
        if (relationship->from_uid == from && relationship->to_uid == to) return i;
    }
    return -1;
}

const forest_relationship_t *forest_relationship_get(const forest_relationships_t *relationships,
                                                     uint32_t from, uint32_t to) {
    int index = direction_index(relationships, from, to);
    return index >= 0 ? &relationships->directions[index] : NULL;
}

static int32_t apply_axis(forest_relationship_axis_t *axis, int16_t delta) {
    if (!axis->known) return 0;
    const int32_t old = axis->value;
    int32_t value = old + delta;
    if (value < axis->min) value = axis->min;
    if (value > axis->max) value = axis->max;
    axis->value = (int16_t)value;
    return value - old;
}

bool forest_relationship_apply(forest_relationships_t *relationships, forest_relationship_effect_t effect,
                               forest_relationship_change_t *applied) {
    int index = direction_index(relationships, effect.from_uid, effect.to_uid);
    if (index < 0) return false;

    forest_relationship_t *relationship = &relationships->directions[index];
    if (effect.event_id <= relationship->last_event_id) return false;
    forest_relationship_axes_t *axes = &relationship->axes;
    if ((!axes->familiarity.known && effect.familiarity_delta) || (!axes->trust.known && effect.trust_delta))
        return false;

    forest_relationship_change_t change = {
        .familiarity_delta = apply_axis(&axes->familiarity, effect.familiarity_delta),
        .trust_delta = apply_axis(&axes->trust, effect.trust_delta),
    };
    relationship->last_event_id = effect.event_id;
    if (applied) *applied = change;
    return true;
}

void forest_memory_init(forest_memory_t *memory, uint32_t owner_uid) {
    *memory = (forest_memory_t){.owner_uid = owner_uid};
}

size_t forest_memory_count(const forest_memory_t *memory) {
    return memory->count;
}

const forest_memory_entry_t *forest_memory_recent(const forest_memory_t *memory, size_t offset) {
    if (offset >= memory->count) return NULL;
    size_t index = (memory->next + FOREST_MEMORY_CAPACITY - 1 - offset) % FOREST_MEMORY_CAPACITY;
    return &memory->entries[index];
}

const forest_memory_entry_t *forest_memory_for_partner(const forest_memory_t *memory,
                                                      uint32_t partner_uid, size_t offset) {
    if (!partner_uid || partner_uid == memory->owner_uid) return NULL;
    for (size_t i = 0; i < memory->count; i++) {
        const forest_memory_entry_t *entry = forest_memory_recent(memory, i);
        if (entry->actor_uid != partner_uid && entry->target_uid != partner_uid) continue;
        if (offset == 0) return entry;
        offset--;
    }
    return NULL;
}

bool forest_memory_record_outcome(forest_memory_t *memory, forest_memory_entry_t entry) {
    if (!entry.event_id || !entry.actor_uid || !entry.target_uid || entry.actor_uid == entry.target_uid)
        return false;
    if (entry.outcome == FOREST_MEMORY_NO_OUTCOME || entry.outcome >= FOREST_MEMORY_OUTCOME_COUNT)
        return false;
    if (memory->owner_uid != entry.actor_uid && memory->owner_uid != entry.target_uid) return false;
    if (entry.outcome == FOREST_MEMORY_INVITE_UNANSWERED && memory->owner_uid != entry.actor_uid) return false;

    const forest_memory_entry_t *newest = forest_memory_recent(memory, 0);
    if (newest && (entry.event_id <= newest->event_id || entry.sim_ms < newest->sim_ms)) return false;

    entry.prior_social = entry.seen_cues = 0;
    memory->entries[memory->next] = entry;
    memory->next = (memory->next + 1) % FOREST_MEMORY_CAPACITY;
    if (memory->count < FOREST_MEMORY_CAPACITY) memory->count++;
    return true;
}

float forest_peer_expectation(const forest_memory_t *memory, uint32_t peer_uid, uint64_t now_ms) {
    // A subjective reading of contact, not peer trust or a fact about intent.
    enum { WINDOW_MS = 120000 };
    float score = 0;
    for (size_t i = 0; i < forest_memory_count(memory); i++) {
        const forest_memory_entry_t *e = forest_memory_recent(memory, i);
        if (now_ms < e->sim_ms) continue;
        uint64_t age = now_ms - e->sim_ms;
        if (age >= WINDOW_MS) break;
        bool they_acted = e->actor_uid == peer_uid;
        if (!they_acted && e->target_uid != peer_uid) continue;
        float evidence = 0;
        // In a declined/completed entry the actor is the inviter. For an
        // observed exit the actor is the leaver. A timeout says nothing.
        if (e->outcome == FOREST_MEMORY_INVITE_DECLINED) evidence = they_acted ? 1 : -.5f;
        if (e->outcome == FOREST_MEMORY_ACTIVITY_COMPLETED) evidence = they_acted ? 1 : .5f;
        if (e->outcome == FOREST_MEMORY_ACTIVITY_INTERRUPTED && e->peer_left && they_acted) evidence = -1;
        if (evidence < 0 && e->seen_cues) {
            forest_belief_t b = forest_attribution_belief(e);
            evidence *= (100 - b.hunger - b.fatigue - b.interest) / 100.f;
        }
        score += evidence * (1 - (float)age / WINDOW_MS);
    }
    return score < -3 ? -3 : score > 3 ? 3 : score;
}

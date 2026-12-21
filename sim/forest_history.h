#ifndef POCKET_FOREST_HISTORY_H
#define POCKET_FOREST_HISTORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { FOREST_RELATIONSHIP_COUNT = 2 };

typedef struct {
    int16_t min, max, value;
    bool known;
} forest_relationship_axis_t;

typedef struct {
    forest_relationship_axis_t familiarity;
    forest_relationship_axis_t trust;
} forest_relationship_axes_t;

typedef struct {
    uint32_t from_uid, to_uid;
    uint32_t last_event_id;
    forest_relationship_axes_t axes;
} forest_relationship_t;

typedef struct {
    forest_relationship_t directions[FOREST_RELATIONSHIP_COUNT];
} forest_relationships_t;

typedef struct {
    uint32_t event_id, from_uid, to_uid;
    int16_t familiarity_delta, trust_delta;
} forest_relationship_effect_t;

typedef struct { int32_t familiarity_delta, trust_delta; } forest_relationship_change_t;

/* opening[0] is first -> second, opening[1] is second -> first. */
bool forest_relationships_init(forest_relationships_t *relationships, uint32_t first, uint32_t second,
                               const forest_relationship_axes_t opening[FOREST_RELATIONSHIP_COUNT]);
const forest_relationship_t *forest_relationship_get(const forest_relationships_t *relationships,
                                                     uint32_t from, uint32_t to);
/* The caller passes a confirmed event's effect in event ID order. Unknown axes can accept zero only. */
bool forest_relationship_apply(forest_relationships_t *relationships, forest_relationship_effect_t effect,
                               forest_relationship_change_t *applied);

enum { FOREST_MEMORY_CAPACITY = 64 };

/* Each code identifies both the kind of interaction and its resolved outcome. */
enum {
    FOREST_MEMORY_NO_OUTCOME,
    FOREST_MEMORY_INVITE_DECLINED,
    FOREST_MEMORY_INVITE_UNANSWERED,
    FOREST_MEMORY_ACTIVITY_COMPLETED,
    FOREST_MEMORY_ACTIVITY_INTERRUPTED,
    FOREST_MEMORY_OUTCOME_COUNT,
};

typedef struct {
    uint64_t sim_ms;
    uint32_t event_id, actor_uid, target_uid;
    uint8_t outcome;
    bool peer_left; // personally observed exit, never the peer's private reason
    // seen_cues, low to high: eating, resting, perceived interest topic and strength (2 bits each).
    uint8_t seen_cues, prior_social;
} forest_memory_entry_t;

typedef struct {
    forest_memory_entry_t entries[FOREST_MEMORY_CAPACITY];
    uint32_t owner_uid;
    uint8_t next, count;
} forest_memory_t;

void forest_memory_init(forest_memory_t *memory, uint32_t owner_uid);
/* The caller submits actual outcomes, in simulation order, to each participant who observed them. */
bool forest_memory_record_outcome(forest_memory_t *memory, forest_memory_entry_t entry);
/* Signed, short-lived inference from this owner's observations only. */
float forest_peer_expectation(const forest_memory_t *memory, uint32_t peer_uid, uint64_t now_ms);
size_t forest_memory_count(const forest_memory_t *memory);
/* Offset zero is the newest match. Returned entries are borrowed until the next write. */
const forest_memory_entry_t *forest_memory_recent(const forest_memory_t *memory, size_t offset);
const forest_memory_entry_t *forest_memory_for_partner(const forest_memory_t *memory,
                                                      uint32_t partner_uid, size_t offset);

#endif

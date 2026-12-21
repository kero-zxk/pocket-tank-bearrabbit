#ifndef POCKET_FOREST_ATTRIBUTION_H
#define POCKET_FOREST_ATTRIBUTION_H

#include "forest_history.h"

enum { FOREST_OBSERVATION_PX = 140, FOREST_ATTRIBUTION_MS = 12000 };
typedef enum { CUE_NONE, CUE_EATING, CUE_RESTING } forest_cue_t;
typedef enum { ATTR_UNKNOWN, ATTR_HUNGER, ATTR_FATIGUE, ATTR_SOCIAL, ATTR_INTEREST } forest_explanation_t;
typedef struct {
    uint8_t unknown, hunger, fatigue, social, interest;
} forest_belief_t;

typedef struct {
    uint32_t event_id;
    uint16_t since_ms; // relative to the original event
    uint8_t cue;
} forest_attribution_t;

// Begin only after recording a personally observed terminal event.
bool forest_attribution_begin(forest_attribution_t *window, forest_memory_t *memory);
forest_cue_t forest_visible_cue(bool awake, float distance, forest_cue_t action);
bool forest_attribution_observe(forest_attribution_t *window, forest_memory_t *memory,
                                uint64_t now_ms, forest_cue_t visible);
bool forest_attribution_interest(forest_attribution_t *w, forest_memory_t *m, uint64_t now,
                                 unsigned topic, float match);
forest_belief_t forest_attribution_belief(const forest_memory_entry_t *entry);
forest_explanation_t forest_attribution_guess(forest_belief_t belief);
const char *forest_attribution_name(forest_explanation_t guess);

#endif

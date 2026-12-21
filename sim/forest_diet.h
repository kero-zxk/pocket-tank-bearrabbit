#ifndef POCKET_FOREST_DIET_H
#define POCKET_FOREST_DIET_H

#include "forest_decision.h"

typedef enum { DIET_LEGACY, DIET_METABOLISM, DIET_NORMAL, DIET_PREFERENCES } forest_diet_mode_t;
typedef enum { FOOD_NONE, FOOD_COOLDOWN, FOOD_SPENT, FOOD_MODEL_CHECK, FOOD_NEARBY } forest_food_event_t;
typedef struct {
    uint64_t last_meal, next_check, pursue_until, spent_request;
    uint32_t rng;
    int target;
    bool high, ate, rule_meal;
} forest_diet_t;

typedef struct {
    forest_food_event_t event;
    int food;
    float distance, probability, roll;
} forest_food_check_t;

const char *forest_diet_name(forest_diet_mode_t mode);
const char *forest_food_event_name(forest_food_event_t event);
float forest_metabolism(forest_diet_mode_t mode, float bold);
void forest_diet_init(forest_diet_t *d, bool high, uint32_t seed);
void forest_diet_ate(forest_diet_t *d, uint64_t ms, forest_source_t source, uint64_t request);
forest_plan_t forest_food_choice(forest_diet_t *d, uint64_t ms, int food, float distance,
                                 bool occupied, forest_decision_input_t input, forest_plan_t plan,
                                 forest_food_check_t *check);
#endif

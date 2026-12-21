#include "forest_diet.h"
#include "forest_interaction.h"

// Simulation time. Randomness is local to one actor, independent of the advisor and social RNG.
enum { MEAL_GAP_MS = 60000, CHECK_GAP_MS = 15000, PURSUIT_MS = 2000, SMELL_PX = 56 };

const char *forest_diet_name(forest_diet_mode_t mode) {
    static const char *const names[] = {"legacy", "metabolism", "normal", "preferences"};
    return names[mode];
}

const char *forest_food_event_name(forest_food_event_t event) {
    static const char *const names[] = {"none", "cooldown", "consumed_request", "model_food", "nearby_food"};
    return names[event];
}

float forest_metabolism(forest_diet_mode_t mode, float bold) {
    // The previous average of the two configured actors, now independent of traits.
    return mode == DIET_LEGACY ? .01f + .007f * bold : .0135f;
}

void forest_diet_init(forest_diet_t *d, bool high, uint32_t seed) {
    *d = (forest_diet_t){.high = high, .rng = seed, .target = -1};
}

void forest_diet_ate(forest_diet_t *d, uint64_t ms, forest_source_t source, uint64_t request) {
    d->last_meal = ms;
    d->ate = true;
    if (request) d->spent_request = request;
    d->rule_meal = source == FOREST_SOURCE_FOOD_RULE;
    d->target = -1;
}

static bool draw(forest_diet_t *d, forest_food_check_t *check, float probability) {
    d->rng = d->rng * 1664525u + 1013904223u;
    check->probability = probability;
    check->roll = (d->rng >> 8) / 16777216.f;
    return check->roll < probability;
}

static forest_plan_t snack(void) {
    return (forest_plan_t){.goal = {.id=GOAL_SEEK_FOOD, .urgency=4},
                          .source=FOREST_SOURCE_FOOD_RULE, .reason=FOREST_REASON_INTEREST};
}

forest_plan_t forest_food_choice(forest_diet_t *d, uint64_t ms, int food, float distance,
                                 bool occupied, forest_decision_input_t x, forest_plan_t plan,
                                 forest_food_check_t *check) {
    *check = (forest_food_check_t){.food=food, .distance=distance};
    if (x.eating) {
        if (d->rule_meal) plan.source = FOREST_SOURCE_FOOD_RULE;
        return plan;
    }
    if (food < 0 || forest_priority_goal(x.hunger, x.energy, x.food, x.recovering_energy) != GOAL_COUNT ||
        x.together || plan.motion != FOREST_PERSONAL) {
        d->target = -1;
        return plan;
    }
    bool full = x.hunger < 2;
    bool recent = d->ate && ms - d->last_meal < MEAL_GAP_MS;
    if (plan.goal.id == GOAL_SEEK_FOOD) {
        bool continuing = plan.reason == FOREST_REASON_CONTINUE;
        d->target = -1;
        // A served request cannot buy a second portion when hunger crosses a band.
        // Urgent needs have already been resolved above.
        if (continuing && plan.request_id && plan.request_id == d->spent_request) check->event = FOOD_SPENT;
        else if (recent) check->event = FOOD_COOLDOWN;
        else if (!full || continuing) return plan;
        else {
            check->event = FOOD_MODEL_CHECK;
            if (draw(d, check, d->high ? .65f : .12f)) return plan;
        }
        if (!continuing && x.previous.id != GOAL_SEEK_FOOD) {
            x.reply_request = 0;
            return forest_choose_action(x);
        }
        return (forest_plan_t){.goal={.id=GOAL_COUNT},
                               .source=FOREST_SOURCE_FOOD_RULE, .reason=FOREST_REASON_SATIATED};
    }
    // Only override discretionary movement. A visible meal is not permission to interrupt rest,
    // an exchange, a request for space or an existing play action.
    if (occupied || x.resting || x.alone || x.step_back || recent || plan.goal.id == GOAL_REST ||
        plan.goal.id == GOAL_DART_PLAY || plan.goal.id == GOAL_COUNT) {
        d->target = -1;
        return plan;
    }
    if (d->target == food && ms < d->pursue_until) return snack();
    d->target = -1;
    if (ms < d->next_check || distance > SMELL_PX) return plan;
    d->next_check = ms + CHECK_GAP_MS;
    check->event = FOOD_NEARBY;
    if (!draw(d, check, d->high ? .24f : .025f)) return plan;
    d->target = food;
    d->pursue_until = ms + PURSUIT_MS;
    return snack();
}

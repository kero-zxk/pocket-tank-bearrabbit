#include "forest_decision.h"
#include "forest_interaction.h"

bool forest_goal_executable(goal_id_t goal, bool food, bool friend_present) {
    return (unsigned)goal < GOAL_COUNT && goal != GOAL_FLEE_SHADOW &&
           (goal != GOAL_SEEK_FOOD || food) && (goal != GOAL_FOLLOW_FRIEND || friend_present);
}

goal_id_t forest_priority_goal(float hunger, float energy, bool food, bool recovering_energy) {
    if (hunger > FOREST_HUNGER_LIMIT && food) return GOAL_SEEK_FOOD;
    if (energy <= FOREST_TIRED_LIMIT || (recovering_energy && energy < FOREST_RECOVERED_ENERGY)) return GOAL_REST;
    return GOAL_COUNT;
}

forest_plan_t forest_choose_action(forest_decision_input_t input) {
    forest_plan_t previous = {
        .goal = input.previous, .request_id = input.previous_request,
        .source = input.previous_request ? FOREST_SOURCE_MODEL : FOREST_SOURCE_FALLBACK,
        .reason = FOREST_REASON_CONTINUE,
    };
    if (input.eating)
        return (forest_plan_t){.goal.id = GOAL_SEEK_FOOD, .request_id = input.meal_request,
                               .source = input.meal_request ? FOREST_SOURCE_MODEL : FOREST_SOURCE_FALLBACK,
                               .reason = FOREST_REASON_EATING};

    bool fresh = input.reply_request && input.reply_current &&
                 forest_goal_executable(input.reply.id, input.food, input.friend_present);
    const forest_plan_t model = {
        .goal = input.reply, .request_id = input.reply_request, .source = FOREST_SOURCE_MODEL, .reason = FOREST_REASON_REPLY,
    };
    goal_id_t need = forest_priority_goal(input.hunger, input.energy, input.food, input.recovering_energy);
    if (need != GOAL_COUNT) {
        if (fresh && input.reply.id == need) return model;
        if (input.previous_current && input.previous_request && input.previous.id == need) return previous;
        return (forest_plan_t){
            .goal = {.id = need, .urgency = need == GOAL_SEEK_FOOD ? 8 : 5, .confidence = 1, .runner_up = GOAL_COUNT},
            .source = FOREST_SOURCE_FALLBACK, .reason = need == GOAL_SEEK_FOOD ? FOREST_REASON_HUNGRY : FOREST_REASON_TIRED,
        };
    }
    if (input.together && input.resting) {
        previous.reason = FOREST_REASON_RESTING;
        return previous;
    }
    if (input.hunger <= FOREST_HUNGER_LIMIT && input.together)
        return (forest_plan_t){.goal.id = GOAL_COUNT, .motion = FOREST_PLAY_TOGETHER,
                               .source = FOREST_SOURCE_SOCIAL_RULE, .reason = FOREST_REASON_TOGETHER};

    if (input.alone && input.step_back && !input.resting && input.hunger <= FOREST_HUNGER_LIMIT &&
        (fresh ? input.reply.id : input.previous.id) != GOAL_SEEK_FOOD &&
        (fresh ? input.reply.id : input.previous.id) != GOAL_REST)
        return (forest_plan_t){.goal.id = GOAL_COUNT, .motion = FOREST_STEP_BACK,
                               .source = FOREST_SOURCE_SOCIAL_RULE, .reason = FOREST_REASON_BOUNDARY};
    if (!input.alone && input.defer_follow && (!fresh || input.reply.id == GOAL_FOLLOW_FRIEND))
        return (forest_plan_t){.goal.id = GOAL_COUNT, .motion = FOREST_WALK_ALONE,
                               .source = FOREST_SOURCE_SOCIAL_RULE, .reason = FOREST_REASON_EXPERIENCE};
    if (fresh && (!input.alone || input.reply.id != GOAL_FOLLOW_FRIEND)) return model;
    if ((!input.alone || input.previous.id != GOAL_FOLLOW_FRIEND) &&
        forest_goal_executable(input.previous.id, input.food, input.friend_present)) return previous;
    if (input.alone)
        return (forest_plan_t){.goal.id = GOAL_COUNT, .motion = FOREST_WALK_ALONE,
                               .source = FOREST_SOURCE_SOCIAL_RULE, .reason = FOREST_REASON_ALONE};
    return (forest_plan_t){.goal.id = GOAL_COUNT, .source = FOREST_SOURCE_FALLBACK, .reason = FOREST_REASON_NO_GOAL};
}

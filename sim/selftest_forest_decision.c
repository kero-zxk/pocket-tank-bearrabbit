#include "forest_decision.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    forest_decision_input_t input = {
        .previous = {.id = GOAL_EXPLORE}, .previous_request = 9, .previous_current = true,
        .reply = {.id = GOAL_DART_PLAY}, .reply_request = 10, .reply_current = true,
        .hunger = 5, .energy = 7, .food = true, .friend_present = true, .together = true,
    };
    forest_plan_t plan = forest_choose_action(input);
    assert(plan.motion == FOREST_PLAY_TOGETHER && plan.source == FOREST_SOURCE_SOCIAL_RULE);
    assert(plan.goal.id == GOAL_COUNT);

    input.eating = true;
    input.meal_request = 5;
    plan = forest_choose_action(input);
    assert(plan.motion == FOREST_PERSONAL && plan.goal.id == GOAL_SEEK_FOOD && plan.reason == FOREST_REASON_EATING);
    assert(plan.source == FOREST_SOURCE_MODEL && plan.request_id == 5);
    input.eating = false;
    input.resting = true;
    input.previous.id = GOAL_REST;
    plan = forest_choose_action(input);
    assert(plan.goal.id == GOAL_REST && plan.source == FOREST_SOURCE_MODEL);
    input.resting = false;
    input.previous.id = GOAL_EXPLORE;

    input.hunger = 8.1f;
    input.energy = 3.4f;
    plan = forest_choose_action(input);
    assert(plan.motion == FOREST_PERSONAL && plan.goal.id == GOAL_SEEK_FOOD && plan.source == FOREST_SOURCE_FALLBACK);
    input.food = false;
    plan = forest_choose_action(input);
    assert(plan.goal.id == GOAL_REST && plan.reason == FOREST_REASON_TIRED);
    input.energy = 3.6f;
    input.recovering_energy = true;
    assert(forest_choose_action(input).goal.id == GOAL_REST);
    input.recovering_energy = false;
    input.energy = 7;
    plan = forest_choose_action(input);
    assert(plan.motion == FOREST_PERSONAL && plan.goal.id == GOAL_DART_PLAY && plan.source == FOREST_SOURCE_MODEL);

    input.together = false;
    input.food = true;
    input.reply.id = GOAL_SEEK_FOOD;
    input.reply_current = false;
    plan = forest_choose_action(input);
    assert(plan.goal.id == GOAL_SEEK_FOOD && plan.source == FOREST_SOURCE_FALLBACK && !plan.request_id);
    input.reply_current = true;
    plan = forest_choose_action(input);
    assert(plan.goal.id == GOAL_SEEK_FOOD && plan.source == FOREST_SOURCE_MODEL && plan.request_id == 10);

    input.hunger = 5;
    input.food = false;
    plan = forest_choose_action(input);
    assert(plan.goal.id == GOAL_EXPLORE && plan.source == FOREST_SOURCE_MODEL && plan.request_id == 9);
    input.previous.id = GOAL_SEEK_FOOD;
    plan = forest_choose_action(input);
    assert(plan.goal.id == GOAL_COUNT && plan.source == FOREST_SOURCE_FALLBACK);

    input.alone = true;
    input.reply.id = GOAL_FOLLOW_FRIEND;
    plan = forest_choose_action(input);
    assert(plan.motion == FOREST_WALK_ALONE && plan.source == FOREST_SOURCE_SOCIAL_RULE);
    input.previous.id = GOAL_EXPLORE;
    assert(forest_choose_action(input).goal.id == GOAL_EXPLORE);
    input.alone = false;
    plan = forest_choose_action(input);
    assert(plan.motion == FOREST_PERSONAL && plan.goal.id == GOAL_FOLLOW_FRIEND && plan.source == FOREST_SOURCE_MODEL);
    input.defer_follow = true;
    plan = forest_choose_action(input);
    assert(plan.source == FOREST_SOURCE_SOCIAL_RULE && plan.reason == FOREST_REASON_EXPERIENCE);
    assert(plan.motion == FOREST_WALK_ALONE && !plan.request_id);
    input.energy = 3;
    assert(forest_choose_action(input).goal.id == GOAL_REST);
    input.energy = 7;
    input.together = true;
    assert(forest_choose_action(input).motion == FOREST_PLAY_TOGETHER);
    input.together = false;
    input.reply.id = GOAL_DART_PLAY;
    assert(forest_choose_action(input).goal.id == GOAL_DART_PLAY);
    input = (forest_decision_input_t){.alone = true, .step_back = true, .energy = 6, .food = true,
        .previous = {.id = GOAL_EXPLORE}, .previous_request = 9};
    assert(forest_choose_action(input).motion == FOREST_STEP_BACK);
    input.eating = true;
    assert(forest_choose_action(input).reason == FOREST_REASON_EATING);
    input.eating = false;
    input.energy = 3;
    assert(forest_choose_action(input).goal.id == GOAL_REST);
    input.energy = 7;
    input.hunger = 9;
    assert(forest_choose_action(input).goal.id == GOAL_SEEK_FOOD);
    input.hunger = 2;
    input.reply_request = 11;
    input.reply_current = true;
    input.reply.id = GOAL_SEEK_FOOD;
    assert(forest_choose_action(input).motion == FOREST_PERSONAL);
    input.reply.id = GOAL_REST;
    assert(forest_choose_action(input).motion == FOREST_PERSONAL);
    input.alone = false;
    input.reply.id = GOAL_EXPLORE;
    assert(forest_choose_action(input).motion == FOREST_PERSONAL);
    puts("Forest decision: shared play, protected actions, needs, fresh model handoff and unavailable targets pass");
    return 0;
}

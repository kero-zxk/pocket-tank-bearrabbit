#ifndef POCKET_FOREST_DECISION_H
#define POCKET_FOREST_DECISION_H

#include "tank.h"

typedef enum { FOREST_PERSONAL, FOREST_PLAY_TOGETHER, FOREST_WALK_ALONE, FOREST_STEP_BACK, FOREST_STUMP_WALK, FOREST_STUMP_PLAY,
               FOREST_POND_WALK, FOREST_POND_WATCH, FOREST_HOP } forest_motion_t;
typedef enum { FOREST_SOURCE_FALLBACK, FOREST_SOURCE_MODEL, FOREST_SOURCE_SOCIAL_RULE, FOREST_SOURCE_FOOD_RULE, FOREST_SOURCE_HOBBY } forest_source_t;
typedef enum {
    FOREST_REASON_NO_GOAL,
    FOREST_REASON_CONTINUE,
    FOREST_REASON_REPLY,
    FOREST_REASON_EATING,
    FOREST_REASON_RESTING,
    FOREST_REASON_TOGETHER,
    FOREST_REASON_ALONE,
    FOREST_REASON_HUNGRY,
    FOREST_REASON_TIRED,
    FOREST_REASON_TARGET_UNAVAILABLE,
    FOREST_REASON_EXPERIENCE,
    FOREST_REASON_BOUNDARY,
    FOREST_REASON_INTEREST,
    FOREST_REASON_SATIATED,
    FOREST_REASON_STUMP,
    FOREST_REASON_POND,
    FOREST_REASON_HOP,
} forest_reason_t;

typedef struct {
    goal_t goal;
    uint64_t request_id;
    forest_motion_t motion;
    forest_source_t source;
    forest_reason_t reason;
} forest_plan_t;

typedef struct {
    goal_t previous, reply;
    uint64_t previous_request, reply_request, meal_request;
    float hunger, energy;
    bool previous_current, reply_current, recovering_energy;
    bool food, friend_present, together, alone, eating, resting, defer_follow, step_back;
} forest_decision_input_t;

bool forest_goal_executable(goal_id_t goal, bool food, bool friend_present);
goal_id_t forest_priority_goal(float hunger, float energy, bool food, bool recovering_energy);
forest_plan_t forest_choose_action(forest_decision_input_t input);

#endif

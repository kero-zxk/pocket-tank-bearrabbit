#ifndef POCKET_FOREST_HOBBY_H
#define POCKET_FOREST_HOBBY_H

#include "forest_decision.h"

typedef enum { HOBBY_FREE, HOBBY_WALK, HOBBY_PLAY, HOBBY_PAUSED } forest_hobby_phase_t;
typedef enum { HOBBY_STUMP, HOBBY_POND, HOBBY_HOP } forest_activity_t;
typedef struct {
    uint64_t last_play;
    float preference;
    bool experienced;
} forest_interest_t;

typedef struct {
    uint64_t next_check, deadline;
    uint32_t rng, episode;
    forest_hobby_phase_t phase;
    forest_activity_t kind;
    forest_interest_t main, hop; // main is the stump for Bear, the pond for Rabbit
    float freshness, played, relief;
    bool absorbed;
} forest_hobby_t;

typedef struct {
    const char *event;
    float probability, roll, distance;
    bool sampled, versus_follow, continuing;
    float pond_probability;
} forest_hobby_check_t;

void forest_hobby_init(forest_hobby_t *h, uint32_t seed);
void forest_rabbit_hobby_init(forest_hobby_t *h, uint32_t seed);
const char *forest_activity_name(forest_activity_t kind);
float forest_interest_novelty(const forest_interest_t *interest, uint64_t now);
float forest_hobby_novelty(const forest_hobby_t *h, uint64_t now);
float forest_hobby_focus(const forest_hobby_t *h);
const char *forest_hobby_phase(forest_hobby_phase_t phase);
forest_plan_t forest_hobby_choose(forest_hobby_t *h, uint64_t now, float distance, float bored,
                                  bool occupied, forest_decision_input_t x, forest_plan_t plan,
                                  forest_hobby_check_t *check);
void forest_hobby_play(forest_hobby_t *h, uint64_t now, float dt, float *bored, forest_hobby_check_t *check);
#endif

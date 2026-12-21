#ifndef POCKET_FOREST_RECORDER_H
#define POCKET_FOREST_RECORDER_H

#include "advisor_llm_sim.h"
#include "forest_attribution.h"
#include "forest_decision.h"
#include "forest_diet.h"
#include "forest_hobby.h"
#include "forest_peer_interest.h"
#include "forest_space.h"
#include "forest_interaction.h"

typedef struct forest_recorder forest_recorder_t;

// Only the owner's inputs are eligible for the future character policy.
typedef struct {
    const fish_t *self;
    const forest_memory_t *memory;
    const forest_relationship_t *outgoing;
    const char *phase;
    const char *perception;
    bool alone, recovering, playing;
    const forest_space_t *space;
    const forest_diet_t *diet;
    const peer_interest_t *peer;
    bool has_hobby;
    forest_hobby_t hobby;
} forest_view_t;

typedef struct {
    uint64_t request;
    float probability, roll;
    bool fresh;
    float base, neutral;
    uint32_t exit_event;
} forest_follow_check_t;

typedef struct {
    forest_decision_input_t input;
    forest_follow_check_t follow;
    forest_food_check_t food_check;
    forest_hobby_check_t hobby_check;
    const forest_hobby_t *hobby_after;
    const char *selected, *executed, *phase, *source, *reason, *reply_status;
    uint64_t action_request;
    uint32_t interaction;
} forest_action_audit_t;

forest_recorder_t *forest_recorder_open(const char *directory, const tank_t *t, const char *trial,
                                        uint32_t seed, uint32_t model_seed, const forest_interaction_t *social, bool space,
                                        forest_diet_mode_t diet, bool hobby, bool rabbit_hobby, peer_mode_t mode);
void forest_record_interest(forest_recorder_t *r, int actor, uint64_t now, peer_update_t u, peer_sight_t s);
void forest_record_space(forest_recorder_t *r, int actor, uint64_t now, const forest_space_t *s,
                         const char *cue, float before, uint32_t reply_event);
bool forest_recorder_close(forest_recorder_t *r, const tank_t *t);
void forest_record_poll(forest_recorder_t *r, int i, const tank_t *t, uint32_t context,
                        const advisor_llm_capture_t *capture, const advisor_llm_observation_t *reply, goal_t goal);
void forest_record_check(forest_recorder_t *r, int i, uint64_t ms, forest_view_t view,
                         forest_invite_probe_t check, forest_social_event_t event, uint32_t active_id);
void forest_record_event(forest_recorder_t *r, const tank_t *t, forest_social_event_t e,
                         forest_social_record_t record, const char *kind, const char *reason, float distance);
void forest_record_observation(forest_recorder_t *r, int i, uint64_t ms, const forest_memory_entry_t *e,
                               const char *stage, forest_cue_t seen, float expectation);
void forest_record_action(forest_recorder_t *r, int i, uint64_t ms, forest_view_t before,
                          const fish_t *after, forest_action_audit_t action);
#endif

#ifndef POCKET_FOREST_INTERACTION_H
#define POCKET_FOREST_INTERACTION_H

#include "forest_history.h"

enum { FOREST_SOCIAL_ACTORS = 2 };
#define FOREST_HUNGER_LIMIT 8.0f
#define FOREST_TIRED_LIMIT 3.5f
#define FOREST_RECOVERED_ENERGY 4.5f

typedef enum {
    FOREST_SOCIAL_NO_EVENT,
    FOREST_SOCIAL_INVITE,
    FOREST_SOCIAL_ACCEPT,
    FOREST_SOCIAL_DECLINE,
    FOREST_SOCIAL_UNANSWERED,
    FOREST_SOCIAL_COMPLETED,
    FOREST_SOCIAL_LEAVE,
    FOREST_SOCIAL_INTERRUPTED,
} forest_social_event_kind_t;

typedef enum {
    FOREST_SOCIAL_NO_REASON,
    FOREST_SOCIAL_HUNGER,
    FOREST_SOCIAL_TIRED,
    FOREST_SOCIAL_WANTS_ALONE,
    FOREST_SOCIAL_OCCUPIED,
    FOREST_SOCIAL_TIMEOUT,
    FOREST_SOCIAL_SEPARATED,
    FOREST_SOCIAL_NOT_EXECUTED,
    FOREST_SOCIAL_HOBBY,
} forest_social_reason_t;

typedef struct {
    float hunger, energy, bold, sociable, bored;
    bool busy, recovering_energy;
    float hobby_focus;
    float peer_match; // observer's own estimate only
    forest_relationship_axis_t familiarity;  // self -> peer only
} forest_social_actor_t;

typedef struct {
    enum { FOREST_SKIP, FOREST_SOLO_BLOCK, FOREST_MEMORY_BLOCK, FOREST_ELIGIBLE } gate;
    float willingness, roll;
    float before_timing;
    bool would_invite; // winner before timing, same draws and same competing offer
    // Trace the checks actually performed, including checks that produce no event.
    enum { CHECK_NONE, CHECK_INVITE, CHECK_RESPONSE, CHECK_EXIT } check;
    const char *blocked;
    bool sampled;
} forest_invite_probe_t;

typedef struct {
    forest_social_event_kind_t kind;
    forest_social_reason_t reason;
    uint32_t id;
    uint64_t sim_ms, together_ms;
    uint8_t actor, target, observers;
} forest_social_event_t;

typedef enum { FOREST_SOCIAL_FREE, FOREST_SOCIAL_WAITING, FOREST_SOCIAL_STAYING } forest_social_phase_t;

typedef struct {
    uint64_t offered_ms, accepted_ms, next_check_ms;
    uint64_t invite_after[FOREST_SOCIAL_ACTORS], alone_until[FOREST_SOCIAL_ACTORS];
    uint32_t rng[FOREST_SOCIAL_ACTORS], id;
    forest_social_phase_t phase;
    uint8_t inviter;
    uint32_t follow_rng[FOREST_SOCIAL_ACTORS];
} forest_interaction_t;

typedef struct {
    bool remembered[FOREST_SOCIAL_ACTORS];
    int32_t familiarity_delta[FOREST_SOCIAL_ACTORS];
} forest_social_record_t;

float forest_follow_roll(forest_interaction_t *interaction, int actor, bool fresh);
float forest_follow_deferral(float expectation, float sociable);
void forest_interaction_init(forest_interaction_t *interaction, uint32_t seed);
forest_social_event_t forest_interaction_decide(forest_interaction_t *interaction, uint64_t now_ms, float distance,
                                               const forest_social_actor_t actors[FOREST_SOCIAL_ACTORS],
                                               const forest_memory_t memories[FOREST_SOCIAL_ACTORS],
                                               forest_invite_probe_t *probes);
forest_social_event_t forest_interaction_after_tick(forest_interaction_t *interaction, uint64_t now_ms,
                                                   float distance, bool held);
bool forest_interaction_is_staying(const forest_interaction_t *interaction);
bool forest_interaction_is_alone(const forest_interaction_t *interaction, int actor, uint64_t now_ms);
forest_social_record_t forest_interaction_record(forest_social_event_t event, forest_memory_t memories[FOREST_SOCIAL_ACTORS],
                                                 forest_relationships_t *relationships);

#endif

#ifndef POCKET_FOREST_SPACE_H
#define POCKET_FOREST_SPACE_H

#include <stdbool.h>
#include <stdint.h>

// One owner, one partner. The observer never receives the reason for a departure.
enum { SPACE_NEAR_MS = 10000, SPACE_RETURN_MS = 16000, SPACE_FADE_MS = 600000 };
typedef enum { SPACE_NONE, SPACE_RETREAT, SPACE_RETURN, SPACE_LATE_RETURN } forest_space_cue_t;
typedef struct {
    uint64_t left_ms, updated_ms;
    uint32_t event, evidence_event;
    float bias, followed, retreat;
    bool waited, settled;
} forest_space_t;

// The departing actor's own short-lived response. Independent of the observer's estimate.
typedef struct {
    uint64_t until, move_until;
    float approach, dx, dy;
    uint32_t rng;
    bool attempted;
} forest_boundary_t;

float forest_space_estimate(const forest_space_t *s, uint64_t now);
void forest_space_begin(forest_space_t *s, uint32_t event, uint64_t now);
bool forest_space_recent(const forest_space_t *s, uint64_t now);
float forest_space_defer(float base, float estimate, float social);
forest_space_cue_t forest_space_watch(forest_space_t *s, uint64_t now, bool visible,
                                     float following_px, float visible_backstep_px);
forest_space_cue_t forest_space_return(forest_space_t *s, uint64_t now, bool peer_invited);
void forest_boundary_begin(forest_boundary_t *b, uint64_t now);
bool forest_boundary_notice(forest_boundary_t *b, uint64_t now, float approach, float dx, float dy,
                            float social, bool free_to_move);
#endif

#ifndef POCKET_FOREST_PEER_INTEREST_H
#define POCKET_FOREST_PEER_INTEREST_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { PEER_OFF, PEER_WATCH, PEER_ACTIVE } peer_mode_t;
typedef enum { PEER_NONE, PEER_POND, PEER_STUMP, PEER_HOP, PEER_TOPICS } peer_topic_t;

typedef struct {
    float preference, confidence;
    uint64_t updated;
    uint16_t observations;
} peer_belief_t;

// Sensor boundary: no actor id, plan, motive, model response or private needs.
typedef struct {
    bool visible, joint, idle, play, walking;
    float pond, stump, distance;
    float x, y, self_x, self_y;
} peer_sight_t;

typedef struct {
    peer_belief_t beliefs[PEER_TOPICS-1];
    uint64_t start, departing, last_outside[2], last_visible, separated_at;
    uint64_t walk_start;
    float walk_x, walk_y, origin_x, origin_y;
    float x, y, self_x, self_y, gap;
    peer_topic_t current;
    bool entered, settled, played, tandem;
} peer_interest_t;

typedef struct {
    peer_topic_t topic;
    peer_belief_t before, after;
    const char *cue;
    uint64_t start, duration;
    bool entered;
} peer_update_t;

const char *peer_topic_name(peer_topic_t topic);
peer_belief_t peer_estimate(const peer_interest_t *p, peer_topic_t topic, uint64_t now);
peer_update_t peer_observe(peer_interest_t *p, uint64_t now, peer_sight_t s);
float peer_match(const peer_interest_t *p, uint64_t now, peer_topic_t *topic);
#endif

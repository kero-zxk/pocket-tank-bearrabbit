#include "forest_peer_interest.h"
#include <math.h>
#include "forest_attribution.h"

_Static_assert(2 * sizeof(peer_interest_t) + sizeof(peer_mode_t) <= 512, "peer memory budget");

const char *peer_topic_name(peer_topic_t t) {
    static const char *const names[] = {"none","pond","stump","hop"};
    return names[t];
}

peer_belief_t peer_estimate(const peer_interest_t *p, peer_topic_t topic, uint64_t now) {
    peer_belief_t b = p->beliefs[topic-1];
    if (!b.observations) return (peer_belief_t){.preference=.5f};
    // Stale evidence loses authority; no automatic inference of dislike.
    b.confidence *= fmaxf(0, 1 - (now-b.updated)/900000.f);
    if (!b.confidence) b.preference = .5f;
    return b;
}

static peer_update_t learn(peer_interest_t *p, uint64_t now, const char *cue, float target, float weight) {
    peer_topic_t t = p->current;
    peer_belief_t b = peer_estimate(p,t,now);
    peer_update_t u = {.topic=t, .before=b, .cue=cue, .entered=p->entered, .start=p->start,
                       .duration=(p->departing ? p->departing : now)-p->start};
    // Conflicting evidence first lowers certainty. Consistent evidence rebuilds it.
    if (target == .5f) b.confidence *= .8f;
    else if ((target-.5f)*(b.preference-.5f) < 0) b.confidence *= .68f;
    b.preference += weight * (target-b.preference);
    if (target != .5f) b.confidence += weight * .72f * (1-b.confidence);
    if (b.observations < UINT16_MAX) b.observations++;
    b.updated = now;
    p->beliefs[t-1] = u.after = b;
    p->settled = true;
    return u;
}

static void reset_view(peer_interest_t *p) {
    p->current = PEER_NONE;
    p->last_outside[0] = p->last_outside[1] = 0;
    p->walk_start = 0;
    p->departing = 0;
}

// Accumulate a single encounter. A resumption inside 8 seconds cannot train twice.
peer_update_t peer_observe(peer_interest_t *p, uint64_t now, peer_sight_t s) {
    peer_update_t none = {0};
    if (!s.visible || s.distance > FOREST_OBSERVATION_PX || s.joint || !(s.idle || s.play || s.walking)) {
        reset_view(p);
        return none;
    }
    if (now - p->last_visible > 250) reset_view(p);
    p->last_visible = now;
    if (s.pond > 55) p->last_outside[0] = now;
    if (s.stump > 55) p->last_outside[1] = now;
    // Compare the last visible stretch of both paths. No access to follow_friend.
    if (s.walking && (!p->walk_start || now-p->walk_start > 1600)) {
        p->walk_start = now;
        p->walk_x = s.x; p->walk_y = s.y;
        p->origin_x = s.self_x; p->origin_y = s.self_y;
    }
    peer_topic_t seen = s.play ? (s.stump <= 50 ? PEER_STUMP : PEER_HOP) :
                        s.idle && s.pond <= 50 ? PEER_POND :
                        s.idle && s.stump <= 50 ? PEER_STUMP : PEER_NONE;
    if (p->current) {
        float moved = hypotf(s.x-p->x,s.y-p->y);
        float own = hypotf(s.self_x-p->self_x,s.self_y-p->self_y);
        if (!p->departing && own >= 12 && s.distance >= p->gap+10 && moved < 2) {
            p->separated_at = now;
            p->gap = s.distance;
        }
        if (p->separated_at && moved < 2) p->gap = fmaxf(p->gap,s.distance);
        if (s.walking && !p->settled) {
            if (!p->departing) p->departing = now;
            if (moved < 10 && now-p->departing < 700) return none;
            uint64_t held = p->departing-p->start;
            peer_update_t u = none;
            bool known = p->beliefs[p->current-1].observations > 0;
            bool closes = p->separated_at && now-p->separated_at <= 1800 && s.distance < p->gap-6 &&
                (s.x-p->x)*(s.self_x-p->x) + (s.y-p->y)*(s.self_y-p->y) > 6*s.distance;
            if (moved >= 10 && held >= 500) {
                if (known && p->current != PEER_HOP && closes)
                    u = learn(p,now,"closed_gap",.18f,.25f);
                else if (held < 1500 && known && (p->current != PEER_STUMP || p->played))
                    u = learn(p,now,"brief_stop",.25f,.13f);
                else if (held >= 1500 && p->current == PEER_POND && !p->tandem)
                    u = learn(p,now,"stopped",.75f,.14f);
            }
            p->current = PEER_NONE;
            return u;
        }
        if (p->current != seen || moved > 2 || p->played != s.play) p->current = PEER_NONE;
    }
    if (!seen) {
        if (!s.walking) p->walk_start = 0;
        return none;
    }
    if (!p->current) {
        uint64_t outside = seen == PEER_HOP ? 0 : p->last_outside[seen-1];
        p->entered = outside && now-outside <= 3500;
        p->current = seen;
        p->start = now;
        p->departing = 0;
        p->played = s.play;
        p->separated_at = 0;
        float dx = s.x-p->walk_x, dy = s.y-p->walk_y;
        float mx = s.self_x-p->origin_x, my = s.self_y-p->origin_y;
        p->tandem = p->walk_start && hypotf(dx,dy) >= 10 && hypotf(mx,my) >= 10 &&
                    dx*mx + dy*my > .85f*hypotf(dx,dy)*hypotf(mx,my);
        p->walk_start = 0;
        p->gap = s.distance;
        p->x=s.x; p->y=s.y; p->self_x=s.self_x; p->self_y=s.self_y;
        peer_belief_t b = p->beliefs[seen-1];
        p->settled = b.observations && now-b.updated < 8000;
        if (seen != PEER_HOP) p->last_outside[seen-1] = 0;
    }
    p->departing = 0;
    uint64_t held = now-p->start;
    if (p->settled) return none;
    if (s.play && held >= 1200) return learn(p,now,"stationary_play",.95f,.28f);
    if (seen == PEER_POND && held >= 2500) {
        if (p->separated_at && s.distance >= p->gap-5) return learn(p,now,"stayed_behind",.95f,.30f);
        // Stopping after walking together is ambiguous. Temper an existing inference only.
        if (p->tandem) {
            if (p->beliefs[seen-1].observations) return learn(p,now,"moved_together",.5f,.16f);
            p->settled = true;
            return none;
        }
        if (p->entered) return learn(p,now,"arrived_and_stayed",.90f,.24f);
        return learn(p,now,"lingered",.74f,.12f);
    }
    return none;
}

float peer_match(const peer_interest_t *p, uint64_t now, peer_topic_t *topic) {
    *topic = PEER_NONE;
    if (!p->current || p->departing || now-p->last_visible > 250 || now-p->start < 600 ||
        (p->current == PEER_STUMP && !p->played)) return 0;
    peer_belief_t b = peer_estimate(p,p->current,now);
    if (b.observations < 2 || b.preference <= .55f || b.confidence < .15f) return 0;
    *topic = p->current;
    return b.preference*b.confidence;
}

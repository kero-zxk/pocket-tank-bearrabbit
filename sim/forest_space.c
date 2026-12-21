#include "forest_space.h"
#include <math.h>

float forest_space_estimate(const forest_space_t *s, uint64_t now) {
    if (!s->evidence_event || now < s->updated_ms || now - s->updated_ms >= SPACE_FADE_MS) return 50;
    return 50 + s->bias * (1 - (float)(now - s->updated_ms) / SPACE_FADE_MS);
}

void forest_space_begin(forest_space_t *s, uint32_t event, uint64_t now) {
    if (!event || event <= s->event) return;
    s->event = event;
    s->left_ms = now;
    s->followed = s->retreat = 0;
    s->settled = s->waited = false;
}

bool forest_space_recent(const forest_space_t *s, uint64_t now) {
    return s->event && now >= s->left_ms && now - s->left_ms < SPACE_NEAR_MS;
}

float forest_space_defer(float base, float estimate, float social) {
    // Preserve the existing experience gate, leaving at least 15% room to follow.
    float extra = fminf(.80f, fmaxf(.05f, .40f + .007f * (estimate - 50) + .1f * (.5f - social)));
    return fminf(.85f, base + (1 - base) * extra);
}

static forest_space_cue_t settle(forest_space_t *s, uint64_t now, forest_space_cue_t cue, float delta) {
    float current = forest_space_estimate(s, now);
    s->bias = fminf(50, fmaxf(-50, current - 50 + delta));
    s->updated_ms = now;
    s->evidence_event = s->event;
    s->settled = true;
    return cue;
}

forest_space_cue_t forest_space_watch(forest_space_t *s, uint64_t now, bool visible,
                                     float following_px, float visible_backstep_px) {
    if (!forest_space_recent(s, now) || s->settled) return SPACE_NONE;
    if (!visible) {
        s->retreat = 0;
        return SPACE_NONE;
    }
    s->followed += fmaxf(0, following_px);
    // A follow goal at rest or a retreat blocked by the map conveys nothing.
    if (s->followed >= 5 && visible_backstep_px > 0) s->retreat += visible_backstep_px;
    else s->retreat = 0;
    if (s->retreat >= 8) return settle(s, now, SPACE_RETREAT, 6);
    return SPACE_NONE;
}

forest_space_cue_t forest_space_return(forest_space_t *s, uint64_t now, bool peer_invited) {
    if (!s->event || s->settled || now < s->left_ms) return SPACE_NONE;
    // Only a received invitation counts. A new exchange closes the old question.
    if (!peer_invited || now - s->left_ms > SPACE_RETURN_MS || now - s->left_ms < SPACE_NEAR_MS) {
        s->settled = true;
        return SPACE_NONE;
    }
    if (s->followed >= 5) return settle(s, now, SPACE_RETURN, -3);
    return settle(s, now, SPACE_LATE_RETURN, -1);
}

void forest_boundary_begin(forest_boundary_t *b, uint64_t now) {
    *b = (forest_boundary_t){.rng = b->rng, .until = now + SPACE_NEAR_MS};
}

bool forest_boundary_notice(forest_boundary_t *b, uint64_t now, float approach, float dx, float dy,
                            float social, bool free_to_move) {
    // Only positions and one's own needs are available here, never the visitor's model goal.
    float d = hypotf(dx, dy);
    if (now >= b->until || b->attempted) return false;
    if (!free_to_move || d < 1 || d > 56 || approach <= 0) {
        b->approach = 0;
        return false;
    }
    b->approach += approach;
    if (b->approach < 5) return false;
    b->attempted = true;
    b->rng = b->rng * 1664525u + 1013904223u;
    if ((b->rng >> 8) / 16777216.f >= .80f - .40f * social) return false;
    b->dx = dx / d;
    b->dy = dy / d;
    b->move_until = now + 520 < b->until ? now + 520 : b->until;
    return true;
}

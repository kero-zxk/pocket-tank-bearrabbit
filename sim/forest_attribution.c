#include "forest_attribution.h"

// One open question per observer. Only the newest personal fact can be annotated.
static forest_memory_entry_t *newest(forest_memory_t *m) {
    return m->count ? &m->entries[(m->next + FOREST_MEMORY_CAPACITY - 1) % FOREST_MEMORY_CAPACITY] : NULL;
}

bool forest_attribution_begin(forest_attribution_t *w, forest_memory_t *m) {
    *w = (forest_attribution_t){0};
    forest_memory_entry_t *e = newest(m);
    if (!e || e->prior_social) return false;
    bool declined = e->outcome == FOREST_MEMORY_INVITE_DECLINED && e->actor_uid == m->owner_uid;
    bool left = e->outcome == FOREST_MEMORY_ACTIVITY_INTERRUPTED && e->peer_left && e->target_uid == m->owner_uid;
    if (!declined && !left) return false;
    uint32_t peer = declined ? e->target_uid : e->actor_uid;
    // Freeze prior from earlier facts only. Never feed inferred motives back into the prior.
    int past = 0, used = 0;
    for (size_t i = 1; i < m->count && used < 3; i++) {
        const forest_memory_entry_t *old = forest_memory_recent(m, i);
        if (e->sim_ms - old->sim_ms >= 120000) break;
        if (old->actor_uid != peer && old->target_uid != peer) continue;
        if (old->outcome == FOREST_MEMORY_ACTIVITY_COMPLETED) past++;
        else if (old->outcome == FOREST_MEMORY_INVITE_DECLINED) past += old->actor_uid == peer ? 1 : -1;
        else if (old->outcome == FOREST_MEMORY_ACTIVITY_INTERRUPTED && old->peer_left) past--;
        else continue;
        used++;
    }
    if (past > 2) past = 2;
    if (past < -2) past = -2;
    e->prior_social = (uint8_t)(40 - 6 * past);
    w->event_id = e->event_id;
    return true;
}

forest_cue_t forest_visible_cue(bool awake, float distance, forest_cue_t action) {
    return awake && distance >= 0 && distance <= FOREST_OBSERVATION_PX ? action : CUE_NONE;
}

bool forest_attribution_observe(forest_attribution_t *w, forest_memory_t *m,
                                uint64_t now_ms, forest_cue_t visible) {
    if (!w->event_id) return false;
    forest_memory_entry_t *e = newest(m);
    if (!e || e->event_id != w->event_id || now_ms < e->sim_ms ||
        now_ms - e->sim_ms >= FOREST_ATTRIBUTION_MS) {
        *w = (forest_attribution_t){0};
        return false;
    }
    uint16_t age = (uint16_t)(now_ms - e->sim_ms);
    if (visible != w->cue) {
        w->cue = visible;
        w->since_ms = age;
    }
    if (visible != CUE_EATING && visible != CUE_RESTING) return false;
    int duration = age - w->since_ms;
    // Each observed behavior has two bits. Repeated frames cannot stack evidence.
    unsigned shift = visible == CUE_EATING ? 0 : 2;
    unsigned level = duration >= 600 ? 2 : duration >= 250 ? 1 : 0;
    if (level <= ((e->seen_cues >> shift) & 3u)) return false;
    e->seen_cues = (uint8_t)((e->seen_cues & ~(3u << shift)) | (level << shift));
    return true;
}

// High nibble stores one tentative interpretation without growing the 64-entry ring.
// A later meal or rest takes precedence over this indirect clue.
bool forest_attribution_interest(forest_attribution_t *w, forest_memory_t *m, uint64_t now,
                                 unsigned topic, float match) {
    forest_memory_entry_t *e = newest(m);
    if (!topic || topic > 3 || match <= 0 || !w->event_id || !e || e->event_id != w->event_id ||
        e->seen_cues || now < e->sim_ms+600 || now-e->sim_ms > 3000) return false;
    unsigned level = match >= .65f ? 3 : match >= .35f ? 2 : 1;
    e->seen_cues |= (topic << 4) | (level << 6);
    return true;
}

forest_belief_t forest_attribution_belief(const forest_memory_entry_t *e) {
    if (!e->prior_social) return (forest_belief_t){.unknown = 100};
    int eat = e->seen_cues & 3, rest = (e->seen_cues >> 2) & 3;
    int prior = e->prior_social;
    int physical = eat || rest ? ((eat == 2 || rest == 2) ? 65 : 30) + (40 - prior) / 3 : 0;
    if (eat && rest) physical -= 15; // ambiguous observations leave more uncertainty
    int hunger = physical ? physical * eat / (eat + rest) : 0;
    int interest = physical ? 0 : 18 * (e->seen_cues >> 6);
    int social = (100 - physical - interest) * prior / 100;
    return (forest_belief_t){.unknown=100-physical-social-interest, .social=social, .interest=interest,
                             .hunger=hunger, .fatigue=physical-hunger};
}

forest_explanation_t forest_attribution_guess(forest_belief_t b) {
    if (b.hunger > 50) return ATTR_HUNGER;
    if (b.fatigue > 50) return ATTR_FATIGUE;
    if (b.interest > 50) return ATTR_INTEREST;
    if (b.social > 50) return ATTR_SOCIAL;
    return ATTR_UNKNOWN;
}

const char *forest_attribution_name(forest_explanation_t guess) {
    static const char *const names[] = {"unknown", "hunger", "fatigue", "social", "interest"};
    return names[guess];
}

#include "forest_attribution.h"
#include "forest_interaction.h"
#include <assert.h>
#include <stdio.h>

enum { ME = 11, PEER = 12 };
static void add(forest_memory_t *m, unsigned id, unsigned time, int outcome, bool mine, bool left) {
    assert(forest_memory_record_outcome(m, (forest_memory_entry_t){
        .event_id=id, .sim_ms=time, .actor_uid=mine?ME:PEER, .target_uid=mine?PEER:ME,
        .peer_left=left, .outcome=outcome}));
}
static void watch(forest_attribution_t *w, forest_memory_t *m, uint64_t t, forest_cue_t cue) {
    forest_attribution_observe(w, m, t, cue);
}
static void observed_only(void) {
    forest_memory_t m;
    forest_memory_init(&m, ME);
    forest_attribution_t w = {0};
    add(&m, 1, 1000, FOREST_MEMORY_ACTIVITY_INTERRUPTED, false, true);
    assert(forest_attribution_begin(&w, &m));
    const forest_memory_entry_t *e = forest_memory_recent(&m, 0);
    assert(forest_visible_cue(false, 5, CUE_RESTING) == CUE_NONE);
    assert(forest_visible_cue(true, 140.01f, CUE_EATING) == CUE_NONE);
    assert(forest_visible_cue(true, 140, CUE_RESTING) == CUE_RESTING);
    watch(&w, &m, 1000, CUE_RESTING);
    watch(&w, &m, 1249, CUE_RESTING);
    assert(!e->seen_cues);
    watch(&w, &m, 1250, CUE_NONE);
    watch(&w, &m, 1300, CUE_RESTING);
    watch(&w, &m, 1500, CUE_RESTING);
    assert(!e->seen_cues);
    assert(forest_attribution_observe(&w, &m, 1550, CUE_RESTING));
    float weak = forest_peer_expectation(&m, PEER, 1900);
    assert(weak > -.98f && weak < -.5f);
    assert(forest_attribution_observe(&w, &m, 1900, CUE_RESTING));
    float strong = forest_peer_expectation(&m, PEER, 1900);
    assert(strong > weak && strong < 0);
    assert(!forest_attribution_observe(&w, &m, 4000, CUE_RESTING));
    assert(forest_attribution_guess(forest_attribution_belief(e)) == ATTR_FATIGUE);
    watch(&w, &m, 4100, CUE_EATING);
    watch(&w, &m, 4800, CUE_EATING);
    forest_belief_t b = forest_attribution_belief(e);
    assert(b.hunger && b.fatigue && b.hunger+b.fatigue+b.social+b.unknown == 100);
    assert(forest_attribution_guess(b) == ATTR_UNKNOWN);
    assert(e->event_id==1 && e->peer_left && e->actor_uid==PEER && e->sim_ms==1000 && m.count==1);
    watch(&w, &m, 13000, CUE_RESTING);
    assert(!w.event_id && forest_peer_expectation(&m, PEER, 121000)==0);
}
static void refusal_and_history(void) {
    for (int positive = 0; positive < 2; positive++) {
        forest_memory_t m;
        forest_memory_init(&m, ME);
        forest_attribution_t w = {0};
        add(&m, 1, 50, positive?FOREST_MEMORY_ACTIVITY_COMPLETED:FOREST_MEMORY_ACTIVITY_INTERRUPTED,
            false, !positive);
        add(&m, 2, 12000, FOREST_MEMORY_INVITE_DECLINED, true, false);
        assert(forest_attribution_begin(&w, &m));
        const forest_memory_entry_t *e = forest_memory_recent(&m, 0);
        assert(positive ? e->prior_social < 40 : e->prior_social > 40);
        watch(&w, &m, 12100, CUE_EATING);
        watch(&w, &m, 12700, CUE_EATING);
        forest_belief_t b = forest_attribution_belief(e);
        assert(positive ? b.hunger>65 : b.hunger<65);
        assert(!forest_memory_recent(&m, 1)->seen_cues);
        add(&m, 3, 14000, FOREST_MEMORY_INVITE_UNANSWERED, true, false);
        watch(&w, &m, 14001, CUE_RESTING);
        assert(!w.event_id && !forest_attribution_begin(&w, &m));
        add(&m, 4, 16000, FOREST_MEMORY_INVITE_DECLINED, false, false);
        assert(!forest_attribution_begin(&w, &m));
        add(&m, 5, 17000, FOREST_MEMORY_ACTIVITY_INTERRUPTED, true, false);
        assert(!forest_attribution_begin(&w, &m));
        add(&m, 6, 18000, FOREST_MEMORY_ACTIVITY_INTERRUPTED, false, true);
        assert(forest_attribution_begin(&w, &m));
        watch(&w, &m, 29800, CUE_EATING);
        watch(&w, &m, 30050, CUE_EATING);
        assert(!w.event_id && !forest_memory_recent(&m,0)->seen_cues);
    }
}
int main(void) {
    observed_only();
    refusal_and_history();
    printf("Attribution OK. Entry %zu B, memories %zu B, windows %zu B, interaction %zu B\n",
           sizeof(forest_memory_entry_t), 2*sizeof(forest_memory_t), 2*sizeof(forest_attribution_t),
           sizeof(forest_interaction_t));
}

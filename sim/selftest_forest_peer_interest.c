#include "forest_peer_interest.h"
#include "forest_attribution.h"
#include "forest_interaction.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const peer_sight_t still = {.visible=true,.idle=true,.distance=40,.self_x=40,.pond=40,.stump=200};

static peer_update_t observe_for(peer_interest_t *p, unsigned start, unsigned length, peer_sight_t s) {
    peer_update_t update = {0};
    for (unsigned ms=start; ms<=start+length; ms+=100) {
        peer_update_t u = peer_observe(p,ms,s);
        if (u.topic) {
            assert(!update.topic);
            update = u;
        }
    }
    return update;
}

static void perception(void) {
    peer_interest_t p = {0};
    peer_sight_t s = still;
    s.visible = false;
    assert(!observe_for(&p,100,3000,s).topic);
    s.visible = true; s.distance = 141;
    assert(!observe_for(&p,4000,3000,s).topic);
    s.distance = 40; s.joint = true; s.play = true; s.idle = false;
    assert(!observe_for(&p,8000,3000,s).topic);
    assert(!observe_for(&p,12000,1300,still).topic);
    peer_observe(&p,13400,(peer_sight_t){0});
    assert(!observe_for(&p,13500,1400,still).topic);
    assert(observe_for(&p,15000,2000,still).topic == PEER_POND);
    peer_observe(&p,17100,(peer_sight_t){0});
    assert(!observe_for(&p,17200,12000,still).topic);
    peer_topic_t topic;
    assert(!peer_match(&p,29200,&topic));
    s.joint = false; s.stump = 30; s.pond = 120;
    assert(observe_for(&p,30000,3000,s).topic == PEER_STUMP);
    s.stump = 100;
    assert(observe_for(&p,34000,3000,s).topic == PEER_HOP);
    assert(peer_estimate(&p,PEER_POND,37000).observations == 1);
}

static void correction(void) {
    peer_interest_t a = {0}, b = {0};
    peer_topic_t t;
    // Identical sights can conceal different motives. Only subsequent paths diverge.
    for (int i=1; i<=4; i++) {
        assert(observe_for(&a,i*12000,3000,still).topic);
        assert(observe_for(&b,i*12000,3000,still).topic);
    }
    float original = peer_match(&a,51000,&t);
    assert(original>0 && t==PEER_POND && original==peer_match(&b,51000,&t));
    for (int i=5; i<=8; i++) {
        unsigned now = i*12000;
        peer_sight_t walk = still;
        walk.idle=false; walk.walking=true; walk.x=-18; walk.self_x=22;
        peer_observe(&a,now,walk);
        peer_update_t u = observe_for(&a,now+100,2500,still);
        assert(!strcmp(u.cue,"moved_together") && u.after.confidence < u.before.confidence);
        assert(u.after.preference < u.before.preference);
        assert(observe_for(&b,now,3000,still).topic);
    }
    assert(!peer_match(&a,98600,&t) && peer_match(&b,99000,&t)>original);
    assert(peer_estimate(&b,PEER_POND,1000000).confidence==0);
    // Leaving immediately after the observer versus an unrelated departure much later.
    for (int late=0; late<2; late++) {
        peer_interest_t p = {0};
        peer_sight_t s=still;
        s.pond=150; s.stump=30; s.play=true; s.idle=false;
        observe_for(&p,1000,1500,s);
        s.idle=true; s.play=false;
        observe_for(&p,13000,600,s);
        s.distance=s.self_x=55;
        int delay = late ? 33000 : 500;
        observe_for(&p,13700,delay,s);
        s.idle=false; s.walking=true; s.x=11; s.distance=44;
        peer_update_t u = peer_observe(&p,13800+delay,s);
        if (late) assert(!u.topic);
        else assert(u.topic==PEER_STUMP && !strcmp(u.cue,"closed_gap"));
    }
}

static void revised_interpretation(void) {
    forest_memory_t m;
    forest_memory_init(&m,1);
    assert(forest_memory_record_outcome(&m,(forest_memory_entry_t){
        .sim_ms=1000,.event_id=7,.actor_uid=1,.target_uid=2,.outcome=FOREST_MEMORY_INVITE_DECLINED}));
    forest_attribution_t w;
    assert(forest_attribution_begin(&w,&m));
    float initial = forest_peer_expectation(&m,2,1700);
    assert(!forest_attribution_interest(&w,&m,1500,PEER_POND,.7f));
    assert(forest_attribution_interest(&w,&m,1700,PEER_POND,.7f));
    assert(!forest_attribution_interest(&w,&m,1800,PEER_HOP,.7f));
    const forest_memory_entry_t *e=forest_memory_recent(&m,0);
    assert(forest_attribution_belief(e).interest==54 && forest_peer_expectation(&m,2,1700)>initial);
    forest_attribution_observe(&w,&m,1900,CUE_EATING);
    assert(forest_attribution_observe(&w,&m,2500,CUE_EATING));
    forest_belief_t b=forest_attribution_belief(e);
    assert(b.hunger>50 && !b.interest && e->outcome==FOREST_MEMORY_INVITE_DECLINED && m.count==1);
}

static void timing(void) {
    forest_memory_t memories[2];
    for (int i=0;i<2;i++) forest_memory_init(&memories[i],i+1);
    int changed=0;
    for (unsigned seed=1;seed<=1000;seed++) {
        forest_interaction_t base,active;
        forest_interaction_init(&base,seed);
        active=base;
        forest_social_actor_t actors[2]={{.energy=7,.sociable=.2f},{.energy=7,.sociable=.9f}};
        forest_invite_probe_t p[2]={0}, q[2]={0};
        forest_social_event_t first=forest_interaction_decide(&base,1000,42,actors,memories,p);
        actors[0].peer_match=.75f;
        forest_social_event_t second=forest_interaction_decide(&active,1000,42,actors,memories,q);
        for (int i=0;i<2;i++) {
            assert(p[i].roll==q[i].roll && p[i].willingness==q[i].before_timing);
            assert(q[i].would_invite==(first.kind==FOREST_SOCIAL_INVITE && first.actor==i));
        }
        if (first.kind!=second.kind || first.actor!=second.actor) changed++;
        assert(!memcmp(base.rng,active.rng,sizeof base.rng));
    }
    assert(changed>0 && changed<1000);
    printf("peer timing: %d/1000 changed winners, paired rule checks\n",changed);
}

int main(void) {
    perception(); correction(); revised_interpretation(); timing();
    printf("peer interest OK: %zu bytes for both profiles and mode, memory entry %zu\n",
           2*sizeof(peer_interest_t)+sizeof(peer_mode_t),sizeof(forest_memory_entry_t));
}

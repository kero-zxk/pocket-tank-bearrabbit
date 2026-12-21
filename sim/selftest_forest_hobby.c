#include "forest_hobby.h"
#include "forest_interaction.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static forest_hobby_check_t c;
static forest_decision_input_t free_time(void) {
    return (forest_decision_input_t){.previous={.id=GOAL_EXPLORE}, .previous_request=12,
        .previous_current=true, .energy=6, .hunger=2, .food=true, .friend_present=true};
}

static forest_plan_t choose(forest_hobby_t *h, uint64_t ms, float distance, forest_decision_input_t x) {
    return forest_hobby_choose(h,ms,distance,9,false,x,forest_choose_action(x),&c);
}

static void interruption_and_learning(void) {
    forest_hobby_t h;
    forest_hobby_init(&h,1);
    forest_decision_input_t x = free_time();
    x.alone = true;
    assert(choose(&h,0,180,x).source == FOREST_SOURCE_MODEL && !c.sampled);
    assert(choose(&h,100,30,x).motion == FOREST_STUMP_WALK && c.sampled);
    assert(h.relief == 0 && h.played == 0 && !forest_hobby_focus(&h));
    x.step_back=true;
    assert(choose(&h,300,27,x).motion == FOREST_STEP_BACK);
    assert(h.phase == HOBBY_FREE && !h.main.experienced && h.main.preference == .7f);
    x.step_back=false;
    assert(choose(&h,350,27,x).source == FOREST_SOURCE_MODEL && !c.sampled);
    assert(choose(&h,13000,0,x).motion == FOREST_STUMP_PLAY);
    float bored=9;
    for (int i=0;i<100;i++) forest_hobby_play(&h,13000+i*20,.02f,&bored,&c);
    assert(forest_hobby_focus(&h)>0 && h.played>1.99f);
    x.alone=false;
    x.together=true;
    assert(choose(&h,15000,0,x).motion == FOREST_PLAY_TOGETHER && h.phase == HOBBY_PAUSED);
    float prior = bored;
    forest_hobby_play(&h,15020,.02f,&bored,&c);
    assert(bored == prior && forest_hobby_focus(&h)==0);
    x.together=false;
    assert(choose(&h,20000,0,x).motion == FOREST_STUMP_PLAY && h.episode==2);
    for (int i=0;i<150;i++) forest_hobby_play(&h,20000+i*20,.02f,&bored,&c);
    float learned=h.main.preference;
    assert(h.phase==HOBBY_FREE && learned>.7f && learned<=.85f && h.relief>6.99f);
    forest_hobby_play(&h,23000,.02f,&bored,&c);
    assert(h.main.preference==learned && forest_hobby_novelty(&h,23000)<.001f);
    assert(choose(&h,40000,0,x).source==FOREST_SOURCE_MODEL && !c.sampled);
    assert(forest_hobby_novelty(&h,120000)==1);
    h.rng=1;
    assert(choose(&h,120000,0,x).motion==FOREST_STUMP_PLAY);
    bored=.1f;
    for (int i=0;i<100;i++) forest_hobby_play(&h,120000+i*20,.02f,&bored,&c);
    x.energy=3;
    assert(choose(&h,122000,0,x).goal.id==GOAL_REST && h.phase==HOBBY_FREE);
    assert(bored==0 && h.main.preference < learned && h.main.preference >= .55f);
    x=free_time();
    h.rng=1;
    assert(choose(&h,240000,0,x).motion==FOREST_STUMP_PLAY);
    x.hunger=9;
    assert(choose(&h,240100,0,x).goal.id==GOAL_SEEK_FOOD && h.phase==HOBBY_FREE);
}

static void invitations(void) {
    int accepts=0, hobby_declines=0, ordinary=0;
    for (int seed=1;seed<=100;seed++) {
        forest_interaction_t s;
        forest_interaction_init(&s,seed);
        s.phase=FOREST_SOCIAL_WAITING;
        s.inviter=1;
        forest_social_actor_t actors[2]={{.energy=7,.sociable=2.f/9,.hobby_focus=.4f},{.energy=7}};
        forest_memory_t memories[2]={0};
        forest_invite_probe_t probes[2]={0};
        forest_social_event_t e=forest_interaction_decide(&s,500,34,actors,memories,probes);
        float base=.06f+.22f*(1-actors[0].sociable);
        assert(probes[0].sampled && fabsf(probes[0].willingness-(base+.4f*(1-base)))<1e-6f);
        if (e.kind==FOREST_SOCIAL_ACCEPT) accepts++;
        else if (e.reason==FOREST_SOCIAL_HOBBY) {
            assert(probes[0].roll>=base);
            hobby_declines++;
        } else {
            assert(e.reason==FOREST_SOCIAL_WANTS_ALONE && probes[0].roll<base);
            ordinary++;
        }
        s.phase=FOREST_SOCIAL_WAITING;
        actors[0].energy=3;
        assert(forest_interaction_decide(&s,600,34,actors,memories,probes).reason==FOREST_SOCIAL_TIRED);
    }
    assert(accepts && hobby_declines && ordinary);
}

static void rabbit_activities(void) {
    forest_hobby_t h;
    forest_decision_input_t x = free_time();
    x.reply = (goal_t){.id=GOAL_FOLLOW_FRIEND};
    x.reply_current = true;
    x.reply_request = 22;
    const forest_plan_t follow = forest_choose_action(x);
    assert(follow.reason == FOREST_REASON_REPLY);
    int pond=0, hop=0, followed=0;
    for (unsigned i=1; i<3000; i++) {
        forest_rabbit_hobby_init(&h, i);
        forest_plan_t plan = choose(&h,0,15,x);
        assert(c.versus_follow && c.sampled);
        if (plan.motion==FOREST_POND_WALK) pond++;
        else if (plan.motion==FOREST_HOP) hop++;
        else {
            assert(plan.request_id==22 && plan.source==FOREST_SOURCE_MODEL);
            followed++;
        }
    }
    assert(pond && hop && followed);
    forest_rabbit_hobby_init(&h,1);
    assert(choose(&h,0,22,x).motion==FOREST_POND_WALK && c.versus_follow);
    assert(h.played==0 && h.absorbed);
    x.previous=x.reply;
    x.previous_request=22;
    x.reply_request=0;
    uint32_t rng=h.rng;
    assert(choose(&h,10,15,x).motion==FOREST_POND_WALK && rng==h.rng);
    assert(choose(&h,650,0,x).motion==FOREST_POND_WATCH && rng==h.rng);
    float bored=8;
    for (int i=0;i<60;++i) forest_hobby_play(&h,650+i*20,.02f,&bored,&c);
    assert(forest_hobby_focus(&h)>.40f);
    x.together=true;
    assert(choose(&h,1850,0,x).motion==FOREST_PLAY_TOGETHER);
    assert(h.phase==HOBBY_PAUSED && forest_hobby_focus(&h)==0);
    float played=h.played, before=bored;
    forest_hobby_play(&h,2000,.02f,&bored,&c);
    assert(h.played==played && before==bored);
    x.together=false;
    assert(choose(&h,6850,0,x).motion==FOREST_POND_WATCH);
    for (int i=0;i<150;i++) forest_hobby_play(&h,6850+i*20,.02f,&bored,&c);
    assert(h.phase==HOBBY_FREE && h.main.preference>.7f && h.hop.preference==.4f);
    assert(forest_interest_novelty(&h.main,10000)<.01f && forest_interest_novelty(&h.hop,10000)==1);
    assert(choose(&h,10000,0,x).source==FOREST_SOURCE_MODEL && !c.sampled);
    x=free_time();
    float old=h.main.preference;
    h.rng=1;
    assert(choose(&h,47000,200,x).motion!=FOREST_POND_WALK && c.pond_probability==0);
    // Only a hop can start far from the water. Use a seed with a low first draw.
    forest_rabbit_hobby_init(&h,1972);
    assert(choose(&h,0,220,x).motion==FOREST_HOP);
    for (int i=0;i<102;i++) forest_hobby_play(&h,i*20,.02f,&bored,&c);
    assert(h.phase==HOBBY_FREE && h.hop.experienced && !h.main.experienced);
    assert(h.main.preference==.7f && h.hop.preference!=.4f && h.hop.preference<old);
    forest_rabbit_hobby_init(&h,1);
    assert(forest_hobby_choose(&h,0,0,3,false,x,forest_choose_action(x),&c).motion==FOREST_POND_WATCH);
    forest_hobby_play(&h,0,.02f,&bored,&c);
    assert(forest_hobby_focus(&h)<=.12f && !h.absorbed);
    x.reply_request=23;
    x.reply_current=true;
    x.reply.id=GOAL_FOLLOW_FRIEND;
    h.rng=1200;
    assert(choose(&h,20,0,x).request_id==23 && c.continuing && c.versus_follow);
    assert(h.phase==HOBBY_FREE && h.main.preference==.7f);
    forest_rabbit_hobby_init(&h,1);
    x.defer_follow=true;
    assert(choose(&h,0,5,x).reason==FOREST_REASON_EXPERIENCE && !c.sampled);
    x.defer_follow=false;
    x.energy=3;
    assert(choose(&h,10,5,x).goal.id==GOAL_REST && !c.sampled);
    x.hunger=9;
    assert(choose(&h,20,5,x).goal.id==GOAL_SEEK_FOOD && !c.sampled);
    x.eating=true;
    assert(choose(&h,40,5,x).reason==FOREST_REASON_EATING && !c.sampled);
    // Identical fresh suggestion and draw. An absorbed Rabbit stays while a distracted one follows.
    forest_hobby_t quiet, focused;
    forest_rabbit_hobby_init(&quiet,1);
    forest_rabbit_hobby_init(&focused,1);
    x=free_time();
    assert(forest_hobby_choose(&quiet,0,0,3,false,x,forest_choose_action(x),&c).motion==FOREST_POND_WATCH);
    assert(choose(&focused,0,0,x).motion==FOREST_POND_WATCH);
    float b1=3,b2=9;
    forest_hobby_play(&quiet,0,.02f,&b1,&c);
    forest_hobby_play(&focused,0,.02f,&b2,&c);
    x.reply.id=GOAL_FOLLOW_FRIEND;
    x.reply_request=88;
    x.reply_current=true;
    quiet.rng=focused.rng=800;
    assert(choose(&quiet,20,0,x).request_id==88 && c.versus_follow);
    float draw=c.roll;
    assert(choose(&focused,20,0,x).motion==FOREST_POND_WATCH && c.versus_follow && c.roll==draw);
    x.reply_request=0;
    x.energy=3;
    assert(choose(&focused,40,0,x).goal.id==GOAL_REST && focused.phase==HOBBY_FREE);
}

int main(void) {
    rabbit_activities();
    interruption_and_learning();
    invitations();
    printf("Stump, pond, hop and follow competition passed. Per actor %zu B\n",sizeof(forest_hobby_t));
}

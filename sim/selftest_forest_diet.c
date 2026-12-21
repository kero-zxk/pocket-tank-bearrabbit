#include "forest_diet.h"
#include <assert.h>
#include <stdio.h>

static forest_decision_input_t base(void) {
    return (forest_decision_input_t){.previous={.id=GOAL_EXPLORE}, .previous_request=1,
        .previous_current=true, .food=true, .friend_present=true, .energy=7, .hunger=.6f};
}

static forest_food_check_t check;
static forest_plan_t choose(forest_diet_t *d, forest_decision_input_t x, int ms, bool busy, int food, float dist) {
    return forest_food_choice(d, ms, food, dist, busy, x, forest_choose_action(x), &check);
}

int main(void) {
    for (int i=0; i<10; ++i)
        assert(forest_metabolism(DIET_PREFERENCES, i/9.f) == .0135f);
    assert(forest_metabolism(DIET_LEGACY, 0) < forest_metabolism(DIET_LEGACY, 1));
    forest_diet_t normal, high;
    forest_diet_init(&normal, false, 1);
    forest_diet_init(&high, true, 1);
    forest_decision_input_t x = base();
    assert(choose(&high, x, 1, true, 0, 20).goal.id == GOAL_EXPLORE);
    assert(choose(&high, x, 2, false, 0, 57).goal.id == GOAL_EXPLORE);
    x.alone=true;
    assert(choose(&high,x,3,false,0,20).source == FOREST_SOURCE_MODEL);
    x.alone=false;
    x.together=true;
    assert(choose(&high,x,4,false,0,20).motion == FOREST_PLAY_TOGETHER);
    x.together=false;
    x.resting=true;
    assert(choose(&high,x,5,false,0,20).goal.id == GOAL_EXPLORE);
    x.resting=false;
    x.energy=3.2f;
    assert(choose(&high,x,6,false,0,20).goal.id == GOAL_REST);
    x.energy=7;
    assert(high.rng == 1);
    // Same draw, low hunger. Only the high-interest actor accepts this opportunity.
    assert(choose(&normal,x,10,false,0,25).goal.id == GOAL_EXPLORE);
    float draw=check.roll;
    assert(choose(&high,x,10,false,0,25).source == FOREST_SOURCE_FOOD_RULE);
    assert(check.roll == draw && check.event == FOOD_NEARBY);
    assert(choose(&high,x,11,false,0,24).goal.id == GOAL_SEEK_FOOD && check.event == FOOD_NONE);
    // The other actor took the food. No retargeting across the world.
    assert(choose(&high,x,12,false,1,90).goal.id == GOAL_EXPLORE);
    assert(choose(&high,x,100,false,0,25).goal.id == GOAL_EXPLORE && check.event == FOOD_NONE);
    forest_diet_ate(&high, 1000, FOREST_SOURCE_FOOD_RULE, 0);
    x.eating=true;
    assert(choose(&high,x,1200,false,1,40).source == FOREST_SOURCE_FOOD_RULE);
    x.eating=false;
    x.reply_current=true;
    x.reply_request=2;
    x.reply.id=GOAL_SEEK_FOOD;
    assert(choose(&high,x,60999,false,1,40).goal.id != GOAL_SEEK_FOOD && check.event == FOOD_COOLDOWN);
    x.previous.id=GOAL_SEEK_FOOD;
    x.reply_request=0;
    assert(choose(&high,x,60999,false,1,40).reason == FOREST_REASON_SATIATED);
    x.hunger=2.02f;
    assert(choose(&high,x,60999,false,1,40).reason == FOREST_REASON_SATIATED);
    forest_diet_ate(&high, 1000, FOREST_SOURCE_MODEL, 1);
    assert(choose(&high,x,61000,false,1,40).goal.id == GOAL_COUNT && check.event == FOOD_SPENT);
    x.hunger=9;
    assert(choose(&high,x,60999,false,1,40).goal.id == GOAL_SEEK_FOOD && check.event == FOOD_NONE);
    x.hunger=2.1f;
    x.reply_request=3;
    assert(choose(&high,x,61000,false,1,40).request_id == 3 && check.event == FOOD_NONE);
    x.hunger=1;
    assert(choose(&high,x,61000,false,1,40).request_id == 3 && check.event == FOOD_MODEL_CHECK);
    assert(choose(&normal,x,61000,false,1,40).reason == FOREST_REASON_SATIATED);
    printf("Forest diet: metabolism, optional snacks, protection, target loss, source, cooldown and hunger pass. Two actors %zu B\n",2*sizeof normal);
}

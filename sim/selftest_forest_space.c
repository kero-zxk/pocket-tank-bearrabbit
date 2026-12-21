#include "forest_space.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    forest_space_t a = {0}, b = {0};
    assert(forest_space_estimate(&a, 1) == 50 && !forest_space_recent(&a, 1));
    forest_space_begin(&a, 1, 10);
    assert(forest_space_recent(&a, 10009) && !forest_space_recent(&a, 10010));
    assert(!forest_space_watch(&a, 20, true, 0, 10));  // stationary visitor
    assert(!forest_space_watch(&a, 30, true, 5, 0));   // no visible reaction
    assert(!forest_space_watch(&a, 40, false, 1, 10)); // asleep or distant
    assert(!forest_space_watch(&a, 50, true, 0, 7));
    assert(!forest_space_watch(&a, 60, false, 0, 1));
    assert(!forest_space_watch(&a, 70, true, 0, 1));
    assert(forest_space_watch(&a, 80, true, 0, 7) == SPACE_RETREAT);
    forest_space_begin(&a, 1, 90);
    assert(!forest_space_watch(&a, 100, true, 5, 9));
    assert(!forest_space_return(&a, 11000, true));
    assert(forest_space_estimate(&a, 80) == 56 && forest_space_estimate(&b, 80) == 50);
    assert(forest_space_estimate(&a, 300080) == 53 && forest_space_estimate(&a, 600080) == 50);
    forest_space_begin(&b, 2, 20000);
    assert(!forest_space_return(&b, 36001, true));
    forest_space_begin(&b, 3, 40000);
    assert(!forest_space_return(&b, 51000, false));
    assert(forest_space_estimate(&b, 51000) == 50);
    forest_space_begin(&b, 4, 60000);
    assert(forest_space_return(&b, 72000, true) == SPACE_LATE_RETURN);
    assert(forest_space_estimate(&b, 72000) == 49);
    forest_space_begin(&b, 5, 80000);
    assert(!forest_space_watch(&b, 85000, true, 6, 0));
    assert(forest_space_return(&b, 91000, true) == SPACE_RETURN);
    assert(forest_space_estimate(&b, 91000) < 47);
    for (unsigned k = 6; k < 100; k++) {
        forest_space_begin(&b, k, k*20000);
        assert(forest_space_watch(&b, k*20000 + 500, true, 9, 9) == SPACE_RETREAT);
    }
    assert(forest_space_estimate(&b, 1980500) == 100);
    for (int role = 0; role < 2; role++) {
        float social = (role ? 8.f : 2.f)/9;
        float normal = forest_space_defer(.2f, 50, social);
        assert(normal < forest_space_defer(.2f, 80, social));
        assert(normal > forest_space_defer(.2f, 20, social));
        assert(forest_space_defer(.85f, 100, social) <= .85f);
        assert(forest_space_defer(0, 0, social) > 0);
    }
    forest_boundary_t edge = {0};
    forest_boundary_begin(&edge, 100);
    assert(!forest_boundary_notice(&edge, 200, 10, 34, 0, .2f, false));
    assert(!forest_boundary_notice(&edge, 300, 10, 80, 0, .2f, true));
    assert(forest_boundary_notice(&edge, 400, 6, 34, 0, .2f, true));
    assert(!forest_boundary_notice(&edge, 1200, 7, 34, 0, .2f, true));
    assert(edge.move_until == 920);
    printf("Space learning OK. Two observers and two boundaries: %zu B\n", 2*(sizeof a+sizeof edge));
}

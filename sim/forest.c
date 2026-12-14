/* Minimal land world. tank_t provides the original v4 perception fields.
 * The sprite anchor follows the same foot position used for movement. */
#include "forest.h"
#include "forest_sprites.h"
#include "advisor.h"
#include "advisor_core.h"
#include "render.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FOOD_COUNT = 3, LAND_MARGIN = 24, LAND_TOP = 54 };

typedef struct { float x, y; } point_t;
typedef struct {
    float foot_radius;
    float eat_left;
    float distance;
    unsigned replies;
    phase_t phase;
} land_actor_t;

typedef struct {
    tank_t senses;
    land_actor_t actors[ACTOR_COUNT];
    point_t rest[ACTOR_COUNT];
} forest_t;

typedef struct {
    int bold[ACTOR_COUNT], social[ACTOR_COUNT], seconds;
    bool headless;
} options_t;

static const char *const species[ACTOR_COUNT] = {"Bear", "Rabbit"};
static const char *const phases[] = {"idle", "walk", "rest", "eat", "play"};

static float clamp(float value, float min, float max) {
    return fminf(max, fmaxf(min, value));
}

static point_t land_bounds(point_t point, float radius) {
    return (point_t){
        clamp(point.x, LAND_MARGIN + radius, TANK_W - LAND_MARGIN - radius),
        clamp(point.y, LAND_TOP + radius, TANK_BOT - LAND_MARGIN - radius),
    };
}

static bool read_number(const char *text, int min, int max, int *result) {
    char *end;
    long value = strtol(text, &end, 10);
    if (end == text || *end || value < min || value > max) return false;
    *result = (int)value;
    return true;
}

static bool read_options(options_t *options, int argc, char **argv) {
    for (int a = 1; a < argc; a++) {
        const char *arg = argv[a];
        int *setting = NULL, max = 9, min = 0;
        if (!strcmp(arg, "--forest")) continue;
        if (!strcmp(arg, "--headless")) { options->headless = true; continue; }
        if (!strcmp(arg, "--narrate")) { advisor_llm_narrate = true; continue; }
        if (!strcmp(arg, "--debug-decisions")) { advisor_llm_trace_decisions = true; continue; }
        if (!strcmp(arg, "--greedy")) { advisor_core_sample = false; continue; }
        if (!strcmp(arg, "--bear-bold")) setting = &options->bold[BEAR];
        if (!strcmp(arg, "--bear-social")) setting = &options->social[BEAR];
        if (!strcmp(arg, "--rabbit-bold")) setting = &options->bold[RABBIT];
        if (!strcmp(arg, "--rabbit-social")) setting = &options->social[RABBIT];
        if (!strcmp(arg, "--seconds")) { setting = &options->seconds; min = 1; max = 3600; }
        if (!setting || a + 1 == argc || !read_number(argv[++a], min, max, setting)) {
            fprintf(stderr, "Pocket Forest: invalid option or value for %s\n", arg);
            return false;
        }
    }
    if (options->headless && !options->seconds) {
        fputs("Pocket Forest: --headless requires --seconds 1..3600\n", stderr);
        return false;
    }
    return true;
}

static void forest_init(forest_t *forest, const options_t *options) {
    tank_t *t = &forest->senses;
    t->rng = 4321;
    t->n_fish = ACTOR_COUNT;
    t->reef_x = TANK_W * .30f; t->reef_y = TANK_BOT * .37f;
    t->bubble_x = TANK_W * .73f; t->bubble_y = TANK_BOT * .40f;
    forest->rest[BEAR] = (point_t){TANK_W * .25f, TANK_BOT * .73f};
    forest->rest[RABBIT] = (point_t){TANK_W * .75f, TANK_BOT * .73f};
    t->food[0] = (food_t){.x = TANK_W * .43f, .y = TANK_BOT * .33f, .alive = true};
    t->food[1] = (food_t){.x = TANK_W * .57f, .y = TANK_BOT * .68f, .alive = true};
    t->food[2] = (food_t){.x = TANK_W * .51f, .y = TANK_BOT * .54f, .alive = true};

    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &t->fish[i];
        tank_set_name(t, i, species[i]);
        f->x = TANK_W * (i == BEAR ? .29f : .70f);
        f->y = TANK_BOT * .57f;
        f->heading = i == BEAR ? 0 : 3.14159265f;
        f->bold = f->bold0 = options->bold[i] / 9.0f;
        f->sociable = f->sociable0 = options->social[i] / 9.0f;
        f->stage = STAGE_ADULT;
        f->hunger = 5.5f;
        f->energy = 7;
        f->curiosity = 6;
        f->trust = 5;
        f->parent_a = f->parent_b = -1;
        f->goal = (goal_t){GOAL_EXPLORE, 3, 1, GOAL_COUNT};
        f->goal_prev = GOAL_COUNT;
        f->ask_age = ADVISOR_IDLE_CEILING + 1;
        f->zone_last = -1;
        for (int z = 0; z < 6; z++) f->zone_seen[z] = -(float)((z * 17 + i * 23) % 6);
        forest->actors[i].foot_radius = 11;
    }
    tank_ensure_ids(t);
}

static int band(float value) { return value < 3.5f ? 0 : value < 7 ? 1 : 2; }

static bool can_execute(goal_id_t goal, int food, int friend_idx) {
    return (unsigned)goal < GOAL_COUNT && goal != GOAL_FLEE_SHADOW &&
           (goal != GOAL_SEEK_FOOD || food >= 0) &&
           (goal != GOAL_FOLLOW_FRIEND || friend_idx >= 0);
}

static void adopt_goal(fish_t *f, goal_t next) {
    if (next.id != f->goal.id) {
        if (next.id != f->goal_prev) f->bored = fmaxf(0, f->bored - BORED_NEW_GOAL);
        f->goal_prev = f->goal.id;
        f->goal_age = 0;
        f->explore_set = false;
    }
    f->goal = next;
}

static point_t explore_target(fish_t *f, float clock, bool play) {
    if (!f->explore_set || tank_dist(f->x, f->y, f->explore_x, f->explore_y) < 2) {
        int oldest = 0;
        for (int zone = 1; zone < 6; zone++)
            if (f->zone_seen[zone] < f->zone_seen[oldest]) oldest = zone;
        f->zone_seen[oldest] = clock;
        f->explore_x = (oldest % 3 + .5f) * TANK_W / 3;
        f->explore_y = (oldest / 3 + .5f) * TANK_BOT / 2;
        if (play) f->explore_x = (f->explore_x + f->x) * .5f;
        f->explore_set = true;
    }
    return (point_t){f->explore_x, f->explore_y};
}

static point_t action_target(forest_t *forest, int i, int food, int friend_idx) {
    tank_t *t = &forest->senses;
    fish_t *f = &t->fish[i];
    float gap = forest->actors[i].foot_radius;
    float side = i == BEAR ? -1 : 1;
    switch (f->goal.id) {
    case GOAL_SEEK_FOOD: return (point_t){t->food[food].x, t->food[food].y};
    case GOAL_FOLLOW_FRIEND: {
        const fish_t *other = &t->fish[friend_idx];
        gap += forest->actors[friend_idx].foot_radius + 12;
        float dx = f->x - other->x, dy = f->y - other->y;
        float d = hypotf(dx, dy);
        if (d < .01f) return (point_t){other->x + side * gap, other->y};
        if (d <= gap) return (point_t){f->x, f->y};
        return (point_t){other->x + dx * gap / d, other->y + dy * gap / d};
    }
    case GOAL_INSPECT_REEF: return (point_t){t->reef_x + side * (gap + 4), t->reef_y};
    case GOAL_VISIT_BUBBLES: return (point_t){t->bubble_x + side * (gap + 4), t->bubble_y};
    case GOAL_REST: return forest->rest[i];
    case GOAL_DART_PLAY: case GOAL_EXPLORE: return explore_target(f, t->clock, f->goal.id == GOAL_DART_PLAY);
    default: return (point_t){f->x, f->y};
    }
}

static goal_t step_action(forest_t *forest, int i, float dt) {
    tank_t *t = &forest->senses;
    fish_t *f = &t->fish[i];
    land_actor_t *actor = &forest->actors[i];
    int food = tank_nearest_food(t, f, NULL), friend_idx = tank_nearest_friend(t, i, NULL);
    goal_t action = f->goal;
    actor->phase = IDLE;
    f->speed = f->target_speed = 0;

    if (actor->eat_left > 0) {
        actor->eat_left -= dt;
        actor->phase = EATING;
        action.id = GOAL_SEEK_FOOD;
    } else if (can_execute(f->goal.id, food, friend_idx)) {
        point_t target = land_bounds(action_target(forest, i, food, friend_idx), actor->foot_radius);
        float dx = target.x - f->x, dy = target.y - f->y, d = hypotf(dx, dy);
        const bool playing = f->goal.id == GOAL_DART_PLAY;
        if (d > .25f) {
            f->heading = atan2f(dy, dx);
            f->target_speed = (playing ? 62.0f : 34.0f) * (.8f + f->goal.urgency * .05f);
            float step = fminf(d, f->target_speed * dt);
            f->x += dx * step / d;
            f->y += dy * step / d;
            f->speed = step / dt;
            actor->distance += step;
            actor->phase = playing ? PLAYING : WALK;
        }

        if (f->goal.id == GOAL_SEEK_FOOD &&
            tank_dist(f->x, f->y, t->food[food].x, t->food[food].y) <= actor->foot_radius + 4) {
            t->food[food].alive = false;
            t->food[food].age = 0;
            f->eaten++;
            f->hunger = fmaxf(0, f->hunger - 4.3f);
            f->energy = fminf(10, f->energy + 1);
            actor->eat_left = .8f;
            actor->phase = EATING;
        }
        if (f->goal.id == GOAL_REST && d <= .25f) actor->phase = RESTING;
    } else {
        action.id = GOAL_COUNT;
    }

    f->hunger = clamp(f->hunger + dt * (.01f + .007f * f->bold), 0, 10);
    f->energy = clamp(f->energy + dt * (actor->phase == RESTING ? .30f : -.012f - f->speed / 4000), 0, 10);
    f->curiosity = clamp(f->curiosity + dt * (action.id == GOAL_EXPLORE ? .08f : -.025f), 0, 10);
    f->stress = fmaxf(0, f->stress - dt * (actor->phase == RESTING ? .48f : .18f));
    f->bored = clamp(f->bored + dt * (actor->phase == EATING ? -BORED_RELIEF_PER_S : BORED_PER_S), 0, 10);
    int zone = (int)(f->x * 3 / TANK_W) + 3 * (int)(f->y * 2 / TANK_BOT);
    if (zone != f->zone_last && t->clock - f->zone_seen[zone] > BORED_ZONE_STALE_S)
        f->bored = fmaxf(0, f->bored - BORED_NEW_ZONE);
    f->zone_last = zone;
    f->zone_seen[zone] = t->clock;
    return action;
}

static const char *goal_name(goal_id_t id) {
    return (unsigned)id < GOAL_COUNT ? GOAL_NAMES[id] : "none";
}

static void forest_tick(forest_t *forest, float dt) {
    tank_t *t = &forest->senses;
    t->clock += dt;
    for (int i = 0; i < FOOD_COUNT; i++) {
        food_t *pellet = &t->food[i];
        if (!pellet->alive && (pellet->age += dt) >= 18) pellet->alive = true;
    }

    goal_t replies[ACTOR_COUNT], actions[N_FISH_SLOTS] = {0};
    bool delivered[ACTOR_COUNT], adopted[ACTOR_COUNT] = {false};
    for (int i = 0; i < ACTOR_COUNT; i++) {
        fish_t *f = &t->fish[i];
        f->goal_age += dt;
        f->ask_age += dt;
        float distance;
        int food = tank_nearest_food(t, f, &distance);
        int friend_idx = tank_nearest_friend(t, i, NULL);
        unsigned food_band = food < 0 || band(f->hunger) == 0 ? 0 : distance < 70 ? 2 : 1;
        unsigned signature = (unsigned)band(f->hunger) | (unsigned)band(f->energy) << 2 |
                             (unsigned)band(f->stress) << 4 | food_band << 6 |
                             (unsigned)band(f->curiosity) << 8 | (unsigned)band(f->bored) << 10;
        bool urgent = f->hunger > 8 && food >= 0 && f->goal.id != GOAL_SEEK_FOOD &&
                      f->goal_age > .8f && f->ask_age > .5f;
        bool unavailable = !can_execute(f->goal.id, food, friend_idx);
        bool request = f->ask_age > ADVISOR_IDLE_CEILING || urgent ||
                       (f->ask_age > ADVISOR_MIN_INTERVAL && (signature != f->sig || unavailable));
        delivered[i] = advisor_llm_poll(t, i, request, &replies[i]);
        if (request) { f->sig = signature; f->ask_age = 0; }
        if (delivered[i]) {
            forest->actors[i].replies++;
            adopted[i] = can_execute(replies[i].id, food, friend_idx);
            if (adopted[i]) adopt_goal(f, replies[i]);
        }
    }

    for (int i = 0; i < ACTOR_COUNT; i++) {
        actions[i] = step_action(forest, i, dt);
        const fish_t *f = &t->fish[i];
        if (delivered[i] && (advisor_llm_narrate || advisor_llm_trace_decisions)) {
            printf("forest-decision species=%s uid=%08" PRIx32
                   " source=%s model_goal=%s action_goal=%s phase=%s x=%.2f y=%.2f hunger=%.3f energy=%.3f\n",
                   species[i], f->uid, adopted[i] ? "model" : "fallback",
                   goal_name(replies[i].id), goal_name(actions[i].id), phases[forest->actors[i].phase],
                   f->x, f->y, f->hunger, f->energy);
        }
    }
    if (advisor_llm_trace_decisions) advisor_llm_trace_after_tick_with_actions(t, actions);
}

static void patch(uint16_t *pixels, int x, int y, int width, int height, uint16_t color) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + width > TANK_W ? TANK_W : x + width;
    int y1 = y + height > TANK_H ? TANK_H : y + height;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) pixels[j * TANK_W + i] = color;
}

static void footprint(uint16_t *pixels, int x, int y, int radius, uint16_t color) {
    int outer = radius * radius, inner = (radius - 1) * (radius - 1);
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 > inner && d2 <= outer) patch(pixels, x + dx, y + dy, 1, 1, color);
        }
    }
}

static bool forest_draw(const forest_t *forest, forest_sprites_t *sprites, uint16_t *pixels, uint64_t now_ms) {
    const tank_t *t = &forest->senses;
    static const forest_food_sprite_t food_art[FOOD_COUNT] = {FOOD_DUMPLING, FOOD_DUMPLING, FOOD_NIAN_GAO};
    patch(pixels, 0, 0, TANK_W, TANK_H, 0x10a3);
    if (!forest_trees_draw(sprites) ||
        !forest_prop_draw(sprites, FOREST_STUMP, (int)t->reef_x, (int)t->reef_y) ||
        !forest_prop_draw(sprites, FOREST_POND, (int)t->bubble_x, (int)t->bubble_y) ||
        !forest_prop_draw(sprites, FOREST_BEAR_LEAVES, (int)forest->rest[BEAR].x, (int)forest->rest[BEAR].y) ||
        !forest_prop_draw(sprites, FOREST_RABBIT_LEAVES, (int)forest->rest[RABBIT].x, (int)forest->rest[RABBIT].y))
        return false;
    for (int i = 0; i < FOOD_COUNT; i++) {
        const food_t *food = &t->food[i];
        if (food->alive && !forest_food_draw(sprites, food_art[i], (int)food->x, (int)food->y))
            return false;
    }
    if (advisor_llm_trace_decisions) {
        for (int i = 0; i < ACTOR_COUNT; i++) {
            const fish_t *f = &t->fish[i];
            footprint(pixels, (int)f->x, (int)f->y, (int)forest->actors[i].foot_radius, 0x7bef);
        }
    }

    // Draw the character whose feet are farther up the screen first.
    const int first = t->fish[BEAR].y <= t->fish[RABBIT].y ? BEAR : RABBIT;
    const int draw_order[] = {first, first == BEAR ? RABBIT : BEAR};
    for (int i = 0; i < ACTOR_COUNT; i++) {
        int actor = draw_order[i];
        const fish_t *f = &t->fish[actor];
        if (!forest_sprite_draw(sprites, actor, forest->actors[actor].phase, (int)f->x, (int)f->y, now_ms))
            return false;
    }

    if (!advisor_llm_trace_decisions) return true;
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &t->fish[i];
        const land_actor_t *actor = &forest->actors[i];
        int x = (int)f->x, y = (int)f->y, radius = (int)actor->foot_radius;
        char label[24];
        snprintf(label, sizeof label, "%s %s", species[i], phases[actor->phase]);
        int label_width = (int)strlen(label) * 6;
        int label_x = (int)clamp(x - label_width / 2, 0, TANK_W - label_width);
        render_text(pixels, TANK_W, label_x, y + radius + 5, 1, 0xeeeeee, label);
    }
    return true;
}

int forest_run(int argc, char **argv, uint16_t *pixels, bool (*open_window)(void), void (*present)(void)) {
    options_t options = {
        .bold = {[BEAR] = 8, [RABBIT] = 2},
        .social = {[BEAR] = 2, [RABBIT] = 8},
    };
    if (!read_options(&options, argc, argv)) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!advisor_llm_init("../model/out/model_q4.bin", "../model/out/tokenizer.bin") || advisor_core_schema() != 4) {
        fputs("Pocket Forest: the original v4 weights and tokenizer are required. Start from sim/.\n", stderr);
        return 1;
    }
    forest_sprites_t sprites = {0};
    if (!options.headless && (!forest_sprites_open(&sprites, pixels) || !open_window())) {
        forest_sprites_close(&sprites);
        return 1;
    }

    forest_t forest = {0};
    forest_init(&forest, &options);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &forest.senses.fish[i];
        int width, height;
        forest_sprite_size(i, &width, &height);
        printf("forest-start species=%s uid=%08" PRIx32 " bold=%d social=%d footprint=%.0f visual=%dx%d x=%.2f y=%.2f\n",
               species[i], f->uid, options.bold[i], options.social[i], forest.actors[i].foot_radius,
               width, height, f->x, f->y);
    }

    int status = 0;
    uint64_t started = SDL_GetTicksNS(), previous = started;
    for (;;) {
        if (!options.headless) {
            SDL_Event event;
            while (SDL_PollEvent(&event))
                if (event.type == SDL_EVENT_QUIT ||
                    (event.type == SDL_EVENT_KEY_DOWN &&
                     (event.key.key == SDLK_ESCAPE || event.key.key == SDLK_Q))) goto done;
        }
        uint64_t now = SDL_GetTicksNS();
        float dt = (float)(now - previous) / 1000000000.0f;
        if (dt >= 1.0f / 60) {
            previous = now;
            forest_tick(&forest, fminf(dt, .05f));
            if (!options.headless) {
                if (!forest_draw(&forest, &sprites, pixels, now / 1000000u)) {
                    fprintf(stderr, "Pocket Forest: sprite draw failed: %s\n", SDL_GetError());
                    status = 1;
                    break;
                }
                present();
            }
        }
        if (options.seconds && now - started >= (uint64_t)options.seconds * 1000000000u) break;
        SDL_Delay(2);
    }

done:
    if (!options.headless) forest_sprites_close(&sprites);
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &forest.senses.fish[i];
        printf("forest-summary species=%s uid=%08" PRIx32
               " replies=%u traveled=%.2f x=%.2f y=%.2f hunger=%.3f energy=%.3f eaten=%d\n",
               species[i], f->uid, forest.actors[i].replies, forest.actors[i].distance,
               f->x, f->y, f->hunger, f->energy, f->eaten);
    }
    return status;
}

#include "forest_sprites.h"
#include "tank.h"
#include <stdio.h>

typedef struct { unsigned until_ms; int frame, dy; } sprite_step_t;
typedef struct {
    const sprite_step_t *steps;
    int count;
    unsigned duration_ms;
} sprite_sequence_t;
typedef struct {
    const char *path;
    int frame_count, end_frame;
    sprite_sequence_t once, loop;
} sprite_action_t;
typedef struct {
    int width, height, anchor_x, anchor_y;
    sprite_action_t actions[PHASE_COUNT];
} sprite_info_t;

#include "forest_animations.inc"

enum { FOOD_SPRITE_SIZE = 16 };

static const struct {
    const char *path;
    int width, height, anchor_x, anchor_y;
} scenery_props[FOREST_PROP_COUNT] = {
    [FOREST_STUMP] = {"../assets/forest/scenery/stump.png", 31, 24, 15, 24},
    [FOREST_POND] = {"../assets/forest/scenery/pond.png", 45, 26, 22, 13},
    [FOREST_BEAR_LEAVES] = {"../assets/forest/scenery/bear-leaves.png", 39, 19, 19, 9},
    [FOREST_RABBIT_LEAVES] = {"../assets/forest/scenery/rabbit-leaves.png", 39, 19, 19, 9},
};

#if SDL_VERSION_ATLEAST(3, 4, 0)
static SDL_Surface *load_sprite(const char *path, int width, int height) {
    SDL_Surface *sprite = SDL_LoadPNG(path);
    if (!sprite) {
        fprintf(stderr, "Pocket Forest: cannot load %s: %s\n", path, SDL_GetError());
        return NULL;
    }
    if (sprite->w != width || sprite->h != height) {
        fprintf(stderr, "Pocket Forest: %s is %dx%d, expected %dx%d\n",
                path, sprite->w, sprite->h, width, height);
    } else if (SDL_SetSurfaceBlendMode(sprite, SDL_BLENDMODE_BLEND)) {
        return sprite;
    } else {
        fprintf(stderr, "Pocket Forest: cannot blend %s: %s\n", path, SDL_GetError());
    }
    SDL_DestroySurface(sprite);
    return NULL;
}
#endif

bool forest_sprites_open(forest_sprites_t *sprites, uint16_t *pixels) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    sprites->canvas = SDL_CreateSurfaceFrom(TANK_W, TANK_H, SDL_PIXELFORMAT_RGB565, pixels, TANK_W * 2);
    if (!sprites->canvas) {
        fprintf(stderr, "Pocket Forest: cannot wrap the RGB565 canvas: %s\n", SDL_GetError());
        return false;
    }
    for (int actor = 0; actor < ACTOR_COUNT; actor++) {
        const sprite_info_t *info = &sprite_info[actor];
        sprites->phase[actor] = PHASE_COUNT;
        for (int phase = 0; phase < PHASE_COUNT; phase++) {
            const sprite_action_t *action = &info->actions[phase];
            sprites->sheets[actor][phase] = load_sprite(action->path, info->width * action->frame_count, info->height);
            if (!sprites->sheets[actor][phase]) return false;
        }
    }
    static const char *const food_paths[FOOD_SPRITE_COUNT] = {
        [FOOD_DUMPLING] = "../assets/forest/food/dumpling.png",
        [FOOD_NIAN_GAO] = "../assets/forest/food/nian-gao.png",
    };
    for (int i = 0; i < FOOD_SPRITE_COUNT; i++) {
        sprites->food[i] = load_sprite(food_paths[i], FOOD_SPRITE_SIZE, FOOD_SPRITE_SIZE);
        if (!sprites->food[i]) return false;
    }
    sprites->trees = load_sprite("../assets/forest/scenery/trees.png", 448, 368);
    if (!sprites->trees) return false;
    for (int i = 0; i < FOREST_PROP_COUNT; i++) {
        sprites->props[i] = load_sprite(scenery_props[i].path, scenery_props[i].width, scenery_props[i].height);
        if (!sprites->props[i]) return false;
    }
    return true;
#else
    fputs("Pocket Forest: sprites require SDL 3.4 or newer. Use --headless for model-only runs.\n", stderr);
    return false;
#endif
}

void forest_sprites_close(forest_sprites_t *sprites) {
    for (int actor = 0; actor < ACTOR_COUNT; actor++)
        for (int phase = 0; phase < PHASE_COUNT; phase++)
            SDL_DestroySurface(sprites->sheets[actor][phase]);
    for (int i = 0; i < FOOD_SPRITE_COUNT; i++)
        SDL_DestroySurface(sprites->food[i]);
    for (int i = 0; i < FOREST_PROP_COUNT; i++)
        SDL_DestroySurface(sprites->props[i]);
    SDL_DestroySurface(sprites->trees);
    SDL_DestroySurface(sprites->canvas);
}

void forest_sprite_size(int actor, int *width, int *height) {
    *width = sprite_info[actor].width;
    *height = sprite_info[actor].height;
}

static sprite_step_t frame_at(const sprite_action_t *action, uint64_t elapsed_ms) {
    const sprite_sequence_t *sequence = &action->once;
    if (elapsed_ms >= sequence->duration_ms) {
        elapsed_ms -= sequence->duration_ms;
        sequence = &action->loop;
        if (!sequence->count) return (sprite_step_t){.frame = action->end_frame};
        elapsed_ms %= sequence->duration_ms;
    }
    for (int i = 0; i < sequence->count; i++)
        if (elapsed_ms < sequence->steps[i].until_ms) return sequence->steps[i];
    return (sprite_step_t){.frame = action->end_frame};
}

bool forest_sprite_draw(forest_sprites_t *sprites, int actor, phase_t phase, bool joint_play, int x, int y, uint64_t now_ms) {
    if (sprites->phase[actor] != phase || sprites->joint_play[actor] != joint_play) {
        sprites->phase[actor] = phase;
        sprites->joint_play[actor] = joint_play;
        sprites->started_ms[actor] = now_ms;
    }
    const sprite_info_t *info = &sprite_info[actor];
    const sprite_action_t *action = &info->actions[phase];
    uint64_t elapsed_ms = now_ms - sprites->started_ms[actor];
    // Replay a one-shot play clip throughout shared play. Preserve its solo playback.
    if (joint_play && phase == PLAYING && !action->loop.count && action->once.duration_ms)
        elapsed_ms %= action->once.duration_ms;
    sprite_step_t step = frame_at(action, elapsed_ms);
    const SDL_Rect src = {step.frame * info->width, 0, info->width, info->height};
    const SDL_Rect dst = {x - info->anchor_x, y - info->anchor_y + step.dy, info->width, info->height};
    return SDL_BlitSurface(sprites->sheets[actor][phase], &src, sprites->canvas, &dst);
}

bool forest_food_draw(forest_sprites_t *sprites, forest_food_sprite_t food, int x, int y) {
    const int anchor = FOOD_SPRITE_SIZE / 2;
    const SDL_Rect dst = {x - anchor, y - anchor, FOOD_SPRITE_SIZE, FOOD_SPRITE_SIZE};
    return SDL_BlitSurface(sprites->food[food], NULL, sprites->canvas, &dst);
}

bool forest_trees_draw(forest_sprites_t *sprites) {
    const SDL_Rect dst = {0, 0, TANK_W, TANK_BOT};
    return SDL_BlitSurfaceScaled(sprites->trees, NULL, sprites->canvas, &dst, SDL_SCALEMODE_NEAREST);
}

bool forest_prop_draw(forest_sprites_t *sprites, forest_prop_t prop, int x, int y) {
    const SDL_Rect dst = {x - scenery_props[prop].anchor_x, y - scenery_props[prop].anchor_y,
                          scenery_props[prop].width, scenery_props[prop].height};
    return SDL_BlitSurface(sprites->props[prop], NULL, sprites->canvas, &dst);
}

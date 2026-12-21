#ifndef POCKET_FOREST_SPRITES_H
#define POCKET_FOREST_SPRITES_H

#include <SDL3/SDL.h>

enum { BEAR, RABBIT, ACTOR_COUNT };
typedef enum { IDLE, WALK, RESTING, EATING, PLAYING, PHASE_COUNT } phase_t;
typedef enum { FOOD_DUMPLING, FOOD_NIAN_GAO, FOOD_SPRITE_COUNT } forest_food_sprite_t;
typedef enum { FOREST_STUMP, FOREST_POND, FOREST_BEAR_LEAVES, FOREST_RABBIT_LEAVES, FOREST_PROP_COUNT } forest_prop_t;

typedef struct {
    SDL_Surface *canvas;
    SDL_Surface *sheets[ACTOR_COUNT][PHASE_COUNT];
    SDL_Surface *food[FOOD_SPRITE_COUNT];
    SDL_Surface *trees;
    SDL_Surface *props[FOREST_PROP_COUNT];
    phase_t phase[ACTOR_COUNT];
    bool joint_play[ACTOR_COUNT];
    uint64_t started_ms[ACTOR_COUNT];
} forest_sprites_t;

bool forest_sprites_open(forest_sprites_t *sprites, uint16_t *pixels);
void forest_sprites_close(forest_sprites_t *sprites);
void forest_sprite_size(int actor, int *width, int *height);
bool forest_sprite_draw(forest_sprites_t *sprites, int actor, phase_t phase, bool joint_play, int x, int y, uint64_t now_ms);
bool forest_food_draw(forest_sprites_t *sprites, forest_food_sprite_t food, int x, int y);
bool forest_trees_draw(forest_sprites_t *sprites);
bool forest_prop_draw(forest_sprites_t *sprites, forest_prop_t prop, int x, int y);

#endif

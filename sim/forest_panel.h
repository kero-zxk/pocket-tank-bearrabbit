#ifndef POCKET_FOREST_PANEL_H
#define POCKET_FOREST_PANEL_H

#include "advisor_llm_sim.h"
#include "forest_interaction.h"
#include "forest_sprites.h"
#include "forest_peer_interest.h"

enum { FOREST_PANEL_EVENT_CAPACITY = 16 };

typedef struct {
    const char *action, *phase, *source, *reason;
    uint64_t request_id;
    uint32_t interaction_id;
} forest_panel_action_t;

typedef struct {
    advisor_llm_observation_t inference;
    const char *status;
} forest_panel_model_t;

typedef struct {
    forest_social_event_t event;
    forest_social_record_t record;
    const char *kind, *reason;
} forest_panel_event_t;

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *canvas;
    uint64_t next_draw_ms;
    forest_panel_action_t actions[ACTOR_COUNT];
    forest_panel_model_t models[ACTOR_COUNT], pinned;
    forest_panel_event_t events[FOREST_PANEL_EVENT_CAPACITY];
    int event_next, event_count;
    peer_update_t last_interest;
    int observer;
    int model_actor, memory_offset[ACTOR_COUNT];
} forest_panel_t;

bool forest_panel_open(forest_panel_t *panel, SDL_Window *forest_window);
void forest_panel_close(forest_panel_t *panel);
void forest_panel_record_event(forest_panel_t *panel, forest_panel_event_t event);
bool forest_panel_handle_event(forest_panel_t *panel, const SDL_Event *event, const forest_memory_t memories[ACTOR_COUNT]);
bool forest_panel_draw(forest_panel_t *panel, const tank_t *tank, const forest_relationships_t *relationships,
                       const forest_memory_t memories[ACTOR_COUNT], const peer_interest_t peer[ACTOR_COUNT],
                       peer_mode_t mode);

#endif

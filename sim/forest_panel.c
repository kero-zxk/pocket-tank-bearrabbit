#include "forest_panel.h"
#include "forest_attribution.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum {
    PANEL_W = 672, PANEL_H = 736, GAP = 32, MARGIN = 16,
    COLUMN_W = 312, COLUMN_STEP = 328, LINE_HEIGHT = 14, MEMORY_ROWS = 3,
    MEMORY_Y = 218, MODEL_Y = 489,
};

static const char *const names[ACTOR_COUNT] = {"Bear", "Rabbit"};
static const SDL_Color background = {19, 24, 25, 255}, surface = {29, 37, 38, 255};
static const SDL_Color primary = {230, 239, 234, 255}, muted = {166, 184, 179, 255};
static const SDL_Color accent = {144, 220, 171, 255}, warm = {241, 204, 136, 255};

static int clamp_int(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

static bool panel_position(SDL_Window *forest, SDL_Rect *panel) {
    SDL_Rect bounds, world;
    if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(forest), &bounds) ||
        !SDL_GetWindowPosition(forest, &world.x, &world.y) || !SDL_GetWindowSize(forest, &world.w, &world.h)) return false;

    int left = bounds.x + 8, right = bounds.x + bounds.w - 8;
    int top = bounds.y + GAP, bottom = bounds.y + bounds.h - 8;
    int width_right = right - left - world.w - GAP;
    int height_below = bottom - top - world.h - GAP;
    int x = world.x, y = world.y;
    if (width_right >= 460 && bottom - top >= 440 && world.h <= bottom - top) {
        panel->w = clamp_int(width_right, 460, PANEL_W);
        panel->h = clamp_int(bottom - top, 440, PANEL_H);
        x = clamp_int(x, left, right - world.w - GAP - panel->w);
        y = clamp_int(y, top, bottom - world.h);
        panel->x = x + world.w + GAP;
        panel->y = clamp_int(y, top, bottom - panel->h);
    } else if (height_below >= 420 && right - left >= 460 && world.w <= right - left) {
        panel->w = clamp_int(right - left, 460, PANEL_W);
        panel->h = clamp_int(height_below, 420, PANEL_H);
        x = clamp_int(x, left, right - world.w);
        y = clamp_int(y, top, bottom - world.h - GAP - panel->h);
        panel->x = clamp_int(x, left, right - panel->w);
        panel->y = y + world.h + GAP;
    } else {
        return SDL_SetError("The forest and its debug panel do not fit side by side or stacked on this display");
    }
    if (x == world.x && y == world.y) return true;
    return SDL_SetWindowPosition(forest, x, y);
}

bool forest_panel_open(forest_panel_t *panel, SDL_Window *forest_window) {
    SDL_Rect position;
    if (!panel_position(forest_window, &position)) return false;
    if (!SDL_CreateWindowAndRenderer("Pocket Forest Debug", position.w, position.h,
                                     SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                     &panel->window, &panel->renderer) ||
        !(panel->canvas = SDL_CreateTexture(panel->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, PANEL_W, PANEL_H)) ||
        !SDL_SetTextureScaleMode(panel->canvas, SDL_SCALEMODE_LINEAR) ||
        !SDL_SetRenderLogicalPresentation(panel->renderer, PANEL_W, PANEL_H, SDL_LOGICAL_PRESENTATION_LETTERBOX) ||
        !SDL_SetWindowPosition(panel->window, position.x, position.y) || !SDL_ShowWindow(panel->window)) {
        forest_panel_close(panel);
        return false;
    }
    panel->next_draw_ms = 0;
    return true;
}

void forest_panel_close(forest_panel_t *panel) {
    if (panel->canvas) SDL_DestroyTexture(panel->canvas);
    if (panel->renderer) SDL_DestroyRenderer(panel->renderer);
    if (panel->window) SDL_DestroyWindow(panel->window);
    panel->renderer = NULL;
    panel->window = NULL;
    panel->canvas = NULL;
}

void forest_panel_record_event(forest_panel_t *panel, forest_panel_event_t event) {
    panel->events[panel->event_next] = event;
    panel->event_next = (panel->event_next + 1) % FOREST_PANEL_EVENT_CAPACITY;
    if (panel->event_count < FOREST_PANEL_EVENT_CAPACITY) panel->event_count++;
}

static void fill(SDL_Renderer *renderer, float x, float y, float w, float h, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &(SDL_FRect){x, y, w, h});
}

static void line(SDL_Renderer *renderer, int x, int y, SDL_Color color, const char *fmt, ...) {
    char text[192];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer, (float)x, (float)y, text);
}

static int wrap(SDL_Renderer *renderer, int x, int y, const char *text) {
    enum { CHARS = (PANEL_W - 2 * MARGIN - 16) / SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE };
    while (*text) {
        size_t count = strcspn(text, "\n");
        if (count > CHARS) {
            count = CHARS;
            while (count && text[count] != ' ') count--;
            if (!count) count = CHARS;
        }
        line(renderer, x, y, primary, "%.*s", (int)count, text);
        y += 12;
        text += count;
        if (*text == '\n' || *text == ' ') text++;
    }
    return y;
}

static const char *role_from_uid(const tank_t *t, uint32_t uid) {
    for (int i = 0; i < ACTOR_COUNT; i++) if (t->fish[i].uid == uid) return names[i];
    return "?";
}

static void draw_actor(SDL_Renderer *renderer, const fish_t *f, const forest_panel_action_t *a, int i) {
    int left = MARGIN + COLUMN_STEP * i;
    fill(renderer, left, 44, COLUMN_W, 103, surface);
    line(renderer, left + 8, 53, accent, "%s   UID %08" PRIx32, names[i], f->uid);
    line(renderer, left + 8, 69, primary, "Hunger %.2f       Energy %.2f", f->hunger, f->energy);
    line(renderer, left + 8, 83, primary, "Stress %.2f       Bored  %.2f", f->stress, f->bored);
    line(renderer, left + 8, 97, primary, "Curiosity %.2f   Bold %.0f   Social %.0f", f->curiosity, 9 * f->bold, 9 * f->sociable);
    if (!a->action) {
        line(renderer, left + 8, 115, muted, "Waiting for first simulation tick");
        return;
    }
    line(renderer, left + 8, 114, warm, "%s  [%s]", a->action, a->source);
    line(renderer, left + 8, 129, muted, "%s  |  %s", a->reason, a->phase);
}

static void draw_relationship(SDL_Renderer *renderer, const forest_relationship_t *relationship, int i) {
    if (!relationship) return;
    char familiarity[8] = "unset", trust[8] = "unset";
    if (relationship->axes.familiarity.known)
        snprintf(familiarity, sizeof familiarity, "%d", relationship->axes.familiarity.value);
    if (relationship->axes.trust.known) snprintf(trust, sizeof trust, "%d", relationship->axes.trust.value);
    line(renderer, MARGIN, 177 + LINE_HEIGHT * i, primary, "%-6s -> %-6s  Familiarity %-6s  Peer trust %s",
         names[i], names[1 - i], familiarity, trust);
}

static const char *memory_outcome(uint8_t outcome) {
    static const char *const descriptions[] = {"none", "declined", "unanswered", "completed", "interrupted"};
    return outcome < sizeof descriptions / sizeof descriptions[0] ? descriptions[outcome] : "unknown";
}

static void draw_memory(forest_panel_t *panel, const tank_t *tank, const forest_memory_t *memory, int i) {
    SDL_Renderer *renderer = panel->renderer;
    int left = MARGIN + COLUMN_STEP * i;
    int count = (int)forest_memory_count(memory);
    int max_offset = count > MEMORY_ROWS ? count - MEMORY_ROWS : 0;
    int offset = panel->memory_offset[i] = clamp_int(panel->memory_offset[i], 0, max_offset);
    fill(renderer, left, MEMORY_Y, COLUMN_W, 76, surface);
    line(renderer, left + 8, MEMORY_Y + 8, accent, "%s memory  %d/%d", names[i], count, FOREST_MEMORY_CAPACITY);
    if (max_offset) line(renderer, left + 248, MEMORY_Y + 8, muted, "[<] [>]");
    if (!count) line(renderer, left + 8, MEMORY_Y + 28, muted, "No observed outcomes yet");
    for (int row = 0; row < MEMORY_ROWS; row++) {
        const forest_memory_entry_t *entry = forest_memory_recent(memory, (size_t)(offset + row));
        if (!entry) break;
        if (entry->prior_social) {
            forest_belief_t b = forest_attribution_belief(entry);
            line(renderer, left + 8, MEMORY_Y + 26 + row * LINE_HEIGHT, warm,
                 "#%u %.0fs %s ?%u H%u F%u S%u I%u", entry->event_id, entry->sim_ms/1000.,
                 entry->peer_left ? "left" : "no", b.unknown, b.hunger, b.fatigue, b.social, b.interest);
        } else {
            line(renderer, left + 8, MEMORY_Y + 26 + row * LINE_HEIGHT, primary, "#%" PRIu32 " %.1fs %s > %s %s",
                 entry->event_id, entry->sim_ms / 1000., role_from_uid(tank, entry->actor_uid), role_from_uid(tank, entry->target_uid),
                 memory_outcome(entry->outcome));
        }
    }
}

static void draw_events(forest_panel_t *panel) {
    SDL_Renderer *renderer = panel->renderer;
    line(renderer, MARGIN, 309, accent, "Recent interactions");
    if (!panel->event_count) line(renderer, MARGIN, 328, muted, "No interaction events yet");
    for (int i = 0; i < 4 && i < panel->event_count; i++) {
        int index = (panel->event_next + FOREST_PANEL_EVENT_CAPACITY - i - 1) % FOREST_PANEL_EVENT_CAPACITY;
        const forest_panel_event_t *item = &panel->events[index];
        line(renderer, MARGIN, 329 + i * LINE_HEIGHT, primary,
             "#%-3" PRIu32 " %6.2fs  %-6s -> %-6s  %-16s %-12s  memory %c%c",
             item->event.id, item->event.sim_ms / 1000., names[item->event.actor], names[item->event.target],
             item->kind, item->reason, item->record.remembered[BEAR] ? 'B' : '-', item->record.remembered[RABBIT] ? 'R' : '-');
    }
}

static void draw_model(forest_panel_t *panel) {
    SDL_Renderer *renderer = panel->renderer;
    int actor = panel->model_actor;
    line(renderer, MARGIN, MODEL_Y, accent, "Local v4 inference");
    line(renderer, 185, MODEL_Y, actor == BEAR ? accent : muted, "[Bear]");
    line(renderer, 252, MODEL_Y, actor == RABBIT ? accent : muted, "[Rabbit]");
    line(renderer, 326, MODEL_Y, muted, "%s", panel->pinned.inference.request_id ? "[Resume live]" : "[Hold request]");

    const forest_panel_model_t *model = panel->pinned.inference.request_id ? &panel->pinned : &panel->models[actor];
    const advisor_llm_observation_t *trace = &model->inference;
    const forest_panel_action_t *action = &panel->actions[actor];
    fill(renderer, MARGIN, MODEL_Y + 18, PANEL_W - 2 * MARGIN, PANEL_H - MODEL_Y - 34, surface);
    if (!trace->request_id) {
        line(renderer, MARGIN + 8, MODEL_Y + 33, muted, "Waiting for a model reply for %s", names[actor]);
        return;
    }
    line(renderer, MARGIN + 8, MODEL_Y + 29, warm, "%s  Request #%" PRIu64 "   %.2f ms   %s",
         names[actor], trace->request_id, trace->inference_ms, model->status ? model->status : "received");
    if (action->request_id) {
        line(renderer, MARGIN + 8, MODEL_Y + 45, muted, "At %.2fs  |  Current action uses request #%" PRIu64 "  |  Event #%" PRIu32,
             trace->delivered_at, action->request_id, action->interaction_id);
    } else {
        line(renderer, MARGIN + 8, MODEL_Y + 45, muted, "At %.2fs  |  Current action has no model request  |  Event #%" PRIu32,
             trace->delivered_at, action->interaction_id);
    }
    line(renderer, MARGIN + 8, MODEL_Y + 64, accent, "Input");
    int y = wrap(renderer, MARGIN + 8, MODEL_Y + 79, trace->input);
    line(renderer, MARGIN + 8, y + 8, accent, "Raw output");
    wrap(renderer, MARGIN + 8, y + 23, *trace->output ? trace->output : "(empty)");
}

bool forest_panel_draw(forest_panel_t *panel, const tank_t *tank, const forest_relationships_t *relationships,
                       const forest_memory_t memories[ACTOR_COUNT], const peer_interest_t peer[ACTOR_COUNT],
                       peer_mode_t mode) {
    SDL_Renderer *renderer = panel->renderer;
    // Rasterize the bitmap glyphs at full size before scaling the panel for a smaller display.
    if (!renderer || !SDL_SetRenderTarget(renderer, panel->canvas) ||
        !SDL_SetRenderDrawColor(renderer, background.r, background.g, background.b, background.a) ||
        !SDL_RenderClear(renderer)) return false;
    SDL_SetRenderScale(renderer, 2, 2);
    line(renderer, MARGIN / 2, 7, primary, "Forest Debug");
    SDL_SetRenderScale(renderer, 1, 1);
    line(renderer, 462, 18, muted, "Sim %7.2fs    [D Close]", tank->clock);
    line(renderer, MARGIN, 158, accent, "Relationships");
    line(renderer, 176, 158, muted, "Belief %%  ? unknown  H hunger  F fatigue  S social  I interest");
    for (int i = 0; i < ACTOR_COUNT; i++) {
        draw_actor(renderer, &tank->fish[i], &panel->actions[i], i);
        draw_relationship(renderer, forest_relationship_get(relationships, tank->fish[i].uid, tank->fish[1 - i].uid), i);
        draw_memory(panel, tank, &memories[i], i);
    }
    draw_events(panel);
    line(renderer,MARGIN,406,accent,"Peer interests  |  estimate / confidence %%  |  %s",
         mode == PEER_ACTIVE ? "active" : mode == PEER_WATCH ? "observe only" : "off");
    for (int i=0; mode && i<ACTOR_COUNT; i++) {
        int y = 429+i*20;
        uint64_t now = (uint64_t)(tank->clock*1000);
        line(renderer,MARGIN,y,primary,"%s > %s",names[i],names[1-i]);
        for (int k=1; k<PEER_TOPICS; k++) {
            peer_belief_t b = peer_estimate(&peer[i],k,now);
            int x = 145+126*(k-1);
            if (b.confidence) line(renderer,x,y,primary,"%s %.0f/%.0f",peer_topic_name(k),100*b.preference,100*b.confidence);
            else line(renderer,x,y,muted,"%s --",peer_topic_name(k));
        }
        peer_topic_t topic;
        float match = peer_match(&peer[i],now,&topic);
        if (mode == PEER_ACTIVE && match)
            line(renderer,521,y,warm,"%s -%.1fpp max",peer_topic_name(topic),8*match);
    }
    const peer_update_t *u = &panel->last_interest;
    if (u->topic)
        line(renderer,MARGIN,468,muted,"%.1fs %s saw %s (%s)  %.0f -> %.0f%%",
             u->after.updated/1000.,names[panel->observer],peer_topic_name(u->topic),u->cue,
             100*u->before.preference,100*u->after.preference);
    draw_model(panel);
    return SDL_SetRenderTarget(renderer, NULL) &&
           SDL_SetRenderDrawColor(renderer, background.r, background.g, background.b, background.a) &&
           SDL_RenderClear(renderer) && SDL_RenderTexture(renderer, panel->canvas, NULL, NULL);
}

static void move_memory(forest_panel_t *panel, const forest_memory_t memories[ACTOR_COUNT], int actor, int step) {
    int limit = (int)forest_memory_count(&memories[actor]) - MEMORY_ROWS;
    panel->memory_offset[actor] = clamp_int(panel->memory_offset[actor] + step, 0, limit > 0 ? limit : 0);
}

bool forest_panel_handle_event(forest_panel_t *panel, const SDL_Event *event, const forest_memory_t memories[ACTOR_COUNT]) {
    if (!panel->window) return false;
    SDL_WindowID id = SDL_GetWindowID(panel->window);
    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event->window.windowID == id) {
        forest_panel_close(panel);
        return true;
    }
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.windowID == id &&
        (event->key.key == SDLK_ESCAPE || event->key.key == SDLK_Q)) {
        forest_panel_close(panel);
        return true;
    }
    bool mouse_click = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.windowID == id &&
                       event->button.button == SDL_BUTTON_LEFT;
    bool wheel = event->type == SDL_EVENT_MOUSE_WHEEL && event->wheel.windowID == id;
    if (!mouse_click && !wheel) return false;
    SDL_Event logical = *event;
    if (!SDL_ConvertEventToRenderCoordinates(panel->renderer, &logical)) return true;
    float x = mouse_click ? logical.button.x : logical.wheel.mouse_x;
    float y = mouse_click ? logical.button.y : logical.wheel.mouse_y;
    if (mouse_click && x >= 578 && y < 42) {
        forest_panel_close(panel);
        return true;
    }
    if (y >= MEMORY_Y && y < MEMORY_Y + 76) {
        int i = x >= MARGIN + COLUMN_STEP ? RABBIT : BEAR;
        float relative_x = x - (MARGIN + COLUMN_STEP * i);
        if (wheel && logical.wheel.y != 0) move_memory(panel, memories, i, logical.wheel.y > 0 ? -1 : 1);
        if (mouse_click && y < MEMORY_Y + 24 && relative_x >= 244)
            move_memory(panel, memories, i, relative_x < 279 ? -MEMORY_ROWS : MEMORY_ROWS);
    }
    if (mouse_click && y >= MODEL_Y - 7 && y < MODEL_Y + 15) {
        if (x >= 178 && x < 318) {
            panel->model_actor = x < 243 ? BEAR : RABBIT;
            panel->pinned = (forest_panel_model_t){0};
        } else if (x >= 318 && x < 450) {
            panel->pinned = panel->pinned.inference.request_id ? (forest_panel_model_t){0} : panel->models[panel->model_actor];
        }
    }
    panel->next_draw_ms = 0;
    return true;
}

/* advisor_llm.c — LLM advisor: the trained student model drives the fish.
 * PC-sim version; the firmware (main/advisor_llm_esp.c) is the same shape
 * with a FreeRTOS task instead of a pthread.
 *
 * Architecture (mirrors the ESP32 plan):
 *   - the tank asks need-based (tank_tick): a request marks the fish PENDING;
 *   - on any poll, if the worker is free and this fish is next in line
 *     (urgent fish first, then rotation), its state is encoded NOW - fresh -
 *     and handed to the worker thread;
 *   - the finished goal (sampled from the model's distribution, with
 *     confidence + runner-up) is delivered on that fish's next poll.
 * Never blocks the render loop; garbage output keeps the previous goal.
 *
 * Encoding + inference live in common/llm/advisor_core.c — the exact engine,
 * model file and state line that ship on the device. */
#include "advisor_llm_sim.h"
#include "advisor_core.h"
#include <SDL3/SDL_timer.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static bool        g_loaded = false;
static uint8_t    *g_model_bytes = NULL;

/* one-slot request/response box + pending set */
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv = PTHREAD_COND_INITIALIZER;
static char   g_req_state[ADVISOR_PROMPT_BYTES];
static int    g_req_fish = -1;        /* -1: box empty */
static goal_t g_resp_goal;
static int    g_resp_fish = -1;
static bool   g_busy = false;
static bool   g_pending[N_FISH_SLOTS];
static int    g_next = 0;             /* rotation pointer over pending fish */
/* the roster a request was made against (tank_t.roster_shift: the slots as they were): a fish sold
 * shifts the slots, and a decision asked for the old ones is dropped */
static uint8_t g_gen, g_req_gen, g_resp_gen;
bool advisor_llm_narrate = false;     /* --narrate: stream states + decisions */
bool advisor_llm_trace_decisions = false;

typedef struct {
    uint64_t id;
    double clock;
    fish_t fish;
} decision_request_t;

typedef struct {
    decision_request_t request;
    advisor_core_trace_t model;
    double inference_ms;
} decision_trace_t;

typedef struct {
    decision_trace_t trace;
    fish_t before;
    goal_t decision;
} delivered_trace_t;

/* Request and response metadata travel under the same lock as their slots.
 * Delivered traces belong to the main thread and are read after tank_tick. */
static uint64_t g_request_id;
static advisor_llm_reply_t g_request_metadata, g_response_metadata;
static bool g_capture_request, g_captured_response;
static decision_request_t g_req_trace;
static decision_trace_t g_resp_trace;
static delivered_trace_t g_delivered[N_FISH_SLOTS];

static pthread_cond_t trial_ready = PTHREAD_COND_INITIALIZER;

void advisor_llm_wait_for_trial(void) {
    pthread_mutex_lock(&g_mx);
    while (g_req_fish >= 0 || g_busy) pthread_cond_wait(&trial_ready, &g_mx);
    pthread_mutex_unlock(&g_mx);
}

static void *worker(void *arg) {
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&g_mx);
        while (g_req_fish < 0) pthread_cond_wait(&g_cv, &g_mx);
        int fish = g_req_fish; uint8_t gen = g_req_gen;
        advisor_llm_reply_t metadata = g_request_metadata;
        char state[ADVISOR_PROMPT_BYTES];
        strcpy(state, g_req_state);
        decision_trace_t trace;
        bool capture = g_capture_request;
        if (capture) trace.request = g_req_trace;
        g_req_fish = -1;
        g_busy = true;
        pthread_mutex_unlock(&g_mx);

        goal_t g;
        if (capture) {
            uint64_t started = SDL_GetTicksNS();
            g = advisor_core_infer_traced(state, NULL, &trace.model);
            trace.inference_ms = (double)(SDL_GetTicksNS() - started) / 1000000.0;
        } else {
            g = advisor_core_infer(state, NULL);
        }

        pthread_mutex_lock(&g_mx);
        g_resp_goal = g;
        g_resp_fish = fish; g_resp_gen = gen;
        g_response_metadata = metadata;
        g_captured_response = capture;
        if (capture) g_resp_trace = trace;
        g_busy = false;
        pthread_cond_signal(&trial_ready);
        pthread_mutex_unlock(&g_mx);
    }
    return NULL;
}

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n); if (b && fread(b, 1, *n, f) != *n) { free(b); b = NULL; }
    fclose(f); return b;
}
static void *host_alloc(size_t n) { return calloc(1, n); }

bool advisor_llm_init(const char *model_path, const char *tok_path) {
    size_t ml, tl;
    g_model_bytes = slurp(model_path, &ml);
    uint8_t *tb = slurp(tok_path, &tl);
    if (!g_model_bytes || !tb) return false;
    if (!advisor_core_init(g_model_bytes, ml, tb, tl, host_alloc, 0x1234567u)) {
        fprintf(stderr, "advisor: bad model/tokenizer (%s)\n", model_path); return false;
    }
    free(tb);
    pthread_t th;
    pthread_create(&th, NULL, worker, NULL);
    g_loaded = true;
    printf("advisor: schema v%d, %s decoding\n", advisor_core_schema(),
           advisor_core_sample ? "sampled" : "greedy");
    return true;
}

/* synchronous single decision with prints: warms the mmap'd weights and shows
 * the exact state string + raw model output (debug/selftest only) */
void advisor_llm_debug(const tank_t *t, int fish_idx) {
    char s[400];
    advisor_core_encode(t, fish_idx, s, sizeof s);
    printf("  state: %s\n", s);
    goal_t g = advisor_core_infer(s, NULL);
    const float *p = advisor_core_last_probs();
    printf("  decision: %s urgency %.0f  (p=%.2f, runner-up %s)\n",
           g.id < GOAL_COUNT ? GOAL_NAMES[g.id] : "<no change>", g.urgency, g.confidence,
           g.runner_up < GOAL_COUNT ? GOAL_NAMES[g.runner_up] : "-");
    printf("  dist:");
    for (int i = 0; i < GOAL_COUNT; i++) printf(" %s=%.2f", GOAL_NAMES[i], p[i]);
    printf("\n");
}

/* who goes next: an urgent pending fish (starving) first,
 * otherwise rotation from g_next */
static int pick_next(const tank_t *t) {
    for (int k = 0; k < N_FISH_SLOTS; k++) {               /* (every swimmer: visitors too; a fish next door is not asked) */
        int i = (g_next + k) % N_FISH_SLOTS;
        if (g_pending[i] && !tank_swims(t, i)) g_pending[i] = false;
        if (!g_pending[i]) continue;
        const fish_t *f = &t->fish[i];
        bool urgent = f->hunger > 8.0f && f->goal.id != GOAL_SEEK_FOOD;
        if (urgent) return i;
    }
    for (int k = 0; k < N_FISH_SLOTS; k++) {
        int i = (g_next + k) % N_FISH_SLOTS;
        if (g_pending[i]) return i;
    }
    return -1;
}

goal_t advisor_llm(const tank_t *t, int fish_idx, bool request) {
    goal_t decision;
    if (advisor_llm_poll(t, fish_idx, request, &decision) && decision.id < GOAL_COUNT)
        return decision;
    return t->fish[fish_idx].goal;
}

bool advisor_llm_poll(const tank_t *t, int fish_idx, bool request, goal_t *decision) {
    return advisor_llm_poll_context(t, fish_idx, request, 0, decision, NULL, NULL, NULL);
}

bool advisor_llm_poll_context(const tank_t *t, int fish_idx, bool request, uint32_t context,
                              goal_t *decision, advisor_llm_reply_t *reply, advisor_llm_observation_t *observation,
                              advisor_llm_capture_t *capture) {
    const fish_t *f = &t->fish[fish_idx];
    if (!g_loaded) return false;
    bool delivered = false;

    pthread_mutex_lock(&g_mx);
    if (t->roster_shift != g_gen) { g_gen = t->roster_shift;   /* (slots shifted - an arrival shifts none: its decisions stand, R-seam F5) */
        memset(g_pending, 0, sizeof g_pending); if (g_resp_gen != g_gen) g_resp_fish = -1; }
    if (g_resp_fish == fish_idx && g_resp_gen != g_gen) g_resp_fish = -1;   /* asked of the slot's last tenant */
    if (g_resp_fish == fish_idx) {            /* finished decision: deliver on any poll */
        delivered = true;
        *decision = g_resp_goal;
        if (reply) *reply = g_response_metadata;
        if (capture && g_captured_response) capture->delivered = g_resp_trace.model;
        if (observation && g_captured_response) {
            *observation = (advisor_llm_observation_t){
                .request_id = g_resp_trace.request.id, .uid = g_resp_trace.request.fish.uid,
                .requested_at = g_resp_trace.request.clock, .delivered_at = t->clock,
                .inference_ms = g_resp_trace.inference_ms,
            };
            strcpy(observation->input, g_resp_trace.model.prompt);
            strcpy(observation->output, g_resp_trace.model.output_text);
        }
        if (advisor_llm_trace_decisions)
            g_delivered[fish_idx] = (delivered_trace_t){g_resp_trace, *f, g_resp_goal};
        g_resp_fish = -1;
        if (advisor_llm_narrate) {
            goal_t out = decision->id < GOAL_COUNT ? *decision : f->goal;
            printf("  \033[1;33m-> %s decides: %s urgency %.0f (p=%.2f%s%s)\033[0m\n\n",
                   t->fish[fish_idx].name,
                   out.id < GOAL_COUNT ? GOAL_NAMES[out.id] : "?", out.urgency, out.confidence,
                   out.confidence < 0.6f ? ", torn vs " : "",
                   out.confidence < 0.6f && out.runner_up < GOAL_COUNT ? GOAL_NAMES[out.runner_up] : "");
        }
    }
    if (request) g_pending[fish_idx] = true;
    if (!g_busy && g_req_fish < 0 && (!reply || g_resp_fish < 0) && g_pending[fish_idx] && pick_next(t) == fish_idx) {
        g_pending[fish_idx] = false;
        g_next = (fish_idx + 1) % N_FISH_SLOTS;
        advisor_core_encode(t, fish_idx, g_req_state, sizeof g_req_state);   /* fresh state */
        g_request_metadata = (advisor_llm_reply_t){++g_request_id, context};
        if (capture) {
            capture->dispatched = g_request_metadata.request_id;
            strcpy(capture->encoded, g_req_state);
        }
        g_capture_request = advisor_llm_trace_decisions || observation || capture;
        if (g_capture_request)
            g_req_trace = (decision_request_t){g_request_metadata.request_id, t->clock, *f};
        if (advisor_llm_narrate)
            printf("\033[0;36m%s sees:\033[0m %s\n", t->fish[fish_idx].name, g_req_state);
        g_req_fish = fish_idx; g_req_gen = g_gen;
        pthread_cond_signal(&g_cv);
    }
    pthread_mutex_unlock(&g_mx);
    return delivered;
}

static const char *goal_name(goal_id_t goal) {
    return goal < GOAL_COUNT ? GOAL_NAMES[goal] : "no_change";
}

static void trace_fish(const char *label, const fish_t *f) {
    fprintf(stderr,
            "  %s: goal=%s urgency=%.0f stage=%s x=%.4f y=%.4f heading_rad=%.5f speed=%.4f\n"
            "    hunger=%.5f energy=%.5f stress=%.5f curiosity=%.5f bored=%.5f trust=%.5f"
            " bold=%.4f social=%.4f lazy=%.4f hesitate_s=%.4f eaten=%d\n",
            label, goal_name(f->goal.id), f->goal.urgency, STAGE_NAMES[f->stage],
            f->x, f->y, f->heading, f->speed, f->hunger, f->energy, f->stress,
            f->curiosity, f->bored, f->trust, f->bold, f->sociable, f->lazy,
            f->hesitate, f->eaten);
}

static void trace_tokens(const char *label, const int *ids, int count) {
    fprintf(stderr, "  %s:", label);
    for (int i = 0; i < count; i++) fprintf(stderr, " %d", ids[i]);
    fputc('\n', stderr);
}

void advisor_llm_trace_after_tick(const tank_t *t) {
    advisor_llm_trace_after_tick_with_actions(t, NULL);
}

void advisor_llm_trace_after_tick_with_actions(const tank_t *t, const goal_t actions[N_FISH_SLOTS]) {
    for (int i = 0; i < N_FISH_SLOTS; i++) {
        delivered_trace_t *delivery = &g_delivered[i];
        const decision_trace_t *trace = &delivery->trace;
        const decision_request_t *request = &trace->request;
        if (!request->id) continue;

        const fish_t *before = &delivery->before, *after = &t->fish[i];
        goal_t decision = delivery->decision;
        /* tank_tick hands the accepted goal to update_fish. The goal after
         * movement can differ, e.g. if the post-meal reflex picks a new one. */
        goal_t action = decision.id < GOAL_COUNT ? decision : before->goal;
        if (actions) action = actions[i];
        fprintf(stderr, "[decision-debug request=%" PRIu64 " uid=%08" PRIx32 " name=%s]\n",
                request->id, request->fish.uid, request->fish.name);
        fprintf(stderr, "  requested_at=%.4f sim_s delivered_at=%.4f sim_s recipient_uid=%08" PRIx32 "\n",
                request->clock, t->clock, before->uid);
        trace_fish("perceived", &request->fish);
        fprintf(stderr, "  model_input: %s\n", trace->model.prompt);
        trace_tokens("input_tokens", trace->model.input_ids, trace->model.input_count);
        /* The generated word pieces already include their leading spaces. */
        fprintf(stderr, "  raw_output:%s\n", trace->model.output_text);
        trace_tokens("output_tokens", trace->model.output_ids, trace->model.output_count);
        fprintf(stderr, "  inference_ms=%.3f\n", trace->inference_ms);
        fprintf(stderr, "  decision: goal=%s urgency=%.0f probability=%.3f runner_up=%s\n",
                goal_name(decision.id), decision.urgency, decision.confidence, goal_name(decision.runner_up));
        trace_fish("before", before);
        if (after->uid == before->uid) {
            float turn = after->heading - before->heading;
            fprintf(stderr,
                    "  action: goal=%s urgency=%.0f dx_px=%+.4f dy_px=%+.4f turn_rad=%+.5f"
                    " target_speed_px_s=%.4f pellets_eaten=%d\n",
                    goal_name(action.id), action.urgency, after->x - before->x, after->y - before->y,
                    atan2f(sinf(turn), cosf(turn)), after->target_speed, after->eaten - before->eaten);
            trace_fish("after", after);
            fprintf(stderr, "  delta: hunger=%+.5f energy=%+.5f stress=%+.5f curiosity=%+.5f bored=%+.5f\n",
                    after->hunger - before->hunger, after->energy - before->energy,
                    after->stress - before->stress, after->curiosity - before->curiosity,
                    after->bored - before->bored);
        } else {
            fprintf(stderr, "  action: goal=%s urgency=%.0f\n  after: fish left its slot during this tick\n",
                    goal_name(action.id), action.urgency);
        }
        fputs("[/decision-debug]\n\n", stderr);
        delivery->trace.request.id = 0;
    }
}

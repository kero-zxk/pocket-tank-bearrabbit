#ifndef POCKET_TANK_ADVISOR_LLM_SIM_H
#define POCKET_TANK_ADVISOR_LLM_SIM_H

#include "advisor.h"
#include "advisor_core.h"

typedef struct {
    uint64_t request_id;
    uint32_t context;
} advisor_llm_reply_t;

typedef struct {
    uint64_t request_id;
    uint32_t uid;
    double requested_at, delivered_at, inference_ms;
    char input[ADVISOR_PROMPT_BYTES], output[ADVISOR_PROMPT_BYTES];
} advisor_llm_observation_t;

/* Optional main-thread audit copy. A poll can deliver one request and dispatch another. */
typedef struct {
    uint64_t dispatched;
    char encoded[ADVISOR_PROMPT_BYTES];
    advisor_core_trace_t delivered;
} advisor_llm_capture_t;

/* Fixed-step tests only. Wait for dispatch completion, leave delivery to the next poll. */
void advisor_llm_wait_for_trial(void);

/* Context tags the prompt when the worker is dispatched, independently of debug tracing. */
bool advisor_llm_poll_context(const tank_t *tank, int slot, bool request, uint32_t context,
                              goal_t *goal, advisor_llm_reply_t *reply, advisor_llm_observation_t *observation,
                              advisor_llm_capture_t *capture);

#endif

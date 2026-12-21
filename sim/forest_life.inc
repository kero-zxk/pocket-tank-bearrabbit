/* Step 10. Sample the ordinary world, without a prepared history or extra draws. */
#if defined(__APPLE__) || defined(__linux__)
#include <sys/resource.h>
#endif

static long life_peak_kib(void) {
#if defined(__APPLE__) || defined(__linux__)
    struct rusage usage;
    if (!getrusage(RUSAGE_SELF, &usage)) {
#ifdef __APPLE__
        return usage.ru_maxrss / 1024;
#else
        return usage.ru_maxrss;
#endif
    }
#endif
    return -1;
}

static bool life_sample(FILE *out, const forest_t *forest, uint64_t elapsed_ms) {
    const tank_t *t = &forest->senses;
    const uint64_t ms = (uint64_t)(t->clock * 1000);
    long peak = life_peak_kib();
    for (int i = 0; i < ACTOR_COUNT; i++) {
        const fish_t *f = &t->fish[i];
        const land_actor_t *a = &forest->actors[i];
        uint32_t peer = t->fish[1-i].uid;
        const forest_relationship_t *rel = forest_relationship_get(&forest->relationships, f->uid, peer);
        fprintf(out, "%" PRIu64 ",%" PRIu64 ",%ld,%s,%.4f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f,%s,%d,%d,%d,%u,%zu,",
                ms, elapsed_ms, peak, species[i], f->x, f->y, partner_distance(forest), a->distance,
                f->hunger, f->energy, f->stress, f->bored, phases[a->phase], a->joint_play,
                forest_interaction_is_alone(&forest->interaction, i, ms), f->eaten, a->replies,
                forest_memory_count(&forest->memories[i]));
        if (rel->axes.familiarity.known) fprintf(out, "%d", rel->axes.familiarity.value);
        fputc(',', out);
        if (rel->axes.trust.known) fprintf(out, "%d", rel->axes.trust.value);
        fprintf(out, ",%.7f\n", forest_peer_expectation(&forest->memories[i], peer, ms));
    }
    return !ferror(out) && fflush(out) == 0;
}

static int observe_life(forest_t *forest, const options_t *options) {
    char path[4096];
    if (snprintf(path, sizeof path, "%s/samples.csv", options->record_dir) >= (int)sizeof path) return 1;
    FILE *out = fopen(path, "wx");
    if (!out) { perror(path); return 1; }
    fputs("sim_ms,wall_ms,peak_kib,actor,x,y,distance,traveled,hunger,energy,stress,bored,phase,joint,alone,"
          "eaten,replies,memory_count,familiarity,trust,expectation\n", out);
    const uint64_t start = SDL_GetTicksNS();
    uint64_t previous = start;
    int frames = 0, next = 1;
    bool ok = life_sample(out, forest, 0);
    double last = 0;
    while (ok) {
        uint64_t now = SDL_GetTicksNS();
        float dt = (float)(now - previous) / 1e9f;
        if (options->life_seed || dt >= 1.f / 60) {
            previous = now;
            forest_tick(forest, options->life_seed ? 1.f / 60 : fminf(dt, .05f));
            if (options->life_seed) advisor_llm_wait_for_trial();
            frames++;
            if (forest->senses.clock >= next) {
                ok = life_sample(out, forest, (SDL_GetTicksNS() - start) / 1000000u);
                last = forest->senses.clock;
                next++;
            }
        }
        if (options->life_seed ? frames >= options->seconds * 60 :
            now - start >= (uint64_t)options->seconds * 1000000000u) break;
        if (!options->life_seed) SDL_Delay(2);
    }
    uint64_t elapsed = (SDL_GetTicksNS() - start) / 1000000u;
    if (ok && last < forest->senses.clock) ok = life_sample(out, forest, elapsed);
    if (fclose(out)) ok = false;
    printf("life-end mode=%s wall_ms=%" PRIu64 " sim_s=%.6f frames=%d peak_kib=%ld samples_ok=%d\n",
           options->life_seed ? "fixed" : "live", elapsed, forest->senses.clock, frames, life_peak_kib(), ok);
    return ok ? 0 : 1;
}

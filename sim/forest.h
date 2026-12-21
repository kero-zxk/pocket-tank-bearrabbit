#ifndef POCKET_FOREST_H
#define POCKET_FOREST_H

#include <stdint.h>
#include <SDL3/SDL_video.h>

int forest_run(int argc, char **argv, uint16_t *pixels,
               SDL_Window *(*open_window)(void), void (*present)(void));

#endif

#ifndef POCKET_FOREST_H
#define POCKET_FOREST_H

#include <stdbool.h>
#include <stdint.h>

int forest_run(int argc, char **argv, uint16_t *pixels,
               bool (*open_window)(void), void (*present)(void));

#endif

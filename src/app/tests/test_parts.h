// DS Medic - what the screens of several tests have in common.
// SPDX-License-Identifier: MIT
#ifndef DM_TEST_PARTS_H
#define DM_TEST_PARTS_H

#include "app.h"

// The latest readings as a graph that grows from the left and then moves on.
#define GRAPH_MAX 112
typedef struct
{
    uint8_t v[GRAPH_MAX]; // 0 to 100
    int n;
} test_graph;
void graph_add(test_graph *g, int pct);
// w: each reading is w / GRAPH_MAX pixels wide
void graph_draw(int scr, int x, int y, int w, int h, const test_graph *g, uint16_t c);

// A name at the left and its value at the right, for numbers that change while you look. Returns the y below it.
int value_row(int scr, int x, int y, int w, const char *name, const char *value);

// Waits until A, B or a tap, ten seconds at most: for a picture with a result in it.
void look_at_it(void);

#endif // DM_TEST_PARTS_H

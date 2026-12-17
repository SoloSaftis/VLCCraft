/* SPDX-License-Identifier: LGPL-2.1-or-later */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "../../../modules/access/bluray_menu.h"

enum { WIDTH = 200, HEIGHT = 200, PITCH = 4 * WIDTH + 16 };
static uint8_t pixels[HEIGHT * PITCH];

static void rect(uint8_t *a, unsigned x, unsigned y, unsigned w, unsigned h)
{
    for (unsigned j = y; j < y+h; ++j)
        for (unsigned i = x; i < x+w; ++i)
            a[j*PITCH + 4*i] = 128;
}

static void check(unsigned offset)
{
    uint8_t *a = pixels + offset;
    memset(pixels, 0, sizeof(pixels));
    assert(blurayPanelBack(NULL, PITCH, WIDTH, HEIGHT) == PANEL_UNKNOWN);
    assert(blurayPanelBack(a, 1, WIDTH, HEIGHT) == PANEL_UNKNOWN);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_UNKNOWN);
    rect(a, 0, 12, 112, 12);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_UNKNOWN);
    rect(a, 10, 24, 40, 52);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_UP);
    /* A slight taper and sparse lettering, as in the physical menu. */
    memset(pixels, 0, sizeof(pixels));
    rect(a, 12, 12, 20, 12);
    rect(a, 80, 12, 26, 12);
    rect(a, 12, 24, 40, 32);
    rect(a, 12, 56, 38, 20);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_UP);
    rect(a, 55, 24, 40, 70);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_LEFT);
    /* A single wide block does not have two distinct columns. */
    rect(a, 50, 24, 6, 44);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_UNKNOWN);
    memset(pixels + 24*PITCH, 0, sizeof(pixels) - 24*PITCH);
    rect(a, 10, 24, 40, 120);
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_LEFT);
    memset(pixels, 255, sizeof(pixels));
    assert(blurayPanelBack(a, PITCH, WIDTH, HEIGHT) == PANEL_UNKNOWN);
}

int main(void)
{
    check(0);
    check(3);
}

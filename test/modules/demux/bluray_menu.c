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

static void checkEpisodeNames(void)
{
    const char *titles[] = { "Top Menu", "00800.mpls", "Edition 2 - 00801.mpls",
                             "00802.mpls | S01E03", "First Play" };
    for (int menus = 0; menus <= 1; ++menus)
    {
        struct bluray_playlist_range range =
            blurayPlaylistRange(menus, menus ? 3 : 0, menus ? 5 : 3);
        assert(range.first == (unsigned)menus && range.end == range.first + 3);
        for (unsigned i = range.first; i < range.end; ++i)
        {
            const char *id = episodePlaylistId(titles[i + !menus]);
            assert(id && !strncmp(id, "0080", 4));
            assert(id[4] == (char)('0' + i - range.first));
        }
    }
    assert(blurayPlaylistRange(true, 0, 0).end == 0);
    assert(blurayPlaylistRange(true, 0, 5).end == 1);
    assert(blurayPlaylistRange(true, UINT32_MAX, 2).end == 2);
    assert(blurayPlaylistRange(false, 0, 1).first == 0);
    assert(!episodePlaylistId(NULL));
    assert(!episodePlaylistId("Top Menu"));
    assert(!episodePlaylistId("0800.mpls"));
    assert(!episodePlaylistId("08A01.mpls"));
    assert(!episodePlaylistId("00001.m2ts"));
}

static void checkMenuFrame(void)
{
    /* A still-open but cleared Java plane must not crop-lock the movie. */
    assert(blurayMenuFrame(true, 0, false, true, 1));
    assert(!blurayMenuFrame(true, 0, false, true, 0));
    assert(blurayMenuFrame(true, 0, true, false, 0));
    assert(blurayMenuFrame(true, 0, false, false, 1));
    assert(blurayMenuFrame(true, 0, false, true, -1));
    assert(!blurayMenuFrame(true, 0, false, false, -1));
    assert(!blurayMenuFrame(false, 0, true, true, 1));
    assert(!blurayMenuFrame(true, 3, true, true, 1));
    for (int offset = 0; offset <= 3; offset += 3) {
        uint8_t rows[2 * 16] = {0};
        rows[12 + offset] = 255; /* padding is not part of the visible plane */
        assert(!blurayHasGraphics(rows + offset, 16, 3, 2));
        rows[16 + 8 + offset] = 128;
        assert(blurayHasGraphics(rows + offset, 16, 3, 2));
        assert(!blurayHasGraphics(rows + offset, 8, 3, 2));
    }
}

int main(void)
{
    checkMenuFrame();
    checkEpisodeNames();
    assert(!blurayRepeatPlaylist(false, true, 2, 4, 10));
    assert(!blurayRepeatPlaylist(true, false, 2, 4, 10));
    assert(!blurayRepeatPlaylist(true, true, 0, 4, 10));
    assert(!blurayRepeatPlaylist(true, true, 1, 0, 10));
    assert(!blurayRepeatPlaylist(true, true, 5, 4, 10));
    assert(!blurayRepeatPlaylist(true, true, 4, 4, 4));
    assert(!blurayRepeatPlaylist(true, true, UINT32_MAX, 4, 10));
    for (unsigned title = 1; title <= 4; ++title)
        assert(blurayRepeatPlaylist(true, true, title, 4, 10));
    check(0);
    check(3);
}

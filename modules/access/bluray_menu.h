/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_BLURAY_MENU_H
#define VLC_BLURAY_MENU_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static inline bool blurayHasGraphics(const uint8_t *alpha, int pitch,
                                     unsigned width, unsigned height)
{
    if (!alpha || pitch <= 0 || width > (unsigned)pitch / 4)
        return false;
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x)
            if (alpha[(size_t)y * pitch + x * 4])
                return true;
    return false;
}

/* HDMV reports menu visibility directly. With Java the reported menu
 * can remain open even after the application clears its graphics. */
static inline bool blurayMenuFrame(bool menus, unsigned direct, bool top,
                                   bool open, int java_menu)
{
    return menus && !direct && (top || (java_menu < 0 ? open : java_menu > 0));
}

/* Menu mode inserts Top Menu before the playlists and navigation
 * entries after them. A direct open exposes a zero-based list instead.
 * Use exactly the same range to request and apply episode names. */
struct bluray_playlist_range { unsigned first, end; };

static inline struct bluray_playlist_range
blurayPlaylistRange(bool menus, unsigned playlists, unsigned titles)
{
    struct bluray_playlist_range range = { menus && titles ? 1u : 0u, titles };
    if (menus && playlists < titles)
        range.end = playlists + 1;
    return range;
}

/* Direct titles may carry a translated edition label before the ID. */
static inline const char *episodePlaylistId(const char *name)
{
    if (!name || strlen(name) < 10)
        return NULL;
    const char *suffix = strstr(name + 5, ".mpls");
    if (!suffix)
        return NULL;
    const char *id = suffix - 5;
    return strspn(id, "0123456789") == 5 ? id : NULL;
}

/* In menu mode, index zero is Top Menu. BD-J titles after the playlist
 * range include first play, menus and other navigation instructions. */
static inline bool blurayRepeatPlaylist(bool repeat, bool menus, unsigned title,
                                      unsigned playlist_count, unsigned title_count)
{
    return repeat && menus && title > 0 && title <= playlist_count && title < title_count;
}

enum bluray_panel_action {
    PANEL_ABSENT, PANEL_UNKNOWN, PANEL_UP, PANEL_LEFT,
};

/* libbluray has no parent-menu key. Some Java menus have a horizontal
 * ribbon with hanging panels. Inspect only the alpha plane at key time.
 * Never activate an item, replay a key sequence, or inspect video pixels.
 * Only a missing Java overlay allows the normal popup fallback. */
static inline enum bluray_panel_action
blurayPanelBack(const uint8_t *alpha, size_t pitch, unsigned width, unsigned height)
{
    if (!alpha || width < 100 || height < 100 || width > UINT16_MAX ||
        height > UINT16_MAX || pitch < (size_t)width * 4)
        return PANEL_UNKNOWN;

    /* Occupied columns at three depths below the top ribbon. Sample
     * percentages so scaling the video or changing pitch has no effect. */
    static const unsigned rows[] = { 9, 21, 32, 62 };
    unsigned start[4] = {100,100,100,100}, end[4] = {0}, count[4] = {0};
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *row = alpha + (height * rows[i] / 100) * pitch;
        for (unsigned x = 0; x < 100; x++) {
            if (row[4 * (width * x / 100)] < 32)
                continue;
            if (count[i]++ == 0)
                start[i] = x;
            end[i] = x;
        }
    }

    /* A row of labels over a solid, slightly tapered column. Avoid
     * guessing for an empty ribbon, a full-screen overlay or sparse art. */
    if (start[0] > 10 || end[0] < 42 || end[0] > 65 || count[0] < 12 ||
        start[1] < 3 || start[1] > 9 || start[2] != start[1] ||
        end[1] < 21 || end[1] > 52 || end[2] > end[1] || end[2] + 2 < end[1] ||
        count[1] < 16 || count[2] < 16)
        return PANEL_UNKNOWN;

    /* Left closes a child to the right or a scrollable list. Up leaves
     * a single short panel, where Left would cycle through episodes. */
    if (end[1] >= 40 && count[1] >= 32 && count[2] >= 32 &&
        end[1] + 1 - start[1] > count[1] && !count[3])
        return PANEL_LEFT;
    if (end[1] > 27)
        return PANEL_UNKNOWN;
    if (count[3] >= 16 && start[3] == start[1] && end[3] == end[1])
        return PANEL_LEFT;
    return count[3] ? PANEL_UNKNOWN : PANEL_UP;
}
#endif

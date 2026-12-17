/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_DVDNAV_MOUSE_H
#define VLC_DVDNAV_MOUSE_H

#include <vlc_common.h>
#include <vlc_threads.h>
#include <vlc_mouse.h>

struct dvdnav_mouse_action
{
    int x, y;
    bool activate;
};

struct dvdnav_mouse_queue
{
    vlc_mutex_t lock;
    vlc_mouse_t previous;
    struct dvdnav_mouse_action next;
    bool pending;
};

static inline void DvdMouseInit(struct dvdnav_mouse_queue *q)
{
    vlc_mutex_init(&q->lock);
    vlc_mouse_Init(&q->previous);
    q->pending = false;
}

static inline void DvdMousePush(struct dvdnav_mouse_queue *q, const vlc_mouse_t *m)
{
    vlc_mutex_lock(&q->lock);
    if (!m)
    {
        vlc_mouse_Init(&q->previous);
        q->pending = false;
    }
    else
    {
        /* The window handles fullscreen on the second press. */
        const bool press = !m->b_double_click &&
            vlc_mouse_HasPressed(&q->previous, m, MOUSE_BUTTON_LEFT);
        const bool moved = vlc_mouse_HasMoved(&q->previous, m);
        /* Coalesce hover events, preserving the first press until drained. */
        if ((press || moved) && !(q->pending && q->next.activate))
        {
            q->next = (struct dvdnav_mouse_action){ m->i_x, m->i_y, press };
            q->pending = true;
        }
        q->previous = *m;
    }
    vlc_mutex_unlock(&q->lock);
}

static inline void DvdMouseDiscard(struct dvdnav_mouse_queue *q)
{
    /* A navigation jump invalidates coordinates, but keep the button state
     * so a drag across a title change cannot generate a fresh press. */
    vlc_mutex_lock(&q->lock);
    q->pending = false;
    vlc_mutex_unlock(&q->lock);
}

static inline bool DvdMouseTake(struct dvdnav_mouse_queue *q,
                                struct dvdnav_mouse_action *out)
{
    vlc_mutex_lock(&q->lock);
    const bool pending = q->pending;
    if (pending)
        *out = q->next;
    q->pending = false;
    vlc_mutex_unlock(&q->lock);
    return pending;
}

#endif

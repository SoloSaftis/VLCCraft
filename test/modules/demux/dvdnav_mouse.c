/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif
#undef NDEBUG
#include <assert.h>
#include "../../../modules/access/dvdnav_mouse.h"

int main(void)
{
    struct dvdnav_mouse_queue q;
    struct dvdnav_mouse_action action;
    DvdMouseInit(&q);
    assert(!DvdMouseTake(&q, &action));

    vlc_mouse_t m = { .i_x = 120, .i_y = 230 };
    DvdMousePush(&q, &m);
    m.i_y = 240;
    DvdMousePush(&q, &m);
    assert(DvdMouseTake(&q, &action));
    assert(!action.activate && action.x == 120 && action.y == 240);

    /* A release and a move before the next demux cycle must not change
     * the activated button. The second fullscreen press cannot activate. */
    vlc_mouse_SetPressed(&m, MOUSE_BUTTON_LEFT);
    DvdMousePush(&q, &m);
    vlc_mouse_SetReleased(&m, MOUSE_BUTTON_LEFT);
    m.i_x = 310;
    DvdMousePush(&q, &m);
    assert(DvdMouseTake(&q, &action));
    assert(action.activate && action.x == 120 && action.y == 240);
    assert(!DvdMouseTake(&q, &action));
    m.b_double_click = true;
    vlc_mouse_SetPressed(&m, MOUSE_BUTTON_LEFT);
    DvdMousePush(&q, &m);
    assert(!DvdMouseTake(&q, &action));

    /* Title change while the pointer is held down. */
    m.b_double_click = false;
    DvdMousePush(&q, NULL);
    DvdMousePush(&q, &m);
    DvdMouseDiscard(&q);
    assert(!DvdMouseTake(&q, &action));
    m.i_x++;
    DvdMousePush(&q, &m);
    assert(DvdMouseTake(&q, &action) && !action.activate);

    /* Detaching the video output invalidates even an undrained press. */
    DvdMousePush(&q, NULL);
    DvdMousePush(&q, &m);
    DvdMousePush(&q, NULL);
    assert(!DvdMouseTake(&q, &action));
    DvdMousePush(&q, &m);
    assert(DvdMouseTake(&q, &action) && action.activate);
    assert(!vlc_mutex_trylock(&q.lock));
    vlc_mutex_unlock(&q.lock);
    return 0;
}

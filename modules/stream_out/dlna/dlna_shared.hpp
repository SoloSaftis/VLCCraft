/*****************************************************************************
 * dlna_shared.hpp: link between the DLNA demux filter and the DLNA output
 *****************************************************************************
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

#ifndef DLNA_SHARED_HPP
#define DLNA_SHARED_HPP

/* The DLNA output publishes this on the player, as Google Cast does, so the
 * demux filter of the input it plays can pass on what the stream output
 * never sees: pause, the title, and the real end of the media. */
#define DLNA_SHARED_VAR_NAME "dlna_sout"

struct dlna_shared
{
    void *opaque;
    void (*set_pause)(void *opaque, bool paused);
    void (*set_title)(void *opaque, const char *title);
    void (*set_ended)(void *opaque, bool ended);
};

namespace DLNA
{
int OpenDemuxFilter(vlc_object_t *);
void CloseDemuxFilter(vlc_object_t *);
int OpenAccess(vlc_object_t *);
void CloseAccess(vlc_object_t *);
}

#endif

/*****************************************************************************
 * dlna_demux.cpp: DLNA demux filter, passes pause and the title to the output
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

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <vlc_common.h>
#include <vlc_demux.h>
#include <vlc_input_item.h>
#include <vlc_meta.h>

#include <new>
#include <string>

#include "dlna_shared.hpp"

namespace DLNA
{

namespace
{

struct demux_dlna
{
    explicit demux_dlna(demux_t *demux) : demux(demux) {}

    /* The output may start after this filter and may stop before it, so it
     * is looked up for every use and never kept. */
    dlna_shared *output()
    {
        return static_cast<dlna_shared *>(
            var_InheritAddress(demux, DLNA_SHARED_VAR_NAME));
    }

    std::string title()
    {
        /* The item of the input, not of this filter. Without a title tag,
         * the file name without its extension, as the TV shows it. */
        std::string name;
        input_item_t *item = demux->s->p_input_item;
        if (!item)
            return name;
        if (char *title = input_item_GetTitle(item))
        {
            name = title;
            free(title);
        }
        if (name.empty())
        {
            if (char *s = input_item_GetName(item))
            {
                name = s;
                free(s);
            }
            const size_t dot = name.rfind('.');
            if (dot != std::string::npos && dot > 0 && name.size() - dot <= 5)
                name.erase(dot);
        }
        return name;
    }

    /* Before the first data reaches the output, it needs the title. */
    void announce()
    {
        if (announced)
            return;
        dlna_shared *shared = output();
        if (!shared)
        {
            if (!warned)
                msg_Dbg(demux, "DLNA output not found yet");
            warned = true;
            return;
        }
        msg_Dbg(demux, "passing the title to the DLNA output");
        shared->set_ended(shared->opaque, false);
        shared->set_title(shared->opaque, title().c_str());
        announced = true;
    }

    int Demux()
    {
        if (enabled)
            announce();
        const int ret = demux_Demux(demux->s);
        if (ret == VLC_DEMUXER_EOF && enabled)
            if (dlna_shared *shared = output())
                shared->set_ended(shared->opaque, true);
        return ret;
    }

    int Control(int query, va_list args)
    {
        switch (query)
        {
            case DEMUX_SET_PAUSE_STATE:
                if (enabled)
                {
                    va_list ap;
                    va_copy(ap, args);
                    const bool paused = va_arg(ap, int) != 0;
                    va_end(ap);
                    if (dlna_shared *shared = output())
                        shared->set_pause(shared->opaque, paused);
                }
                break;
            case DEMUX_SET_POSITION:
            case DEMUX_SET_TIME:
                if (enabled)
                    if (dlna_shared *shared = output())
                        shared->set_ended(shared->opaque, false);
                break;
            case DEMUX_FILTER_ENABLE:
                enabled = true;
                announced = false;
                return VLC_SUCCESS;
            case DEMUX_FILTER_DISABLE:
                enabled = false;
                return VLC_SUCCESS;
        }
        return demux_vaControl(demux->s, query, args);
    }

    demux_t *demux;
    bool enabled = true;
    bool announced = false;
    bool warned = false;
};

int Demux(demux_t *demux)
{
    return static_cast<demux_dlna *>(demux->p_sys)->Demux();
}

int Control(demux_t *demux, int query, va_list args)
{
    return static_cast<demux_dlna *>(demux->p_sys)->Control(query, args);
}

} // namespace

int OpenDemuxFilter(vlc_object_t *obj)
{
    demux_t *demux = reinterpret_cast<demux_t *>(obj);
    demux_dlna *sys = new (std::nothrow) demux_dlna(demux);
    if (!sys)
        return VLC_ENOMEM;
    demux->p_sys = sys;
    demux->pf_demux = Demux;
    demux->pf_control = Control;
    return VLC_SUCCESS;
}

void CloseDemuxFilter(vlc_object_t *obj)
{
    demux_t *demux = reinterpret_cast<demux_t *>(obj);
    delete static_cast<demux_dlna *>(demux->p_sys);
}

} // namespace DLNA

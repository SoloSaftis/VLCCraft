/*****************************************************************************
 * bluray.c: Blu-ray disc support plugin
 *****************************************************************************
 * Copyright © 2010-2012 VideoLAN, VLC authors and libbluray AUTHORS
 *
 * Authors: Jean-Baptiste Kempf <jb@videolan.org>
 *          Hugo Beauzée-Luyssen <hugo@videolan.org>
 *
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

#include <assert.h>
#include <stdatomic.h>

#ifdef HAVE_GETMNTENT_R
# include <mntent.h>
#endif
#include <fcntl.h>      /* O_* */
#include <unistd.h>     /* close() */
#include <sys/stat.h>

#ifdef __APPLE__
# include <sys/param.h>
# include <sys/ucred.h>
# include <sys/mount.h>
#endif

#include <vlc_common.h>
#include <vlc_arrays.h>
#include <vlc_mouse.h>
#include <vlc_plugin.h>
#include <vlc_demux.h>                      /* demux_t */
#include <vlc_input.h>                      /* Seekpoints, chapters */
#include <vlc_dialog.h>                     /* BD+/AACS warnings */
#include <vlc_url.h>                        /* vlc_path2uri */
#include <vlc_iso_lang.h>
#include <vlc_fs.h>
#include <vlc_charset.h>
#include <vlc_configuration.h>
#include <vlc_spawn.h>
#if defined(__linux__) && defined(HAVE_GETMNTENT_R)
# define BLURAY_CAN_MOUNT 1
# include <sys/mman.h>
#endif
#ifdef _WIN32
# include <windows.h>
# include <io.h>
# include <vlc_rand.h>
#endif
#include <vlc_subpicture.h>

#include "../demux/mpeg/timestamps.h"
#include "../demux/timestamps_filter.h"

#include <libbluray/bluray.h>
#include <libbluray/bluray-version.h>
#include <libbluray/keys.h>
#include "bluray_menu.h"
#include "bluray_feature.h"
#include <libbluray/meta_data.h>
#include <libbluray/overlay.h>
#include <libbluray/clpi_data.h>

//#define DEBUG_BLURAY
//#define DEBUG_BLURAY_EVENTS

#ifdef DEBUG_BLURAY
#  include <libbluray/log_control.h>
#  define BLURAY_DEBUG_MASK (0xFFFFF & ~DBG_STREAM)
static vlc_object_t *p_bluray_DebugObject;
static void bluray_DebugHandler(const char *psz)
{
    size_t len = strlen(psz);
    if(len < 1) return;
    char *psz_log = NULL;
    if(psz[len - 1] == '\n')
        psz_log = strndup(psz, len - 1);
    msg_Dbg(p_bluray_DebugObject, "%s", psz_log ? psz_log : psz);
    free(psz_log);
}
#endif

#ifdef DEBUG_BLURAY_EVENTS
#  define BD_DEBUG_EVENT_ENTRY(a) [a]=#a
static const char * bluray_event_debug_strings[] =
{
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_NONE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_ERROR),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_READ_ERROR),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_ENCRYPTED),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_ANGLE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_TITLE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PLAYLIST),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PLAYITEM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_CHAPTER),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PLAYMARK),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_END_OF_TITLE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_AUDIO_STREAM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_IG_STREAM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PG_TEXTST_STREAM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PIP_PG_TEXTST_STREAM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SECONDARY_AUDIO_STREAM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SECONDARY_VIDEO_STREAM),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PG_TEXTST),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PIP_PG_TEXTST),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SECONDARY_AUDIO),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SECONDARY_VIDEO),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SECONDARY_VIDEO_SIZE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_PLAYLIST_STOP),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_DISCONTINUITY),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SEEK),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_STILL),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_STILL_TIME),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_SOUND_EFFECT),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_IDLE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_POPUP),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_MENU),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_STEREOSCOPIC_STATUS),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_KEY_INTEREST_TABLE),
    BD_DEBUG_EVENT_ENTRY(BD_EVENT_UO_MASK_CHANGED),
};
#  define blurayDebugEvent(e, v) do {\
    if(e < ARRAY_SIZE(bluray_event_debug_strings))\
        msg_Dbg(p_demux, "Event %s %x", bluray_event_debug_strings[e], v);\
    else\
        msg_Dbg(p_demux, "Event Unk 0x%x %x", e, v);\
    } while(0)
#else
#  define blurayDebugEvent(e, v)
#endif

/*****************************************************************************
 * Module descriptor
 *****************************************************************************/

#define BD_MENU_TEXT        N_("Blu-ray menus")
#define BD_MENU_LONGTEXT    N_("Use Blu-ray menus. If disabled, "\
                                "the movie will start directly")
#define BD_REGION_TEXT      N_("Region code")
#define BD_REGION_LONGTEXT  N_("Blu-Ray player region code. "\
                                "Some discs can be played only with a correct region code.")

#define BD_BDJ_SETTINGS_TEXT        N_("BD-J")
#define BD_BDJ_JAVA_HOME_TEXT       N_("JAVA_HOME")
#define BD_BDJ_JAVA_HOME_LONGTEXT   N_(\
    "JRE (Java Runtime Environment) location used to execute BD-J content. "\
    "If undefined, use automatic detection.")
#define BD_BDJ_PERS_STOR_TEXT       N_("Persistent storage")
#define BD_BDJ_PERS_STOR_LONGTEXT   N_(\
    "Enable/disable BD-J persistent storage. "\
    "If disabled, persistent files created by the BD-J application are deleted at close.")

static const char *const ppsz_region_code[] = {
    "A", "B", "C" };
static const char *const ppsz_region_code_text[] = {
    N_("Region A"), N_("Region B"), N_("Region C") };

#define REGION_DEFAULT   1   /* Index to region list. Actual region code is (1<<REGION_DEFAULT) */
#define LANGUAGE_DEFAULT ("eng")

#if BLURAY_VERSION >= BLURAY_VERSION_CODE(0,8,0)
# define BLURAY_DEMUX
#endif
#if BLURAY_VERSION >= BLURAY_VERSION_CODE(1,0,0)
# define BLURAY_ENABLE_PERSISTENT_STORAGE // Enable/Disable persistent storage
#endif
#if BLURAY_VERSION >= BLURAY_VERSION_CODE(1,3,0)
# define BLURAY_SET_JAVA_HOME // Capable to set custom JAVA_HOME
#endif

#ifndef BD_STREAM_TYPE_VIDEO_HEVC
# define BD_STREAM_TYPE_VIDEO_HEVC 0x24
#endif

#define BD_CLUSTER_SIZE 6144
#define BD_READ_SIZE    (10 * BD_CLUSTER_SIZE)

/* Callbacks */
static int  blurayOpen (vlc_object_t *);
static void blurayClose(vlc_object_t *);

vlc_module_begin ()
    set_shortname(N_("Blu-ray"))
    set_description(N_("Blu-ray Disc support (libbluray)"))

    set_subcategory(SUBCAT_INPUT_ACCESS)
    set_capability("access", 500)
    add_loadfile("bluray-keydb", NULL, N_("Blu-ray disc key database"),
                 N_("Optional local KEYDB.cfg for direct disc playback. Leave empty to use the system default."))
    add_bool("bluray-menu", true, BD_MENU_TEXT, BD_MENU_LONGTEXT)
    add_integer_with_range("bluray-hd-caching", 0, 0, 60000,
        N_("Direct HD Blu-ray caching (ms)"),
        N_("Use a separate read buffer for direct 720p or 1080p titles. Zero inherits disc caching."))
    add_string("bluray-region", ppsz_region_code[REGION_DEFAULT], BD_REGION_TEXT, BD_REGION_LONGTEXT)
        change_string_list(ppsz_region_code, ppsz_region_code_text)

#if defined(BLURAY_SET_JAVA_HOME) || defined(BLURAY_ENABLE_PERSISTENT_STORAGE)
    set_section(BD_BDJ_SETTINGS_TEXT, NULL)
#  ifdef BLURAY_SET_JAVA_HOME
    add_directory("bluray-java-home", NULL, BD_BDJ_JAVA_HOME_TEXT, BD_BDJ_JAVA_HOME_LONGTEXT)
#  endif
#  ifdef BLURAY_ENABLE_PERSISTENT_STORAGE
    add_bool("bluray-persistent-storage", true, BD_BDJ_PERS_STOR_TEXT, BD_BDJ_PERS_STOR_LONGTEXT)
#  endif
#endif

    add_shortcut("bluray", "file")

    set_callbacks(blurayOpen, blurayClose)

#ifdef BLURAY_DEMUX
    /* demux module */
    add_submodule()
        set_description( "BluRay demuxer" )
        set_subcategory( SUBCAT_INPUT_DEMUX )
        set_capability( "demux", 7 )
        set_callbacks( blurayOpen, blurayClose )
#endif

vlc_module_end ()

/* libbluray's overlay.h defines 2 types of overlay (bd_overlay_plane_e). */
#define MAX_OVERLAY 2

typedef enum OverlayStatus {
    Closed = 0,
    ToDisplay,  //Used to mark the overlay to be displayed the first time.
    Displayed,
    Outdated    //used to update the overlay after it has been sent to the vout
} OverlayStatus;

typedef struct bluray_spu_updater_sys_t bluray_spu_updater_sys_t;

typedef struct bluray_overlay_t
{
    /* this lock is held while vout accesses overlay. => overlay can't
     * be modified. */
    vlc_mutex_t         lock;
    bool                b_on_vout;
    bool                suspended;
    OverlayStatus       status;
    vlc_spu_regions     regions;
    uint16_t            width, height;

    /* pointer to last subpicture updater.
     * used to disconnect this overlay from vout when:
     * - the overlay is closed
     * - vout is changed and this overlay is sent to the new vout
     */
    bluray_spu_updater_sys_t *p_updater;
} bluray_overlay_t;

typedef struct
{
    BLURAY              *bluray;
    vlc_tick_t          open_started;
    bool                b_draining;
    vlc_tick_t          drain_deadline;

    /* Titles */
    unsigned int        i_title;
    unsigned int        i_main_title;
    unsigned            hd_cache_ms;
    input_title_t       **pp_title;
    unsigned            cur_title;
    unsigned            menu_title;
    uint32_t            menu_playlist;
    unsigned            direct_title;
    struct episode_lookup *lookup;
    unsigned            playlist_count;
    uint32_t            playlists[128]; /* direct entries after Top Menu */
    atomic_bool         uhd_video;
    atomic_bool         hd_java_plane;
    atomic_int          java_menu; /* -1 no Java plane, 0 transparent, 1 visible */
    unsigned            cur_seekpoint;
    unsigned            updates;

    /* Events */
    DECL_ARRAY(BD_EVENT) events_delayed;

    vlc_mutex_t             pl_info_lock;
    BLURAY_TITLE_INFO      *p_pl_info;
    struct bd_track_hints  track_hints;
    BLURAY_TITLE_INFO      *opening_title; /* direct play, until first read */
    const BLURAY_CLIP_INFO *p_clip_info;
    enum
    {
        BD_CLIP_APP_TYPE_TS_MAIN_PATH_MOVIE = 1,
        BD_CLIP_APP_TYPE_TS_MAIN_PATH_TIMED_SLIDESHOW = 2,
        BD_CLIP_APP_TYPE_TS_MAIN_PATH_BROWSABLE_SLIDESHOW = 3,
        BD_CLIP_APP_TYPE_TS_SUB_PATH_BROWSABLE_SLIDESHOW = 4,
        BD_CLIP_APP_TYPE_TS_SUB_PATH_INTERACTIVE_MENU = 5,
        BD_CLIP_APP_TYPE_TS_SUB_PATH_TEXT_SUBTITLE = 6,
        BD_CLIP_APP_TYPE_TS_SUB_PATH_ELEMENTARY_STREAM_PATH = 7,
    } clip_application_type;

    /* Attachments */
    int                 i_attachments;
    input_attachment_t  **attachments;
    int                 i_cover_idx;

    /* Meta information */
    const META_DL       *p_meta;

    /* Menus */
    bool                b_fatal_error;
    bool                b_menu_failed;      /* the disc menu could not run: play without it */
    unsigned            i_argb_flush_logged; /* limits a debug message */
    bool                b_overlay_refused;  /* limits a warning */
    char                *psz_mounted_device; /* drive this module mounted, or NULL */
    bool                b_menu;
    bool                b_menu_open;
    bool                menu_frame;
    bool                b_popup_available;
    vlc_tick_t          i_still_end_time;
    struct
    {
        bluray_overlay_t *p_overlays[MAX_OVERLAY];
        vlc_mutex_t  lock; /* used to lock BD-J overlay open/close while overlays are being sent to vout */
    } bdj;

    /* */
    vlc_mouse_t         oldmouse;

    /* TS stream */
    es_out_t            *p_tf_out;
    es_out_t            *p_out;
    bool                b_spu_enable;       /* enabled / disabled */
    vlc_demux_chained_t *p_parser;
    bool                b_flushed;
    bool                b_pl_playing;       /* true when playing playlist */

    /* The time stamp that is the start of the title. The time stamps of a
     * clip start at its "in" time, which can be more than an hour. */
    vlc_tick_t          i_normal_time;
    bool                b_normal_time_pending; /* work it out again after a jump */

    /* stream input */
    vlc_mutex_t         read_block_lock;

    /* Used to store bluray disc path */
    char                *psz_bd_path;
} demux_sys_t;

/*
 * Local ES index storage
 */
typedef struct
{
    es_format_t fmt;
    es_out_id_t *p_es;
    int i_next_block_flags;
    bool b_recyling;
} es_pair_t;

static bool es_pair_Add(vlc_array_t *p_array, const es_format_t *p_fmt,
                        es_out_id_t *p_es)
{
    es_pair_t *p_pair = malloc(sizeof(*p_pair));
    if (likely(p_pair != NULL))
    {
        p_pair->p_es = p_es;
        p_pair->i_next_block_flags = 0;
        p_pair->b_recyling = false;
        if(vlc_array_append(p_array, p_pair) != VLC_SUCCESS)
        {
            free(p_pair);
            p_pair = NULL;
        }
        else
        {
            es_format_Init(&p_pair->fmt, p_fmt->i_cat, p_fmt->i_codec);
            es_format_Copy(&p_pair->fmt, p_fmt);
        }
    }
    return p_pair != NULL;
}

static void es_pair_Delete(es_pair_t *p_pair)
{
    es_format_Clean(&p_pair->fmt);
    free(p_pair);
}

static void es_pair_Remove(vlc_array_t *p_array, es_pair_t *p_pair)
{
    vlc_array_remove(p_array, vlc_array_index_of_item(p_array, p_pair));
    es_pair_Delete(p_pair);
}

static es_pair_t *getEsPair(vlc_array_t *p_array,
                            bool (*match)(const es_pair_t *, const void *),
                            const void *param)
{
    for (size_t i = 0; i < vlc_array_count(p_array); ++i)
    {
        es_pair_t *p_pair = vlc_array_item_at_index(p_array, i);
        if(match(p_pair, param))
            return p_pair;
    }
    return NULL;
}

static bool es_pair_compare_PID(const es_pair_t *p_pair, const void *p_pid)
{
    return p_pair->fmt.i_id == *((const int *)p_pid);
}

static bool es_pair_compare_ES(const es_pair_t *p_pair, const void *p_es)
{
    return p_pair->p_es == (const es_out_id_t *)p_es;
}

static bool es_pair_compare_Unused(const es_pair_t *p_pair, const void *priv)
{
    VLC_UNUSED(priv);
    return p_pair->b_recyling;
}

static es_pair_t *getEsPairByPID(vlc_array_t *p_array, int i_pid)
{
    return getEsPair(p_array, es_pair_compare_PID, &i_pid);
}

static es_pair_t *getEsPairByES(vlc_array_t *p_array, const es_out_id_t *p_es)
{
    return getEsPair(p_array, es_pair_compare_ES, p_es);
}

static es_pair_t *getUnusedEsPair(vlc_array_t *p_array)
{
    return getEsPair(p_array, es_pair_compare_Unused, 0);
}

/*
 * Subpicture updater
*/
struct bluray_spu_updater_sys_t
{
    vlc_mutex_t          lock;      // protect p_overlay pointer and ref_cnt
    bluray_overlay_t    *p_overlay; // NULL if overlay has been closed
    int                  ref_cnt;   // one reference in vout (subpicture_t), one in input (bluray_overlay_t)
};

/*
 * cut the connection between vout and overlay.
 * - called when vout is closed or overlay is closed.
 * - frees bluray_spu_updater_sys_t when both sides have been closed.
 */
static void unref_subpicture_updater(bluray_spu_updater_sys_t *p_sys)
{
    vlc_mutex_lock(&p_sys->lock);
    int refs = --p_sys->ref_cnt;
    p_sys->p_overlay = NULL;
    vlc_mutex_unlock(&p_sys->lock);

    if (refs < 1)
        free(p_sys);
}

/* Get a 3 char code
 * FIXME: partiallyy duplicated from src/input/es_out.c
 */
static const char *DemuxGetLanguageCode( demux_t *p_demux, const char *psz_var )
{
    const iso639_lang_t *pl;
    char *psz_lang;
    char *p;

    psz_lang = var_CreateGetString( p_demux, psz_var );
    if( !psz_lang )
        return LANGUAGE_DEFAULT;

    /* XXX: we will use only the first value
     * (and ignore other ones in case of a list) */
    if( ( p = strchr( psz_lang, ',' ) ) )
        *p = '\0';

    pl = vlc_find_iso639( psz_lang, true );

    free( psz_lang );

    if( pl != NULL )
        return pl->psz_iso639_2T;

    return LANGUAGE_DEFAULT;
}

/*****************************************************************************
 * Local prototypes
 *****************************************************************************/
static es_out_t *esOutNew(vlc_object_t*, es_out_t *, void *);

static int   blurayControl(demux_t *, int, va_list);
/* The helper runs with no GUI. Only the demux thread mutates titles.
 * Closing the control pipe cancels in-flight HTTP and disc reads. */
struct episode_lookup {
    pid_t pid;
    vlc_thread_t thread;
    atomic_bool ready;
    int cancel, output;
    char labels[128 * 256 + 1];
};

static int episodePipe(int fd[2])
{
#ifdef _WIN32
    /* vlc_pipe creates overlapped handles. The worker uses blocking stdio. */
    return _pipe(fd, 8192, _O_BINARY | _O_NOINHERIT);
#else
    return vlc_pipe(fd);
#endif
}

static void *episodeRead(void *opaque)
{
    struct episode_lookup *job = opaque;
    size_t used = 0;
    while (used < sizeof(job->labels) - 1) {
        ssize_t n = read(job->output, job->labels + used,
                         sizeof(job->labels) - 1 - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        used += n;
    }
    close(job->output);
    job->labels[used] = 0;
    if (vlc_waitpid(job->pid) != 0 || used == sizeof(job->labels) - 1)
        job->labels[0] = 0;
    atomic_store(&job->ready, true);
    return NULL;
}

static void episodeStop(demux_sys_t *sys)
{
    struct episode_lookup *job = sys->lookup;
    if (!job)
        return;
    close(job->cancel);
    vlc_join(job->thread, NULL);
    free(job);
    sys->lookup = NULL;
}

static void episodeStart(demux_t *demux)
{
    demux_sys_t *sys = demux->p_sys;
    const bool online = var_InheritBool(demux, "metadata-network-access");
    const char *name = sys->p_meta ? sys->p_meta->di_name : NULL;
    if (EMPTY_STR(name))
        name = bd_get_disc_info(sys->bluray)->udf_volume_id;
    if (EMPTY_STR(name) || strlen(name) > 256 || strpbrk(name, "\"\\/\r\n"))
        return;

    const char *root = sys->psz_bd_path;
    if (root && (strlen(root) > 2048 || strchr(root, '"') ||
                 !strncmp(root, "\\\\", 2) || !strncmp(root, "//", 2)))
        return;
    char dir[2100], title[260], entries[128][32];
#ifdef _WIN32
    /* Windows vlc_spawn joins argv verbatim, including spaces. */
    snprintf(dir, sizeof(dir), "\"%s/BDMV/JAR\"", root ? root : ".");
    snprintf(title, sizeof(title), "\"%s\"", name);
    const char *exe = "vlccraft-bluray-episodes.exe";
#else
    snprintf(dir, sizeof(dir), "%s/BDMV/JAR", root ? root : ".");
    snprintf(title, sizeof(title), "%s", name);
    const char *exe = "vlccraft-bluray-episodes";
#endif
    const char *argv[4 + ARRAY_SIZE(entries) + 1] = { exe, online ? "--player" : "--player-offline", title, dir };
    unsigned count = 0;
    bool missing = false;
    const struct bluray_playlist_range range =
        blurayPlaylistRange(sys->b_menu, sys->playlist_count, sys->i_title);
    for (unsigned i = range.first; i < range.end; ++i) {
        input_title_t *t = sys->pp_title[i];
        const char *id = episodePlaylistId(t->psz_name);
        if (t->i_length < VLC_TICK_FROM_SEC(60) || !id)
            continue;
        if (count >= ARRAY_SIZE(entries))
            return;
        missing |= !strstr(t->psz_name, " | ");
        snprintf(entries[count], sizeof(entries[count]), "%.5s=%" PRId64,
                 id, (int64_t)SEC_FROM_VLC_TICK(t->i_length));
        argv[4 + count] = entries[count];
        count++;
    }
    if (!missing || count < 2)
        return;
    char *path = config_GetSysPath(VLC_PKG_LIBEXEC_DIR, exe);
    if (!path)
        return;
    struct episode_lookup *job = malloc(sizeof(*job));
    int control[2], output[2];
    if (!job || episodePipe(control))
        goto fail;
    if (episodePipe(output)) {
        close(control[0]);
        close(control[1]);
        goto fail;
    }
    int fdv[] = {control[0], output[1], -1, -1};
    int err = vlc_spawn(&job->pid, path, fdv, argv);
    close(control[0]);
    close(output[1]);
    job->cancel = control[1];
    job->output = output[0];
    atomic_init(&job->ready, false);
    if (err || vlc_clone(&job->thread, episodeRead, job)) {
        close(job->cancel);
        close(job->output);
        if (!err)
            vlc_waitpid(job->pid);
        goto fail;
    }
    free(path);
    sys->lookup = job;
    msg_Dbg(demux, "Started background title lookup for %u playlists", count);
    return;
fail:
    msg_Dbg(demux, "Episode helper unavailable, keeping local labels");
    free(job);
    free(path);
}

static void episodePoll(demux_t *demux)
{
    demux_sys_t *sys = demux->p_sys;
    struct episode_lookup *job = sys->lookup;
    if (!job || !atomic_load(&job->ready))
        return;

    const struct bluray_playlist_range range =
        blurayPlaylistRange(sys->b_menu, sys->playlist_count, sys->i_title);
    unsigned applied = 0;
    char *next;
    for (char *line = job->labels; (next = strchr(line, '\n')); line = next + 1) {
        *next = 0;
        if (strlen(line) < 7 || line[5] != '\t' || strpbrk(line + 6, "\r\t") ||
            strlen(line + 6) > 240 || !IsUTF8(line + 6))
            continue;
        for (unsigned i = range.first; i < range.end; i++) {
            input_title_t *t = sys->pp_title[i];
            const char *id = episodePlaylistId(t->psz_name);
            if (!id || strncmp(id, line, 5) || strstr(t->psz_name, " | "))
                continue;
            char *label;
            if (asprintf(&label, "%s | %s", t->psz_name, line + 6) >= 0) {
                free(t->psz_name);
                t->psz_name = label;
                applied++;
            }
            break;
        }
    }
    if (applied)
        sys->updates |= INPUT_UPDATE_TITLE_LIST | INPUT_UPDATE_TITLE | INPUT_UPDATE_SEEKPOINT;
    msg_Dbg(demux, "Applied %u automatic playlist names", applied);
    episodeStop(sys);
}

static int   blurayDemux(demux_t *);

static void  blurayInitTitles(demux_t *p_demux, uint32_t menu_titles);
static int   bluraySetTitle(demux_t *p_demux, int i_title);

static void  blurayOverlayProc(void *ptr, const BD_OVERLAY * const overlay);
static void  blurayArgbOverlayProc(void *ptr, const BD_ARGB_OVERLAY * const overlay);
static void  blurayCloseOverlay(demux_t *p_demux, int plane);

static void  onMouseEvent(const vlc_mouse_t *mouse, void *user_data);
static void  blurayRestartParser(demux_t *p_demux, bool, bool);
static void  notifyDiscontinuityToParser( demux_sys_t *p_sys );

#define STILL_IMAGE_NOT_SET    0
#define STILL_IMAGE_INFINITE  -1

#define CURRENT_TITLE p_sys->pp_title[p_sys->cur_title]
#define CUR_LENGTH    CURRENT_TITLE->i_length

/* */
static void FindMountPoint(char **file)
{
    char *device = *file;
#ifdef HAVE_GETMNTENT_R
    /* bd path may be a symlink (e.g. /dev/dvd -> /dev/sr0), so make sure
     * we look up the real device */
    char *bd_device = realpath(device, NULL);
    if (bd_device == NULL)
        return;

    struct stat st;
    if (lstat (bd_device, &st) == 0 && S_ISBLK (st.st_mode)) {
        FILE *mtab = setmntent ("/proc/self/mounts", "r");
        if (mtab) {
            struct mntent *m, mbuf;
            char buf [8192];

            while ((m = getmntent_r (mtab, &mbuf, buf, sizeof(buf))) != NULL) {
                if (!strcmp (m->mnt_fsname, bd_device)) {
                    free(device);
                    *file = strdup(m->mnt_dir);
                    break;
                }
            }
            endmntent (mtab);
        }
    }
    free(bd_device);

#elif defined(__APPLE__)
    struct stat st;
    if (!stat (device, &st) && S_ISBLK (st.st_mode)) {
        int fs_count = getfsstat (NULL, 0, MNT_NOWAIT);
        if (fs_count > 0) {
            int bufSize = fs_count * sizeof (struct statfs);
            struct statfs* mbuf = malloc(bufSize);
            getfsstat (mbuf, bufSize, MNT_NOWAIT);
            for (int i = 0; i < fs_count; ++i)
                if (!strcmp (mbuf[i].f_mntfromname, device)) {
                    free(device);
                    *file = strdup(mbuf[i].f_mntonname);
                    free(mbuf);
                    return;
                }

            free(mbuf);
        }
    }
#else
# warning Disc device to mount point not implemented
    VLC_UNUSED( device );
#endif
}

#ifdef BLURAY_CAN_MOUNT
/*
 * Asks the desktop's disk service to mount or unmount a drive (read-only).
 * No rights beyond those of the user are needed, nothing is asked.
 */
static bool blurayRunUdisks(demux_t *p_demux, const char *psz_device, bool b_mount)
{
    const char *argv_mount[] = { "udisksctl", "mount", "--block-device", psz_device,
                                 "--options", "ro", "--no-user-interaction", NULL };
    const char *argv_unmount[] = { "udisksctl", "unmount", "--block-device", psz_device,
                                   "--no-user-interaction", NULL };
    int null_fd = vlc_open("/dev/null", O_RDWR);
    if (null_fd == -1)
        return false;

    const int fdv[] = { null_fd, null_fd, null_fd, -1 };
    pid_t pid;
    int ret = vlc_spawnp(&pid, "udisksctl", fdv, b_mount ? argv_mount : argv_unmount);
    vlc_close(null_fd);
    if (ret != 0)
    {
        msg_Dbg(p_demux, "udisksctl could not be started");
        return false;
    }
    return vlc_waitpid(pid) == 0;
}

/*
 * A Java menu reads the playlist files of the disc by itself. libbluray hands
 * it those files only when the disc is mounted: read straight from the drive,
 * the menu program runs but draws nothing. So a disc that is not mounted is
 * mounted for as long as it plays, and unmounted again in blurayClose().
 */
static void blurayMountReadOnly(demux_t *p_demux)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    struct stat st;

    if (!p_sys->psz_bd_path)
        return;
    if (vlc_stat(p_sys->psz_bd_path, &st) != 0 || !S_ISBLK(st.st_mode))
        return; /* a folder, an image file, or a drive that is mounted already */

    char *psz_device = strdup(p_sys->psz_bd_path);
    if (!psz_device)
        return;
    if (!blurayRunUdisks(p_demux, psz_device, true))
    {
        msg_Warn(p_demux, "could not mount Blu-ray for menu or edition lookup");
        free(psz_device);
        return;
    }

    FindMountPoint(&p_sys->psz_bd_path);
    msg_Dbg(p_demux, "disc mounted read-only at %s", p_sys->psz_bd_path);
    p_sys->psz_mounted_device = psz_device;
}
#endif

/*****************************************************************************
 * BD-J background video
 *****************************************************************************/

static void bluraySendBackgroundImage(vlc_object_t *p_obj,
                                      es_out_t *p_dst_out,
                                      es_out_id_t *p_es,
                                      const video_format_t *p_fmt)
{
    msg_Info(p_obj, "Start background");

    assert(p_fmt->i_chroma == VLC_CODEC_I420);
    block_t *p_block = block_Alloc(p_fmt->i_width * p_fmt->i_height * 3 / 2);
    if (!p_block) {
        msg_Err(p_obj, "Error allocating block for background video");
        return;
    }

    // XXX TODO: what would be correct timestamp ???
    p_block->i_dts = p_block->i_pts = vlc_tick_now() + VLC_TICK_FROM_MS(40);

    uint8_t *p = p_block->p_buffer;
    // Set I420 black
    memset(p, 0, p_fmt->i_width * p_fmt->i_height);
    p += p_fmt->i_width * p_fmt->i_height;
    memset(p, 0x80, p_fmt->i_width * p_fmt->i_height / 2);

    es_out_SetPCR(p_dst_out, p_block->i_dts - VLC_TICK_FROM_MS(40));
    es_out_Control(p_dst_out, ES_OUT_SET_ES, p_es);
    es_out_Send(p_dst_out, p_es, p_block);
    es_out_Control( p_dst_out, ES_OUT_VOUT_SET_MOUSE_EVENT, p_es, onMouseEvent, p_obj );
    es_out_SetPCR(p_dst_out, p_block->i_dts);
}

/*****************************************************************************
 * cache current playlist (title) information
 *****************************************************************************/

static void discardOpeningTitle(demux_sys_t *sys)
{
    if (sys->opening_title) {
        bd_free_title_info(sys->opening_title);
        sys->opening_title = NULL;
    }
}

static void setTitleInfo(demux_sys_t *p_sys, BLURAY_TITLE_INFO *info)
{
    vlc_mutex_lock(&p_sys->pl_info_lock);

    if (p_sys->p_pl_info) {
        bd_free_title_info(p_sys->p_pl_info);
    }
    p_sys->p_pl_info   = info;
    p_sys->p_clip_info = NULL;

    if (p_sys->p_pl_info && p_sys->p_pl_info->clip_count) {
        p_sys->p_clip_info = &p_sys->p_pl_info->clips[0];
    }

    vlc_mutex_unlock(&p_sys->pl_info_lock);
}

/*****************************************************************************
 * create input attachment for thumbnail
 *****************************************************************************/

static void attachThumbnail(demux_t *p_demux)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    if (!p_sys->p_meta)
        return;

#if BLURAY_VERSION >= BLURAY_VERSION_CODE(0,9,0)
    if (p_sys->p_meta->thumb_count > 0 && p_sys->p_meta->thumbnails) {
        int64_t size;
        void *data;
        if (bd_get_meta_file(p_sys->bluray, p_sys->p_meta->thumbnails[0].path, &data, &size) > 0) {
            char psz_name[64];
            input_attachment_t *p_attachment;

            snprintf(psz_name, sizeof(psz_name), "picture%d_%s", p_sys->i_attachments, p_sys->p_meta->thumbnails[0].path);

            p_attachment = vlc_input_attachment_New(psz_name, NULL, "Album art", data, size);
            if (p_attachment) {
                p_sys->i_cover_idx = p_sys->i_attachments;
                TAB_APPEND(p_sys->i_attachments, p_sys->attachments, p_attachment);
            }
        }
        free(data);
    }
#endif
}

/*****************************************************************************
 * stream input
 *****************************************************************************/

static int probeStream(demux_t *p_demux)
{
    /* input must be seekable */
    bool b_canseek = false;
    vlc_stream_Control( p_demux->s, STREAM_CAN_SEEK, &b_canseek );
    if (!b_canseek) {
        return VLC_EGENERIC;
    }

    /* first sector(s) should be filled with zeros */
    ssize_t i_peek;
    const uint8_t *p_peek;
    i_peek = vlc_stream_Peek( p_demux->s, &p_peek, 2048 );
    if( i_peek != 2048 ) {
        return VLC_EGENERIC;
    }
    while (i_peek > 0) {
        if (p_peek[ --i_peek ]) {
            return VLC_EGENERIC;
        }
    }

    return VLC_SUCCESS;
}

#ifdef BLURAY_DEMUX
static int blurayReadBlock(void *object, void *buf, int lba, int num_blocks)
{
    demux_t *p_demux = (demux_t*)object;
    demux_sys_t *p_sys = p_demux->p_sys;
    int result = -1;

    assert(p_demux->s != NULL);

    vlc_mutex_lock(&p_sys->read_block_lock);

    if (vlc_stream_Seek( p_demux->s, lba * INT64_C(2048) ) == VLC_SUCCESS) {
        size_t  req = (size_t)2048 * num_blocks;
        ssize_t got;

        got = vlc_stream_Read( p_demux->s, buf, req);
        if (got < 0) {
            msg_Err(p_demux, "read from lba %d failed", lba);
        } else {
            result = got / 2048;
        }
    } else {
       msg_Err(p_demux, "seek to lba %d failed", lba);
    }

    vlc_mutex_unlock(&p_sys->read_block_lock);

    return result;
}
#endif

/*****************************************************************************
 * probing of local files
 *****************************************************************************/

/* Descriptor Tag (ECMA 167, 3/7.2) */
static int decode_descriptor_tag(const uint8_t *buf)
{
    uint16_t id;
    uint8_t  checksum = 0;
    int      i;

    id = buf[0] | (buf[1] << 8);

    /* calculate tag checksum */
    for (i = 0; i < 4; i++) {
        checksum = (uint8_t)(checksum + buf[i]);
    }
    for (i = 5; i < 16; i++) {
        checksum = (uint8_t)(checksum + buf[i]);
    }

    if (checksum != buf[4]) {
        return -1;
    }

    return id;
}

static int probeFile(const char *psz_name)
{
    struct stat stat_info;
    uint8_t peek[2048];
    unsigned i;
    int ret = VLC_EGENERIC;
    int fd;

    fd = vlc_open(psz_name, O_RDONLY | O_NONBLOCK);
    if (fd == -1) {
        return VLC_EGENERIC;
    }

    if (fstat(fd, &stat_info) == -1) {
        goto bailout;
    }
    if (!S_ISREG(stat_info.st_mode) && !S_ISBLK(stat_info.st_mode)) {
        goto bailout;
    }

    /* first sector should be filled with zeros */
    if (read(fd, peek, sizeof(peek)) != sizeof(peek)) {
        goto bailout;
    }
    for (i = 0; i < sizeof(peek); i++) {
        if (peek[ i ]) {
            goto bailout;
        }
    }

    /* Check AVDP tag checksum */
    if (lseek(fd, 256 * 2048, SEEK_SET) == -1 ||
        read(fd, peek, 16) != 16 ||
        decode_descriptor_tag(peek) != 2) {
        goto bailout;
    }

    ret = VLC_SUCCESS;

bailout:
    vlc_close(fd);
    return ret;
}

static BLURAY *openDiscPath(demux_t *p_demux, const char *keydb)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    p_sys->bluray = bd_init();
#ifdef BLURAY_SET_JAVA_HOME
    char *psz_java_home = var_InheritString(p_demux, "bluray-java-home");
    bd_set_player_setting_str(p_sys->bluray, BLURAY_PLAYER_JAVA_HOME, psz_java_home);
    free(psz_java_home);
#endif
#ifdef BLURAY_ENABLE_PERSISTENT_STORAGE
    bool b_persistent_storage = var_InheritBool(p_demux, "bluray-persistent-storage");
    bd_set_player_setting(p_sys->bluray, BLURAY_PLAYER_SETTING_PERSISTENT_STORAGE, b_persistent_storage);
#endif
    if (!bd_open_disc(p_sys->bluray, p_sys->psz_bd_path, keydb)) {
        bd_close(p_sys->bluray);
        p_sys->bluray = NULL;
    }
    return p_sys->bluray;
}

#if defined(BLURAY_CAN_MOUNT) || defined(_WIN32)
/* Reopen the disc with the one-row database from the edition helper. Keep
 * the first handle unless the new one can really decrypt the disc. */
static void reopenDiscEdition(demux_t *demux, const char *keydb)
{
    demux_sys_t *sys = demux->p_sys;
    BLURAY *original = sys->bluray;
    BLURAY *retry = openDiscPath(demux, keydb); /* replaces sys->bluray */
    const BLURAY_DISC_INFO *matched = retry ? bd_get_disc_info(retry) : NULL;
    if (matched && matched->aacs_handled) {
        bd_close(original);
        msg_Dbg(demux, "Verified local Blu-ray edition and reopened disc");
        return;
    }
    msg_Dbg(demux, "Edition row did not open the disc (AACS error %d)",
            matched ? matched->aacs_error_code : -1);
    if (retry)
        bd_close(retry);
    sys->bluray = original;
}
#endif

#ifdef BLURAY_CAN_MOUNT
/*
 * When no stored processing key matches, run the small local edition matcher
 * against the configured KEYDB.cfg. It reads only the disc's playlist files
 * and prints the playlist's volume label when its edition is known, never the
 * movie keys themselves.
 */
static void retryDiscEdition(demux_t *demux, const char *database)
{
    demux_sys_t *sys = demux->p_sys;
    const BLURAY_DISC_INFO *info = bd_get_disc_info(sys->bluray);
    if (!info || !info->aacs_detected || info->aacs_handled ||
        info->aacs_error_code != BD_AACS_NO_PK)
        return;

    char *script = config_GetSysPath(VLC_PKG_LIBEXEC_DIR, "vlccraft-disc-match.py");
    if (!script)
        return;
    FILE *check = fopen(script, "rb");
    if (!check) {
        free(script);
        return;
    }
    bool readable = fgetc(check) != EOF;
    fclose(check);
    if (!readable) {
        msg_Warn(demux, "edition helper %s is unreadable", script);
        free(script);
        return;
    }

    if (!sys->b_menu)
        blurayMountReadOnly(demux);
    const char *root = sys->psz_bd_path;
    struct stat root_stat;
    if (!root || vlc_stat(root, &root_stat) != 0 || !S_ISDIR(root_stat.st_mode)) {
        free(script);
        return;
    }

    char label_buffer[64];
    const char *label = info->udf_volume_id && *info->udf_volume_id
                      ? info->udf_volume_id : NULL;
    if (!label) {
        const char *base = strrchr(root, '/');
        base = base ? base + 1 : root;
        if (*base && strlen(base) < sizeof(label_buffer)) {
            label = strcpy(label_buffer, base);
        }
    }
    if (!label || !*label) {
        free(script);
        return;
    }

    int fd = (int)memfd_create("vlccraft-bdj", MFD_CLOEXEC);
    if (fd < 0) {
        free(script);
        return;
    }
    int fds[4] = {-1, fd, -1, -1};
    const char *argv[7] = {
        "/usr/bin/python3", "-I", script, root, database, label, NULL
    };
    pid_t pid = -1;
    bool done = vlc_spawn(&pid, "/usr/bin/python3", fds, argv) == 0
                && vlc_waitpid(pid) == 0;
    struct stat result_stat;
    if (done && fstat(fd, &result_stat) == 0 &&
        result_stat.st_size > 0 && result_stat.st_size <= 262144 &&
        lseek(fd, 0, SEEK_SET) == 0) {
        char path[64];
        snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
        reopenDiscEdition(demux, path);
    }
    vlc_close(fd);
    free(script);
}
#elif defined(_WIN32)
/* vlc_spawn joins the arguments verbatim on Windows, so quote each one. A
 * backslash before the closing quote would escape it: write it as a slash. */
static bool discMatchArgument(char *out, size_t size, const char *value)
{
    const size_t len = strlen(value);
    if (len == 0 || len + 3 > size || strchr(value, '"'))
        return false;
    snprintf(out, size, "\"%s\"", value);
    for (char *last = out + len; last > out && *last == '\\'; --last)
        *last = '/';
    return true;
}

/*
 * Windows counterpart of the Linux edition matcher. The native helper
 * vlccraft-disc-match.exe proves a candidate row by decrypting real units
 * with libaacs and returns that single row through an anonymous pipe. The
 * row then goes into a new file in the user's temporary folder. This process
 * keeps the file open without write or delete sharing while libaacs reads
 * it, so no other process can replace it, and removes it afterwards.
 */
static void retryDiscEdition(demux_t *demux, const char *database)
{
    enum { MAX_ROW = 262144 };
    demux_sys_t *sys = demux->p_sys;
    const BLURAY_DISC_INFO *info = bd_get_disc_info(sys->bluray);
    if (!info || !info->aacs_detected || info->aacs_handled ||
        info->aacs_error_code != BD_AACS_NO_PK)
        return;

    const char *root = sys->psz_bd_path;
    if (!root || !strncmp(root, "\\\\", 2) || !strncmp(root, "//", 2))
        return;
    char label_buffer[64];
    const char *label = info->udf_volume_id;
    if (EMPTY_STR(label)) {
        /* A folder copy of a disc: use the folder name, as on Linux. */
        const char *end = root + strlen(root);
        while (end > root && (end[-1] == '/' || end[-1] == '\\'))
            --end;
        const char *base = end;
        while (base > root && base[-1] != '/' && base[-1] != '\\' && base[-1] != ':')
            --base;
        if (end == base) {
            /* A drive root: libbluray reads the disc through Windows and so
             * has no volume name. Ask Windows for it. */
            wchar_t drive[4] = { (wchar_t)(unsigned char)root[0], L':', L'\\', 0 };
            wchar_t name[MAX_PATH + 1];
            if (end - root != 2 || root[1] != ':' ||
                !GetVolumeInformationW(drive, name, ARRAY_SIZE(name), NULL, NULL, NULL, NULL, 0) ||
                !WideCharToMultiByte(CP_UTF8, 0, name, -1, label_buffer, sizeof(label_buffer), NULL, NULL) ||
                !label_buffer[0]) {
                msg_Dbg(demux, "No volume name for the edition helper");
                return;
            }
        } else {
            if ((size_t)(end - base) >= sizeof(label_buffer))
                return;
            memcpy(label_buffer, base, end - base);
            label_buffer[end - base] = 0;
        }
        label = label_buffer;
    }

    char arg_root[2100], arg_database[2100], arg_label[140];
    if (!discMatchArgument(arg_root, sizeof(arg_root), root) ||
        !discMatchArgument(arg_database, sizeof(arg_database), database) ||
        !discMatchArgument(arg_label, sizeof(arg_label), label))
        return;

    const char *exe = "vlccraft-disc-match.exe";
    char *helper = config_GetSysPath(VLC_PKG_LIBEXEC_DIR, exe);
    char *row = malloc(MAX_ROW + 1);
    int output[2];
    if (!helper || !row || _pipe(output, 65536, _O_BINARY | _O_NOINHERIT)) {
        free(helper);
        free(row);
        return;
    }
    const int fds[4] = { -1, output[1], -1, -1 };
    const char *argv[] = { exe, arg_root, arg_database, arg_label, NULL };
    pid_t pid;
    const int err = vlc_spawn(&pid, helper, fds, argv);
    close(output[1]);
    free(helper);
    size_t used = 0;
    if (!err) {
        /* The helper ends itself after 25 seconds, which closes the pipe. */
        for (;;) {
            int n = read(output[0], row + used, MAX_ROW + 1 - used);
            if (n <= 0)
                break;
            used += n;
            if (used > MAX_ROW)
                break;
        }
    }
    close(output[0]);
    if (err) {
        msg_Dbg(demux, "Edition helper unavailable");
        free(row);
        return;
    }
    /* The pipe closed, so the helper has ended and its process may already
     * be gone: then there is no exit code to read (-1). The row counts only
     * if it really opens the disc below. */
    const int status = vlc_waitpid(pid);
    if ((status != 0 && status != -1) || used == 0 || used > MAX_ROW) {
        msg_Dbg(demux, "Edition helper found no row (status %d, %zu bytes)", status, used);
        free(row);
        return;
    }

    /* <user's temporary folder>\vlccraft-disc-<32 random hex digits>.cfg */
    static const wchar_t prefix[] = L"vlccraft-disc-", suffix[] = L".cfg";
    wchar_t path[MAX_PATH + 64];
    uint8_t random[16];
    DWORD len = GetTempPathW(MAX_PATH, path);
    if (!len || len >= MAX_PATH) {
        free(row);
        return;
    }
    vlc_rand_bytes(random, sizeof(random));
    memcpy(path + len, prefix, sizeof(prefix));
    len += ARRAY_SIZE(prefix) - 1;
    for (size_t i = 0; i < sizeof(random); i++) {
        path[len++] = L"0123456789abcdef"[random[i] >> 4];
        path[len++] = L"0123456789abcdef"[random[i] & 15];
    }
    memcpy(path + len, suffix, sizeof(suffix));
    /* CREATE_NEW never follows or reuses an existing file. */
    HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                              CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY |
                              FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        char *keydb = FromWide(path);
        if (keydb && WriteFile(file, row, (DWORD)used, &written, NULL) &&
            written == used)
            reopenDiscEdition(demux, keydb);
        free(keydb);
        CloseHandle(file);
        DeleteFileW(path);
    } else
        msg_Dbg(demux, "Edition row file not created (error %lu)", GetLastError());
    free(row);
}
#endif

/*****************************************************************************
 * blurayOpen: module init function
 *****************************************************************************/
static int blurayOpen(vlc_object_t *object)
{
    demux_t *p_demux = (demux_t*)object;
    demux_sys_t *p_sys;
    bool forced;
    uint64_t i_init_pos = 0;

    const char *error_msg = NULL;
    const char *error_title = _("Blu-ray error");
#define BLURAY_ERROR(s) do { error_msg = s; goto error; } while(0)

    if (p_demux->out == NULL)
        return VLC_EGENERIC;

    forced = !strncasecmp(p_demux->psz_url, "bluray:", 7);

    if (p_demux->s) {
        if (!strncasecmp(p_demux->psz_url, "file:", 5)) {
            /* use access_demux for local files */
            return VLC_EGENERIC;
        }

        if (probeStream(p_demux) != VLC_SUCCESS) {
            return VLC_EGENERIC;
        }

    } else if (!forced) {
        if (!p_demux->psz_filepath) {
            return VLC_EGENERIC;
        }

        if (probeFile(p_demux->psz_filepath) != VLC_SUCCESS) {
            return VLC_EGENERIC;
        }
    }

    /* */
    p_demux->p_sys = p_sys = vlc_obj_calloc(object, 1, sizeof(*p_sys));
    if (unlikely(!p_sys))
        return VLC_ENOMEM;

    p_sys->i_still_end_time = STILL_IMAGE_NOT_SET;

    /* A per-item shortcut must not change the user's preference, nor
     * mount a disc solely for Java when playing the main feature directly. */
    const char *query = forced ? strchr(p_demux->psz_url, '?') : NULL;
    p_sys->b_menu = !(query && !strcmp(query, "?play=main")) &&
                    var_InheritBool(p_demux, "bluray-menu");

    /* init demux info fields */
    p_sys->updates = 0;
    p_sys->menu_frame = false;

    TAB_INIT(p_sys->i_title, p_sys->pp_title);
    TAB_INIT(p_sys->i_attachments, p_sys->attachments);
    ARRAY_INIT(p_sys->events_delayed);

    vlc_mouse_Init(&p_sys->oldmouse);

    atomic_init(&p_sys->uhd_video, false);
    atomic_init(&p_sys->hd_java_plane, false);
    atomic_init(&p_sys->java_menu, -1);
    vlc_mutex_init(&p_sys->pl_info_lock);
    vlc_mutex_init(&p_sys->bdj.lock);
    vlc_mutex_init(&p_sys->read_block_lock); /* used during bd_open_stream() */

    /* request sub demuxers to skip continuity check as some split
       file concatenation are just resetting counters... */
    var_Create( p_demux, "ts-cc-check", VLC_VAR_BOOL );
    var_SetBool( p_demux, "ts-cc-check", false );
    var_Create( p_demux, "ts-standard", VLC_VAR_STRING );
    var_SetString( p_demux, "ts-standard", "mpeg" );
    var_Create( p_demux, "ts-pmtfix-waitdata", VLC_VAR_BOOL );
    var_SetBool( p_demux, "ts-pmtfix-waitdata", false );
    var_Create( p_demux, "ts-patfix", VLC_VAR_BOOL );
    var_SetBool( p_demux, "ts-patfix", false );
    var_Create( p_demux, "ts-pcr-offsetfix", VLC_VAR_BOOL );
    var_SetBool( p_demux, "ts-pcr-offsetfix", false );

#ifdef DEBUG_BLURAY
    p_bluray_DebugObject = VLC_OBJECT(p_demux);
    bd_set_debug_mask(BLURAY_DEBUG_MASK);
    bd_set_debug_handler(bluray_DebugHandler);
#endif

    /* Open BluRay */
    p_sys->open_started = vlc_tick_now();
    vlc_tick_t opening = p_sys->open_started;
#ifdef BLURAY_DEMUX
    if (p_demux->s) {
        i_init_pos = vlc_stream_Tell(p_demux->s);

        p_sys->bluray = bd_init();
        if (!bd_open_stream(p_sys->bluray, p_demux, blurayReadBlock)) {
            bd_close(p_sys->bluray);
            p_sys->bluray = NULL;
        }
    } else
#endif
    {
        if (!p_demux->psz_filepath) {
            /* no path provided (bluray://). use default DVD device. */
            p_sys->psz_bd_path = var_InheritString(object, "dvd");
        } else {
            /* store current bd path */
            p_sys->psz_bd_path = strdup(p_demux->psz_filepath);
        }

        /* If we're passed a block device, try to convert it to the mount point. */
        FindMountPoint(&p_sys->psz_bd_path);
#ifdef BLURAY_CAN_MOUNT
        if (p_sys->b_menu)
            blurayMountReadOnly(p_demux);
#endif

        opening = vlc_tick_now();
        /* Set opening settings */
        char *keydb = var_InheritString(p_demux, "bluray-keydb");
        p_sys->bluray = openDiscPath(p_demux, keydb);
#if defined(BLURAY_CAN_MOUNT) || defined(_WIN32)
        if (p_sys->bluray && keydb && *keydb)
            retryDiscEdition(p_demux, keydb);
#endif
        free(keydb);
    }
    const vlc_tick_t opened = vlc_tick_now();
    msg_Dbg(p_demux, "Blu-ray mount/path: %" PRId64 " ms, library open: %" PRId64 " ms",
            MS_FROM_VLC_TICK(opening - p_sys->open_started), MS_FROM_VLC_TICK(opened - opening));
    if (!p_sys->bluray) {
        goto error;
    }

    /* Warning the user about AACS/BD+ */
    const BLURAY_DISC_INFO *disc_info = bd_get_disc_info(p_sys->bluray);

    /* Is it a bluray? */
    if (!disc_info->bluray_detected) {
        if (forced) {
            BLURAY_ERROR(_("Path doesn't appear to be a Blu-ray"));
        }
        goto error;
    }

    msg_Info(p_demux, "First play: %i, Top menu: %i\n"
                      "HDMV Titles: %i, BD-J Titles: %i, Other: %i",
             disc_info->first_play_supported, disc_info->top_menu_supported,
             disc_info->num_hdmv_titles, disc_info->num_bdj_titles,
             disc_info->num_unsupported_titles);

    /* AACS */
    if (disc_info->aacs_detected) {
        msg_Dbg(p_demux, "Disc is using AACS");
        const char *setup_title = "Blu-ray AACS (KEYDB.cfg)";
        if (!disc_info->aacs_handled) {
            switch (disc_info->aacs_error_code) {
            case BD_AACS_CORRUPTED_DISC:
                BLURAY_ERROR(_("Blu-ray Disc is corrupted."));
            case BD_AACS_NO_CONFIG:
                error_title = setup_title;
                BLURAY_ERROR(_("No valid AACS configuration was found for this Blu-ray."));
            case BD_AACS_NO_PK:
                error_title = setup_title;
                BLURAY_ERROR(_("The AACS configuration has no matching processing key for this disc."));
            case BD_AACS_NO_CERT:
                error_title = setup_title;
                BLURAY_ERROR(_("The AACS configuration has no valid host certificate."));
            case BD_AACS_CERT_REVOKED:
                error_title = setup_title;
                BLURAY_ERROR(_("The AACS host certificate has been revoked."));
            case BD_AACS_MMC_FAILED:
                BLURAY_ERROR(_("AACS MMC failed."));
            }
        }
        if (!disc_info->libaacs_detected)
            BLURAY_ERROR(_("This Blu-ray Disc needs a library for AACS decoding"
                      ", and your system does not have it."));
    }

    /* BD+ */
    if (disc_info->bdplus_detected) {
        msg_Dbg(p_demux, "Disc is using BD+");
        if (!disc_info->libbdplus_detected)
            BLURAY_ERROR(_("This Blu-ray Disc needs a library for BD+ decoding"
                      ", and your system does not have it."));
        if (!disc_info->bdplus_handled)
            BLURAY_ERROR(_("Your system BD+ decoding library does not work. "
                      "Missing configuration?"));
    }

    /* set player region code */
    char *psz_region = var_InheritString(p_demux, "bluray-region");
    unsigned int region = psz_region ? (psz_region[0] - 'A') : REGION_DEFAULT;
    free(psz_region);
    bd_set_player_setting(p_sys->bluray, BLURAY_PLAYER_SETTING_REGION_CODE, 1<<region);

    /* set preferred languages */
    const char *psz_code = DemuxGetLanguageCode( p_demux, "audio-language" );
    bd_set_player_setting_str(p_sys->bluray, BLURAY_PLAYER_SETTING_AUDIO_LANG, psz_code);
    psz_code = DemuxGetLanguageCode( p_demux, "sub-language" );
    bd_set_player_setting_str(p_sys->bluray, BLURAY_PLAYER_SETTING_PG_LANG,    psz_code);
    psz_code = DemuxGetLanguageCode( p_demux, "menu-language" );
    bd_set_player_setting_str(p_sys->bluray, BLURAY_PLAYER_SETTING_MENU_LANG,  psz_code);

    /* Get disc metadata */
    p_sys->p_meta = bd_get_meta(p_sys->bluray);
    if (!p_sys->p_meta)
        msg_Warn(p_demux, "Failed to get meta info.");

    p_sys->i_cover_idx = -1;
    attachThumbnail(p_demux);

    p_sys->i_normal_time = VLC_TICK_INVALID;
    p_sys->b_normal_time_pending = true;

    /* Check BD-J capability */
    if (p_sys->b_menu && disc_info->bdj_detected && !disc_info->bdj_handled) {
        msg_Err(p_demux, "BD-J menus not supported. Playing without menus. "
                "BD-J support: %d, JVM found: %d, JVM usable: %d",
                disc_info->bdj_supported, disc_info->libjvm_detected, disc_info->bdj_handled);
        vlc_dialog_display_error(p_demux, _("Java required"),
             _("This Blu-ray disc requires Java for menus support.%s\nThe disc will be played without menus."),
             !disc_info->libjvm_detected ? _("Java was not found on your system.") : "");
        p_sys->b_menu = false;
    }

    /* Get titles and chapters */
    const vlc_tick_t scanned = vlc_tick_now();
    blurayInitTitles(p_demux, disc_info->num_hdmv_titles + disc_info->num_bdj_titles + 1/*Top Menu*/ + 1/*First Play*/);

    const vlc_tick_t indexed = vlc_tick_now();
    msg_Dbg(p_demux, "Blu-ray settings/metadata: %" PRId64 " ms, title index: %" PRId64 " ms",
            MS_FROM_VLC_TICK(scanned - opened), MS_FROM_VLC_TICK(indexed - scanned));

    /*
     * Initialize the event queue, so we can receive events in blurayDemux(Menu).
     */
    bd_get_event(p_sys->bluray, NULL);

    /* Registering overlay event handler */
    bd_register_overlay_proc(p_sys->bluray, p_demux, blurayOverlayProc);

    if (p_sys->b_menu) {

        /* Register ARGB overlay handler for BD-J */
        if (disc_info->num_bdj_titles)
            bd_register_argb_overlay_proc(p_sys->bluray, p_demux, blurayArgbOverlayProc, NULL);

        /* libbluray will start playback from "First-Title" title */
        if (bd_play(p_sys->bluray) == 0)
            BLURAY_ERROR(_("Failed to start bluray playback. Please try without menu support."));

    } else {
        /* set start title number */
        if (bluraySetTitle(p_demux, p_sys->i_main_title) != VLC_SUCCESS) {
            msg_Err(p_demux, "Could not set the title %d", p_sys->i_main_title);
            goto error;
        }
    }

    // At this point the playlist index is available, even before the
    // first read. Leave menu, unknown, and UHD disc buffers untouched.
    const BLURAY_TITLE_INFO *opening_info = p_sys->opening_title;
    if (opening_info && opening_info->clip_count && opening_info->clips[0].video_stream_count) {
        const unsigned format = opening_info->clips[0].video_streams[0].format;
        if (format == BLURAY_VIDEO_FORMAT_720P || format == BLURAY_VIDEO_FORMAT_1080I ||
            format == BLURAY_VIDEO_FORMAT_1080P)
            p_sys->hd_cache_ms = var_InheritInteger(p_demux, "bluray-hd-caching");
    }

    p_sys->p_tf_out = timestamps_filter_es_out_New(p_demux->out);
    if(unlikely(!p_sys->p_tf_out))
        goto error;

    p_sys->p_out = esOutNew(VLC_OBJECT(p_demux), p_sys->p_tf_out, p_demux);
    if (unlikely(p_sys->p_out == NULL))
        goto error;

    p_sys->p_parser = vlc_demux_chained_New(VLC_OBJECT(p_demux), "ts", p_sys->p_out);
    if (!p_sys->p_parser) {
        msg_Err(p_demux, "Failed to create TS demuxer");
        goto error;
    }

    p_demux->pf_control = blurayControl;
    p_demux->pf_demux   = blurayDemux;
    episodeStart(p_demux);
    const vlc_tick_t ready = vlc_tick_now();
    msg_Dbg(p_demux, "Blu-ray navigation/parser init: %" PRId64 " ms, total open: %" PRId64 " ms",
            MS_FROM_VLC_TICK(ready - indexed), MS_FROM_VLC_TICK(ready - p_sys->open_started));

    return VLC_SUCCESS;

error:
    if (error_msg) {
        msg_Err(p_demux, "%s", error_msg);
        vlc_dialog_display_error(p_demux, error_title, "%s", error_msg);
    }
    blurayClose(object);

    if (p_demux->s != NULL) {
        /* restore stream position */
        if (vlc_stream_Seek(p_demux->s, i_init_pos) != VLC_SUCCESS) {
            msg_Err(p_demux, "Failed to seek back to stream start");
            return VLC_ETIMEOUT;
        }
    }

    return VLC_EGENERIC;
#undef BLURAY_ERROR
}


/*****************************************************************************
 * blurayClose: module destroy function
 *****************************************************************************/
static void blurayClose(vlc_object_t *object)
{
    demux_t *p_demux = (demux_t*)object;
    demux_sys_t *p_sys = p_demux->p_sys;

    const vlc_tick_t closing = vlc_tick_now();
    episodeStop(p_sys);
    discardOpeningTitle(p_sys);
    setTitleInfo(p_sys, NULL);

    /*
     * Close libbluray first.
     * This will close all the overlays before we release p_vout
     * bd_close(NULL) can crash
     */
    if (p_sys->bluray) {
        const vlc_tick_t started = vlc_tick_now();
        bd_close(p_sys->bluray);
        msg_Dbg(p_demux, "Blu-ray cleanup before bd_close: %" PRId64
                " ms, bd_close: %" PRId64 " ms",
                MS_FROM_VLC_TICK(started - closing),
                MS_FROM_VLC_TICK(vlc_tick_now() - started));
    }

    vlc_mutex_lock(&p_sys->bdj.lock);
    for(int i = 0; i < MAX_OVERLAY; i++)
        blurayCloseOverlay(p_demux, i);
    vlc_mutex_unlock(&p_sys->bdj.lock);

    if (p_sys->p_parser)
        vlc_demux_chained_Delete(p_sys->p_parser);

    if (p_sys->p_out != NULL)
        es_out_Delete(p_sys->p_out);
    if(p_sys->p_tf_out)
        timestamps_filter_es_out_Delete(p_sys->p_tf_out);

    /* Titles */
    for (unsigned int i = 0; i < p_sys->i_title; i++)
        vlc_input_title_Delete(p_sys->pp_title[i]);
    TAB_CLEAN(p_sys->i_title, p_sys->pp_title);

    for (int i = 0; i < p_sys->i_attachments; i++)
      vlc_input_attachment_Release(p_sys->attachments[i]);
    TAB_CLEAN(p_sys->i_attachments, p_sys->attachments);

    ARRAY_RESET(p_sys->events_delayed);

#ifdef BLURAY_CAN_MOUNT
    if (p_sys->psz_mounted_device)
    {
        /* leave the drive as it was found, so that its eject button works */
        if (!blurayRunUdisks(p_demux, p_sys->psz_mounted_device, false))
            msg_Dbg(p_demux, "the disc stays mounted");
        free(p_sys->psz_mounted_device);
    }
#endif
    free(p_sys->psz_bd_path);
    msg_Dbg(p_demux, "Blu-ray demux cleanup total: %" PRId64 " ms",
            MS_FROM_VLC_TICK(vlc_tick_now() - closing));
}

/*****************************************************************************
 * Elementary streams handling
 *****************************************************************************/
static uint8_t blurayGetStreamsUnlocked(demux_sys_t *p_sys,
                                        int i_stream_type,
                                        BLURAY_STREAM_INFO **pp_streams)
{
    if(!p_sys->p_clip_info)
        return 0;

    switch(i_stream_type)
    {
        case BD_EVENT_AUDIO_STREAM:
            *pp_streams = p_sys->p_clip_info->audio_streams;
            return p_sys->p_clip_info->audio_stream_count;
        case BD_EVENT_SECONDARY_AUDIO_STREAM:
            *pp_streams = p_sys->p_clip_info->sec_audio_streams;
            return p_sys->p_clip_info->sec_audio_stream_count;
        case BD_EVENT_PG_TEXTST_STREAM:
            *pp_streams = p_sys->p_clip_info->pg_streams;
            return p_sys->p_clip_info->pg_stream_count;
        default:
            return 0;
    }
}

static BLURAY_STREAM_INFO * blurayGetStreamInfoUnlocked(demux_sys_t *p_sys,
                                                        int i_stream_type,
                                                        uint8_t i_stream_idx)
{
    BLURAY_STREAM_INFO *p_streams = NULL;
    uint8_t i_streams_count = blurayGetStreamsUnlocked(p_sys, i_stream_type, &p_streams);
    if(i_stream_idx < i_streams_count)
        return &p_streams[i_stream_idx];
    else
        return NULL;
}

static BLURAY_STREAM_INFO * blurayGetStreamInfoByPIDUnlocked(demux_sys_t *p_sys,
                                                             int i_pid)
{
    for(int i_type=BD_EVENT_AUDIO_STREAM; i_type<=BD_EVENT_SECONDARY_VIDEO_STREAM; i_type++)
    {
        BLURAY_STREAM_INFO *p_streams;
        uint8_t i_streams_count = blurayGetStreamsUnlocked(p_sys, i_type, &p_streams);
        for(uint8_t i=0; i<i_streams_count; i++)
        {
            if(p_streams[i].pid == i_pid)
                return &p_streams[i];
        }
    }
    return NULL;
}

/* What the disc says about an audio stream, for the track's name. */
static const char *blurayAudioCodingName(uint8_t i_coding_type)
{
    switch(i_coding_type)
    {
        case BLURAY_STREAM_TYPE_AUDIO_MPEG1:
        case BLURAY_STREAM_TYPE_AUDIO_MPEG2:             return "MPEG Audio";
        case BLURAY_STREAM_TYPE_AUDIO_LPCM:              return "PCM";
        case BLURAY_STREAM_TYPE_AUDIO_AC3:               return "Dolby Digital";
        case BLURAY_STREAM_TYPE_AUDIO_DTS:               return "DTS";
        case BLURAY_STREAM_TYPE_AUDIO_TRUHD:             return "Dolby TrueHD";
        case BLURAY_STREAM_TYPE_AUDIO_AC3PLUS:
        case BLURAY_STREAM_TYPE_AUDIO_AC3PLUS_SECONDARY: return "Dolby Digital Plus";
        case BLURAY_STREAM_TYPE_AUDIO_DTSHD:             return "DTS-HD High Resolution";
        case BLURAY_STREAM_TYPE_AUDIO_DTSHD_MASTER:      return "DTS-HD Master Audio";
        case BLURAY_STREAM_TYPE_AUDIO_DTSHD_SECONDARY:   return "DTS Express";
        default:                                         return NULL;
    }
}

static const char *blurayAudioFormatName(uint8_t i_format)
{
    switch(i_format)
    {
        case BLURAY_AUDIO_FORMAT_MONO:       return "mono";
        case BLURAY_AUDIO_FORMAT_STEREO:     return "stereo";
        case BLURAY_AUDIO_FORMAT_MULTI_CHAN:
        case BLURAY_AUDIO_FORMAT_COMBO:      return "surround";
        default:                             return NULL;
    }
}

/* The playlist can describe both the core and an extension. A COMBO
 * rate or layout is not a single stream property. Leave it to the decoder. */
static void blurayFillAudioFormat(audio_format_t *audio, const BLURAY_STREAM_INFO *stream)
{
    if (!audio->i_rate) {
        switch (stream->rate) {
        case BLURAY_AUDIO_RATE_48:  audio->i_rate = 48000; break;
        case BLURAY_AUDIO_RATE_96:  audio->i_rate = 96000; break;
        case BLURAY_AUDIO_RATE_192: audio->i_rate = 192000; break;
        }
    }
    if (!audio->i_channels) {
        if (stream->format == BLURAY_AUDIO_FORMAT_MONO)
            audio->i_channels = 1;
        else if (stream->format == BLURAY_AUDIO_FORMAT_STEREO)
            audio->i_channels = 2;
    }
}

static void blurayFillStreamInfo(demux_sys_t *p_sys, es_format_t *p_fmt)
{
    vlc_mutex_lock(&p_sys->pl_info_lock);

    BLURAY_STREAM_INFO *p_stream = blurayGetStreamInfoByPIDUnlocked(p_sys, p_fmt->i_id);
    if (!p_stream && p_sys->p_clip_info &&
        (!p_fmt->psz_language || !*p_fmt->psz_language || !strcasecmp(p_fmt->psz_language, "und")))
        p_stream = bdTrackLookup(&p_sys->track_hints, p_sys->p_clip_info->clip_id,
                                 p_fmt->i_id, p_fmt->i_cat == AUDIO_ES);
    if(p_stream)
    {
        /* Do not erase an existing TS language with an empty or
         * undetermined playlist entry. The field is three bytes long. */
        char lang[4];
        memcpy(lang, p_stream->lang, 3);
        lang[3] = '\0';
        if (strspn(lang, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") == 3 &&
            strcasecmp(lang, "und")) {
            char *copy = strdup(lang);
            if (copy) {
                free(p_fmt->psz_language);
                p_fmt->psz_language = copy;
            }
        }

        if (p_fmt->i_cat == AUDIO_ES)
            blurayFillAudioFormat(&p_fmt->audio, p_stream);

        /* The disc names the format of every audio stream; the decoder only
         * knows the one that plays. */
        const char *psz_coding = p_fmt->i_cat == AUDIO_ES
                               ? blurayAudioCodingName(p_stream->coding_type) : NULL;
        if(psz_coding && !p_fmt->psz_description)
        {
            const char *psz_format = blurayAudioFormatName(p_stream->format);
            if(!psz_format || asprintf(&p_fmt->psz_description, "%s, %s", psz_coding, psz_format) < 0)
                p_fmt->psz_description = strdup(psz_coding);
        }
    }

    vlc_mutex_unlock(&p_sys->pl_info_lock);
}

static int blurayGetStreamPID(demux_sys_t *p_sys, int i_stream_type, uint8_t i_stream_idx)
{
    vlc_mutex_lock(&p_sys->pl_info_lock);

    BLURAY_STREAM_INFO *p_stream = blurayGetStreamInfoUnlocked(p_sys,
                                                               i_stream_type,
                                                               i_stream_idx);
    int i_pid = p_stream ? p_stream->pid : -1;

    vlc_mutex_unlock(&p_sys->pl_info_lock);

    return i_pid;
}

/*****************************************************************************
 * bluray fake es_out
 *****************************************************************************/
typedef struct
{
    es_out_t *p_dst_out;
    vlc_object_t *p_obj;
    vlc_array_t es; /* es_pair_t */
    bool b_entered_recycling;
    bool b_restart_decoders_on_reuse;
    void *priv;
    bool b_discontinuity;
    bool b_disable_output;
    bool b_lowdelay;
    vlc_mutex_t lock;
    struct
    {
        int i_audio_pid; /* Selected audio stream. -1 if default */
        int i_spu_pid;   /* Selected spu stream. -1 if default */
    } selected;
    struct
    {
        es_out_id_t *p_video_es;
        size_t channels[MAX_OVERLAY];
    } overlay;
    es_out_t es_out;
} bluray_esout_priv_t;

enum
{
    BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID = ES_OUT_PRIVATE_START,
    BLURAY_ES_OUT_CONTROL_UNSET_ES_BY_PID,
    BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY,
    BLURAY_ES_OUT_CONTROL_ENABLE_OUTPUT,
    BLURAY_ES_OUT_CONTROL_DISABLE_OUTPUT,
    BLURAY_ES_OUT_CONTROL_ENABLE_LOW_DELAY,
    BLURAY_ES_OUT_CONTROL_DISABLE_LOW_DELAY,
    BLURAY_ES_OUT_CONTROL_CREATE_OVERLAY,
    BLURAY_ES_OUT_CONTROL_DELETE_OVERLAY,
    BLURAY_ES_OUT_CONTROL_RANDOM_ACCESS,
};

static es_out_id_t *bluray_esOutAddUnlocked(bluray_esout_priv_t *esout_priv,
                                            const es_format_t *p_fmt)
{
    demux_t *p_demux = esout_priv->priv;
    demux_sys_t *p_sys = p_demux->p_sys;
    es_format_t fmt;
    bool b_select = false;

    es_format_Copy(&fmt, p_fmt);

    switch (fmt.i_cat) {
    case VIDEO_ES:
        if(esout_priv->b_lowdelay)
        {
            fmt.video.i_frame_rate = 1; fmt.video.i_frame_rate_base = 1;
            fmt.b_packetized = true;
        }
        fmt.i_priority = ES_PRIORITY_NOT_SELECTABLE;
        b_select = (p_fmt->i_id == 0x1011);
        /* On UHD discs this stream holds the Dolby Vision additions to the
         * main video. It is not a second film. */
        if(p_fmt->i_id == 0x1015 && !fmt.psz_description)
            fmt.psz_description = strdup("Dolby Vision enhancement layer");
        break;
    case AUDIO_ES:
        if (esout_priv->selected.i_audio_pid != -1) {
            if (esout_priv->selected.i_audio_pid == p_fmt->i_id)
                b_select = true;
            fmt.i_priority = ES_PRIORITY_NOT_SELECTABLE;
        }
        blurayFillStreamInfo(p_sys, &fmt);
        break ;
    case SPU_ES:
        if (esout_priv->selected.i_spu_pid != -1) {
            if (esout_priv->selected.i_spu_pid == p_fmt->i_id)
                b_select = p_sys->b_spu_enable;
            fmt.i_priority = ES_PRIORITY_NOT_SELECTABLE;
        }
        blurayFillStreamInfo(p_sys, &fmt);
        break ;
    default:
        ;
    }

    es_out_id_t *p_es = NULL;
    if (p_fmt->i_id >= 0) {
        /* Ensure we are not overriding anything */
        es_pair_t *p_pair = getEsPairByPID(&esout_priv->es, p_fmt->i_id);
        if (p_pair == NULL)
        {
            msg_Info(p_demux, "Adding ES %d select %d", p_fmt->i_id, b_select);
            p_es = es_out_Add(esout_priv->p_dst_out, &fmt);
            es_pair_Add(&esout_priv->es, &fmt, p_es);
        }
        else
        {
            msg_Info(p_demux, "Reusing ES %d", p_fmt->i_id);
            p_pair->b_recyling = false;
            p_es = p_pair->p_es;
            /* The TS parser rediscovers the same PIDs after a seek. The
             * core retains selection on reused ES IDs, including automatic
             * choices that differ from the disc's cached default. Replaying
             * that default here would override the active track. New disc
             * selections are applied by BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID. */
            if (fmt.i_cat == AUDIO_ES && fmt.i_codec == p_pair->fmt.i_codec &&
                !strcmp(fmt.psz_language ? fmt.psz_language : "",
                        p_pair->fmt.psz_language ? p_pair->fmt.psz_language : ""))
                b_select = false;
            if(!es_format_IsSimilar(&fmt, &p_pair->fmt) ||
               p_fmt->b_packetized != p_pair->fmt.b_packetized ||
               strcmp(fmt.psz_language ? fmt.psz_language : "",
                      p_pair->fmt.psz_language ? p_pair->fmt.psz_language : "") ||
               strcmp(fmt.psz_description ? fmt.psz_description : "",
                      p_pair->fmt.psz_description ? p_pair->fmt.psz_description : "") ||
               esout_priv->b_restart_decoders_on_reuse)
                es_out_Control(esout_priv->p_dst_out, ES_OUT_SET_ES_FMT, p_pair->p_es, &fmt);
            es_format_Clean(&p_pair->fmt);
            es_format_Copy(&p_pair->fmt, &fmt);
        }
        if (b_select)
            es_out_Control(esout_priv->p_dst_out, ES_OUT_SET_ES, p_es);
    }

    if (p_es && fmt.i_cat == VIDEO_ES && b_select)
    {
        es_out_Control(esout_priv->p_dst_out, ES_OUT_VOUT_SET_MOUSE_EVENT, p_es,
                       onMouseEvent, p_demux);
        esout_priv->overlay.p_video_es = p_es;
    }

    es_format_Clean(&fmt);

    return p_es;
}

static es_out_id_t *bluray_esOutAdd(es_out_t *p_out, input_source_t *in, const es_format_t *p_fmt)
{
    VLC_UNUSED(in);
    bluray_esout_priv_t *esout_priv = container_of(p_out, bluray_esout_priv_t, es_out);

    vlc_mutex_lock(&esout_priv->lock);
    es_out_id_t *p_es = bluray_esOutAddUnlocked(esout_priv, p_fmt);
    vlc_mutex_unlock(&esout_priv->lock);

    return p_es;
}

static void bluray_esOutDeleteNonReusedESUnlocked(es_out_t *p_out)
{
    bluray_esout_priv_t *esout_priv = container_of(p_out, bluray_esout_priv_t, es_out);

    if(!esout_priv->b_entered_recycling)
        return;
    esout_priv->b_entered_recycling = false;
    esout_priv->b_restart_decoders_on_reuse = true;

    es_pair_t *p_pair;
    while((p_pair = getUnusedEsPair(&esout_priv->es)))
    {
        msg_Info(esout_priv->p_obj, "Trashing unused ES %d", p_pair->fmt.i_id);

        if(esout_priv->overlay.p_video_es == p_pair->p_es)
            esout_priv->overlay.p_video_es = NULL;

        es_out_Del(esout_priv->p_dst_out, p_pair->p_es);

        es_pair_Remove(&esout_priv->es, p_pair);
    }
}

static int bluray_esOutSend(es_out_t *p_out, es_out_id_t *p_es, block_t *p_block)
{
    bluray_esout_priv_t *esout_priv = container_of(p_out, bluray_esout_priv_t, es_out);
    vlc_mutex_lock(&esout_priv->lock);

    bluray_esOutDeleteNonReusedESUnlocked(p_out);

    if(esout_priv->b_discontinuity)
        esout_priv->b_discontinuity = false;

    es_pair_t *p_pair = getEsPairByES(&esout_priv->es, p_es);
    if(p_pair && p_pair->i_next_block_flags)
    {
        p_block->i_flags |= p_pair->i_next_block_flags;
        p_pair->i_next_block_flags = 0;
    }
    if(esout_priv->b_disable_output)
    {
        block_Release(p_block);
        p_block = NULL;
    }
    vlc_mutex_unlock(&esout_priv->lock);
    return (p_block) ? es_out_Send(esout_priv->p_dst_out, p_es, p_block) : VLC_SUCCESS;
}

static void bluray_esOutDel(es_out_t *p_out, es_out_id_t *p_es)
{
    bluray_esout_priv_t *esout_priv = container_of(p_out, bluray_esout_priv_t, es_out);
    vlc_mutex_lock(&esout_priv->lock);

    if(esout_priv->b_discontinuity)
        esout_priv->b_discontinuity = false;

    es_pair_t *p_pair = getEsPairByES(&esout_priv->es, p_es);
    if (p_pair)
    {
        p_pair->b_recyling = true;
        esout_priv->b_entered_recycling = true;
    }

    vlc_mutex_unlock(&esout_priv->lock);
}

static int bluray_esOutControl(es_out_t *p_out, input_source_t *in, int i_query, va_list args)
{
    VLC_UNUSED(in);
    bluray_esout_priv_t *esout_priv = container_of(p_out, bluray_esout_priv_t, es_out);
    int i_ret;
    vlc_mutex_lock(&esout_priv->lock);

    if(esout_priv->b_disable_output &&
       i_query < ES_OUT_PRIVATE_START)
    {
        vlc_mutex_unlock(&esout_priv->lock);
        return VLC_EGENERIC;
    }

    if(esout_priv->b_discontinuity)
        esout_priv->b_discontinuity = false;

    switch(i_query)
    {
        case BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID:
        case BLURAY_ES_OUT_CONTROL_UNSET_ES_BY_PID:
        {
            bool b_select = (i_query == BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID);
            const int i_bluray_stream_type = va_arg(args, int);
            const int i_pid = va_arg(args, int);
            switch(i_bluray_stream_type)
            {
                case BD_EVENT_AUDIO_STREAM:
                    esout_priv->selected.i_audio_pid = i_pid;
                    break;
                case BD_EVENT_PG_TEXTST_STREAM:
                    esout_priv->selected.i_spu_pid = i_pid;
                    break;
                default:
                    break;
            }

            es_pair_t *p_pair = getEsPairByPID(&esout_priv->es, i_pid);
            if(unlikely(!p_pair))
            {
                vlc_mutex_unlock(&esout_priv->lock);
                return VLC_EGENERIC;
            }

            i_ret = es_out_Control(esout_priv->p_dst_out,
                                   b_select ? ES_OUT_SET_ES : ES_OUT_UNSET_ES,
                                   p_pair->p_es);
        } break;

        case BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY:
        {
            esout_priv->b_discontinuity = true;
            i_ret = VLC_SUCCESS;
        } break;

        case BLURAY_ES_OUT_CONTROL_RANDOM_ACCESS:
        {
            esout_priv->b_restart_decoders_on_reuse = !va_arg(args, int);
            i_ret = VLC_SUCCESS;
        } break;

        case BLURAY_ES_OUT_CONTROL_ENABLE_OUTPUT:
        case BLURAY_ES_OUT_CONTROL_DISABLE_OUTPUT:
        {
            esout_priv->b_disable_output = (i_query == BLURAY_ES_OUT_CONTROL_DISABLE_OUTPUT);
            i_ret = VLC_SUCCESS;
        } break;

        case BLURAY_ES_OUT_CONTROL_ENABLE_LOW_DELAY:
        case BLURAY_ES_OUT_CONTROL_DISABLE_LOW_DELAY:
        {
            esout_priv->b_lowdelay = (i_query == BLURAY_ES_OUT_CONTROL_ENABLE_LOW_DELAY);
            i_ret = VLC_SUCCESS;
        } break;

        case BLURAY_ES_OUT_CONTROL_CREATE_OVERLAY:
        {
            int i_plane = va_arg(args, int);
            subpicture_t *p_pic = va_arg(args, subpicture_t *);
            if(!esout_priv->overlay.p_video_es)
            {
                es_format_t fmt;
                es_format_Init(&fmt, VIDEO_ES, VLC_CODEC_I420);
                video_format_Setup(&fmt.video, VLC_CODEC_I420,
                                   1920, 1080, 1920, 1080, 1, 1);
                fmt.i_priority = ES_PRIORITY_NOT_SELECTABLE;
                fmt.i_id = 0x1011;
                fmt.i_group = 1;
                fmt.video.i_frame_rate = 1; fmt.video.i_frame_rate_base = 1;
                fmt.b_packetized = true;
                esout_priv->overlay.p_video_es = bluray_esOutAddUnlocked(esout_priv, &fmt);
                if(esout_priv->overlay.p_video_es)
                {
                    bluraySendBackgroundImage(esout_priv->p_obj,
                                              esout_priv->p_dst_out,
                                              esout_priv->overlay.p_video_es,
                                              &fmt.video);
                }
                es_format_Clean(&fmt);
            }

            if(esout_priv->overlay.p_video_es && i_plane < MAX_OVERLAY)
            {
                i_ret = es_out_Control(esout_priv->p_dst_out, ES_OUT_VOUT_ADD_OVERLAY,
                                       esout_priv->overlay.p_video_es, p_pic,
                                       &esout_priv->overlay.channels[i_plane]);
            }
            else
            {
                i_ret = VLC_EGENERIC;
            }
            break;
        }

        case BLURAY_ES_OUT_CONTROL_DELETE_OVERLAY:
        {
            int i_plane = va_arg(args, int);
            if(esout_priv->overlay.p_video_es &&
               i_plane < MAX_OVERLAY &&
               (ssize_t)esout_priv->overlay.channels[i_plane] != VOUT_SPU_CHANNEL_INVALID)
            {
                i_ret = es_out_Control(esout_priv->p_dst_out, ES_OUT_VOUT_DEL_OVERLAY,
                                       esout_priv->overlay.p_video_es,
                                       esout_priv->overlay.channels[i_plane]);
                esout_priv->overlay.channels[i_plane] = VOUT_SPU_CHANNEL_INVALID;
                break;
            }
            if (likely(i_plane < MAX_OVERLAY))
            {
                assert((ssize_t)esout_priv->overlay.channels[i_plane] == VOUT_SPU_CHANNEL_INVALID);
            }
            i_ret = VLC_EGENERIC;
            break;
        }

        case ES_OUT_SET_ES_DEFAULT:
        case ES_OUT_SET_ES:
        case ES_OUT_UNSET_ES:
        case ES_OUT_SET_ES_STATE:
            i_ret = VLC_EGENERIC;
            break;

        case ES_OUT_GET_ES_STATE:
            va_arg(args, es_out_id_t *);
            *va_arg(args, bool *) = true;
            i_ret = VLC_SUCCESS;
            break;

        default:
            i_ret = es_out_vaControl(esout_priv->p_dst_out, i_query, args);
            break;
    }
    vlc_mutex_unlock(&esout_priv->lock);
    return i_ret;
}

static void bluray_esOutDestroy(es_out_t *p_out)
{
    bluray_esout_priv_t *esout_priv = container_of(p_out, bluray_esout_priv_t, es_out);

    for (size_t i = 0; i < vlc_array_count(&esout_priv->es); ++i)
        es_pair_Delete(vlc_array_item_at_index(&esout_priv->es, i));
    vlc_array_clear(&esout_priv->es);
    free(esout_priv);
}

static const struct es_out_callbacks bluray_esOutCallbacks = {
    .add = bluray_esOutAdd,
    .send = bluray_esOutSend,
    .del = bluray_esOutDel,
    .control = bluray_esOutControl,
    .destroy = bluray_esOutDestroy,
};

static es_out_t *esOutNew(vlc_object_t *p_obj, es_out_t *p_dst_out, void *priv)
{
    bluray_esout_priv_t *esout_priv = malloc(sizeof(*esout_priv));
    if (unlikely(esout_priv == NULL))
        return NULL;

    vlc_array_init(&esout_priv->es);
    esout_priv->p_dst_out = p_dst_out;
    esout_priv->p_obj = p_obj;
    esout_priv->priv = priv;
    esout_priv->es_out.cbs = &bluray_esOutCallbacks;
    esout_priv->b_discontinuity = false;
    esout_priv->b_disable_output = false;
    esout_priv->b_entered_recycling = false;
    esout_priv->b_restart_decoders_on_reuse = true;
    esout_priv->b_lowdelay = false;
    esout_priv->selected.i_audio_pid = -1;
    esout_priv->selected.i_spu_pid = -1;
    esout_priv->overlay.p_video_es = NULL;
    for(size_t i=0; i<MAX_OVERLAY; i++)
        esout_priv->overlay.channels[i] = VOUT_SPU_CHANNEL_INVALID;
    vlc_mutex_init(&esout_priv->lock);
    return &esout_priv->es_out;
}

/*****************************************************************************
 * subpicture_updater_t functions:
 *****************************************************************************/

static void subpictureUpdaterUpdate(subpicture_t *p_subpic,
                                    const struct vlc_spu_updater_configuration *cfg)
{
    VLC_UNUSED(cfg);

    bluray_spu_updater_sys_t *p_upd_sys = p_subpic->updater.sys;

    vlc_mutex_lock(&p_upd_sys->lock);
    bluray_overlay_t *p_overlay = p_upd_sys->p_overlay;

    if (p_overlay == NULL) {
        vlc_mutex_unlock(&p_upd_sys->lock);
        return;
    }

    vlc_mutex_lock(&p_overlay->lock);

    if (p_overlay->status != Outdated)
    {
        vlc_mutex_unlock(&p_overlay->lock);
        vlc_mutex_unlock(&p_upd_sys->lock);
        return;
    }

    vlc_spu_regions_Clear( &p_subpic->regions );

    /*
     * When this function is called, all p_subpic regions are gone.
     * We need to duplicate our regions (stored internally) to this subpic.
     */
    const subpicture_region_t *p_src;
    subpicture_region_t *p_dst;
    vlc_spu_regions_foreach_const(p_src, &p_overlay->regions) {
        if (p_overlay->suspended)
            break;
        p_dst = subpicture_region_ForPicture(p_src->p_picture);
        if (p_dst == NULL)
            break;

        p_dst->b_absolute = true; p_dst->b_in_window = false;
        p_dst->i_x      = p_src->i_x;
        p_dst->i_y      = p_src->i_y;
        // fields not modified on the source
        p_dst->i_align  = p_src->i_align;
        p_dst->i_alpha  = p_src->i_alpha;

        vlc_spu_regions_push(&p_subpic->regions, p_dst);
    }
    p_overlay->status = Displayed;

    vlc_mutex_unlock(&p_overlay->lock);
    vlc_mutex_unlock(&p_upd_sys->lock);
}

static void subpictureUpdaterDestroy(subpicture_t *p_subpic)
{
    bluray_spu_updater_sys_t *p_upd_sys = p_subpic->updater.sys;

    vlc_mutex_lock(&p_upd_sys->lock);
    bluray_overlay_t *p_overlay = p_upd_sys->p_overlay;

    if (p_overlay == NULL)
        goto end;

    vlc_mutex_lock(&p_overlay->lock);
    /* vout is closed (seek, new clip, ?). Overlay must be redrawn. */
    p_overlay->status = ToDisplay;
    p_overlay->b_on_vout = false;
    vlc_mutex_unlock(&p_overlay->lock);

end:
    vlc_mutex_unlock(&p_upd_sys->lock);
    unref_subpicture_updater(p_upd_sys);
}

static subpicture_t *bluraySubpictureCreate(bluray_overlay_t *p_ov)
{
    bluray_spu_updater_sys_t *p_upd_sys = malloc(sizeof(*p_upd_sys));
    if (unlikely(p_upd_sys == NULL)) {
        return NULL;
    }

    p_upd_sys->p_overlay = p_ov;

    static const struct vlc_spu_updater_ops spu_ops =
    {
        .update   = subpictureUpdaterUpdate,
        .destroy  = subpictureUpdaterDestroy,
    };

    subpicture_updater_t updater = {
        .sys = p_upd_sys,
        .ops = &spu_ops,
    };

    subpicture_t *p_pic = subpicture_New(&updater);
    if (p_pic == NULL) {
        free(p_upd_sys);
        return NULL;
    }

    p_pic->i_original_picture_width = p_ov->width;
    p_pic->i_original_picture_height = p_ov->height;

    vlc_mutex_init(&p_upd_sys->lock);
    p_upd_sys->ref_cnt = 2;

    p_ov->p_updater = p_upd_sys;

    return p_pic;
}

/*****************************************************************************
 * User input events:
 *****************************************************************************/
static void onMouseEvent(const vlc_mouse_t *newmouse, void *user_data)
{
    demux_t     *p_demux = user_data;
    demux_sys_t *p_sys   = p_demux->p_sys;

    if (!newmouse) {
        vlc_mouse_Init(&p_sys->oldmouse);
        return;
    }

    /* The vout reports video pixels. BD-J hit tests use plane pixels.
     * Select again on press, even after a stationary menu transition. */
    bool pressed = vlc_mouse_HasPressed(&p_sys->oldmouse, newmouse, MOUSE_BUTTON_LEFT);
    if (pressed || vlc_mouse_HasMoved(&p_sys->oldmouse, newmouse)) {
        int x = newmouse->i_x, y = newmouse->i_y;
        if (atomic_load(&p_sys->uhd_video) && atomic_load(&p_sys->hd_java_plane)) {
            x /= 2;
            y /= 2;
        }
        bd_mouse_select(p_sys->bluray, -1, x, y);
    }

    if (pressed)
        bd_user_input(p_sys->bluray, -1, BD_VK_MOUSE_ACTIVATE);
    p_sys->oldmouse = *newmouse;
}

static int sendKeyEvent(demux_sys_t *p_sys, unsigned int key)
{
    if (bd_user_input(p_sys->bluray, -1, key) < 0)
        return VLC_EGENERIC;

    return VLC_SUCCESS;
}

/*****************************************************************************
 * libbluray overlay handling:
 *****************************************************************************/

static void blurayCloseOverlay(demux_t *p_demux, int plane)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    bluray_overlay_t *ov = p_sys->bdj.p_overlays[plane];

    if (ov != NULL) {

        /* drop overlay from vout */
        if (ov->p_updater) {
            unref_subpicture_updater(ov->p_updater);
        }

        /* no references to this overlay exist in vo anymore */
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_DELETE_OVERLAY, plane);

        vlc_spu_regions_Clear(&ov->regions);
        free(ov);

        p_sys->bdj.p_overlays[plane] = NULL;
    }
}

/*
 * Mark the overlay as "ToDisplay" status.
 * This will not send the overlay to the vout instantly, as the vout
 * may not be acquired (not acquirable) yet.
 * If is has already been acquired, the overlay has already been sent to it,
 * therefore, we only flag the overlay as "Outdated"
 */
static void blurayActivateOverlay(demux_t *p_demux, int plane)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    bluray_overlay_t *ov = p_sys->bdj.p_overlays[plane];

    if(!ov)
        return;

    /*
     * If the overlay is already displayed, mark the picture as outdated.
     * We must NOT use vout_PutSubpicture if a picture is already displayed.
     */
    vlc_mutex_lock(&ov->lock);
    if (ov->status >= Displayed && ov->b_on_vout) {
        ov->status = Outdated;
        vlc_mutex_unlock(&ov->lock);
        return;
    }

    /*
     * Mark the overlay as available, but don't display it right now.
     * the blurayDemuxMenu will send it to vout, as it may be unavailable when
     * the overlay is computed
     */
    ov->status = ToDisplay;
    vlc_mutex_unlock(&ov->lock);
}

/**
 * Destroy every regions in the subpicture.
 * This is done in two steps:
 * - Wiping our private regions list
 * - Flagging the overlay as outdated, so the changes are replicated from
 *   the subpicture_updater_t::pf_update
 * This doesn't destroy the subpicture, as the overlay may be used again by libbluray.
 */
static void blurayClearOverlay(demux_t *p_demux, int plane)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    bluray_overlay_t *ov = p_sys->bdj.p_overlays[plane];

    if(!ov)
        return;

    vlc_mutex_lock(&ov->lock);

    vlc_spu_regions_Clear(&ov->regions);
    ov->status = Outdated;

    vlc_mutex_unlock(&ov->lock);
}

static void blurayInitOverlay(demux_t *p_demux, int plane, uint16_t width, uint16_t height)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    if(p_sys->bdj.p_overlays[plane])
    {
        /* Should not happen */
        msg_Warn( p_demux, "Trying to init over an existing overlay" );
        blurayClearOverlay( p_demux, plane );
        blurayCloseOverlay( p_demux, plane );
    }

    bluray_overlay_t *ov = calloc(1, sizeof(*ov));
    if (unlikely(ov == NULL))
        return;

    ov->width = width;
    ov->height = height;
    ov->b_on_vout = false;
    vlc_spu_regions_init(&ov->regions);

    vlc_mutex_init(&ov->lock);

    p_sys->bdj.p_overlays[plane] = ov;
}

/*
 * This will draw to the overlay by adding a region to our region list
 * This will have to be copied to the subpicture used to render the overlay.
 */
static void blurayDrawOverlay(demux_t *p_demux, const BD_OVERLAY* const eventov)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    bluray_overlay_t *ov = p_sys->bdj.p_overlays[eventov->plane];
    if(!ov)
        return;

    /*
     * Compute a subpicture_region_t.
     * It will be copied and sent to the vout later.
     */
    vlc_mutex_lock(&ov->lock);

    /* Find a region to update */
    subpicture_region_t *p_reg = NULL;
    subpicture_region_t *found;
    vlc_spu_regions_foreach(found, &ov->regions) {
        if (found->i_x == eventov->x &&
            found->i_y == eventov->y &&
            found->p_picture->format.i_width == eventov->w &&
            found->p_picture->format.i_height == eventov->h &&
            found->p_picture->format.i_chroma == VLC_CODEC_YUVP)
        {
            p_reg = found;
            break;
        }
    }

    if (!eventov->img) {
        if (p_reg) {
            /* drop region */
            vlc_spu_regions_remove(&ov->regions, p_reg);
            subpicture_region_Delete(p_reg);
        }
        vlc_mutex_unlock(&ov->lock);
        return;
    }

    /* If there is no region to update, create a new one. */
    if (!p_reg) {
        video_format_t fmt;
        video_format_Init(&fmt, 0);
        video_format_Setup(&fmt, VLC_CODEC_YUVP, eventov->w, eventov->h, eventov->w, eventov->h, 1, 1);

        p_reg = subpicture_region_New(&fmt);
        if (p_reg) {
            p_reg->i_x = eventov->x;
            p_reg->i_y = eventov->y;
            /* Append it to our list. */
            vlc_spu_regions_push(&ov->regions, p_reg);
        }
        else
        {
            vlc_mutex_unlock(&ov->lock);
            return;
        }
    }

    /* Now we can update the region, regardless it's an update or an insert */
    const BD_PG_RLE_ELEM *img = eventov->img;
    for (int y = 0; y < eventov->h; y++)
        for (int x = 0; x < eventov->w;) {
            plane_t *p = &p_reg->p_picture->p[0];
            memset(&p->p_pixels[y * p->i_pitch + x], img->color, img->len);
            x += img->len;
            img++;
        }

    if (eventov->palette) {
        p_reg->p_picture->format.p_palette->i_entries = 256;
        for (int i = 0; i < 256; ++i) {
            p_reg->p_picture->format.p_palette->palette[i][0] = eventov->palette[i].Y;
            p_reg->p_picture->format.p_palette->palette[i][1] = eventov->palette[i].Cb;
            p_reg->p_picture->format.p_palette->palette[i][2] = eventov->palette[i].Cr;
            p_reg->p_picture->format.p_palette->palette[i][3] = eventov->palette[i].T;
        }
    }

    vlc_mutex_unlock(&ov->lock);
    /*
     * /!\ The region is now stored in our internal list, but not in the subpicture /!\
     */
}

static void blurayOverlayProc(void *ptr, const BD_OVERLAY *const overlay)
{
    demux_t *p_demux = (demux_t*)ptr;
    demux_sys_t *p_sys = p_demux->p_sys;

    vlc_mutex_lock(&p_sys->bdj.lock);

    if (!overlay) {
        msg_Info(p_demux, "Closing overlays.");
        for (int i = 0; i < MAX_OVERLAY; i++)
            blurayCloseOverlay(p_demux, i);
        vlc_mutex_unlock(&p_sys->bdj.lock);
        return;
    }

    if (!overlay || overlay->plane >= MAX_OVERLAY) {
        vlc_mutex_unlock(&p_sys->bdj.lock);
        return;
    }

    switch (overlay->cmd) {
    case BD_OVERLAY_INIT:
        msg_Info(p_demux, "Initializing overlay");
        blurayInitOverlay(p_demux, overlay->plane, overlay->w, overlay->h);
        break;
    case BD_OVERLAY_CLOSE:
        blurayClearOverlay(p_demux, overlay->plane);
        blurayCloseOverlay(p_demux, overlay->plane);
        break;
    case BD_OVERLAY_CLEAR:
        blurayClearOverlay(p_demux, overlay->plane);
        break;
    case BD_OVERLAY_FLUSH:
        blurayActivateOverlay(p_demux, overlay->plane);
        break;
    case BD_OVERLAY_DRAW:
    case BD_OVERLAY_WIPE:
        blurayDrawOverlay(p_demux, overlay);
        break;
    default:
        msg_Warn(p_demux, "Unknown BD overlay command: %u", overlay->cmd);
        break;
    }

    vlc_mutex_unlock(&p_sys->bdj.lock);
}

/*
 * ARGB overlay (BD-J)
 */
static void blurayInitArgbOverlay(demux_t *p_demux, int plane, uint16_t width, uint16_t height)
{
    blurayInitOverlay(p_demux, plane, width, height);
}

static void blurayDrawArgbOverlay(demux_t *p_demux, const BD_ARGB_OVERLAY* const eventov)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    bluray_overlay_t *ov = p_sys->bdj.p_overlays[eventov->plane];
    if (!ov || !eventov->argb || !eventov->w || !eventov->h ||
        eventov->stride < eventov->w ||
        eventov->x + eventov->w > ov->width ||
        eventov->y + eventov->h > ov->height)
        return;
    vlc_mutex_lock(&ov->lock);

    /* ARGB in word order -> byte order */
#ifdef WORDS_BIGENDIAN
    const vlc_fourcc_t rgbchroma = VLC_CODEC_ARGB;
#else
    const vlc_fourcc_t rgbchroma = VLC_CODEC_BGRA;
#endif
    subpicture_region_t *p_reg = vlc_spu_regions_first_or_null(&ov->regions);
    if (!p_reg)
    {
        video_format_t fmt;
        video_format_Init(&fmt, 0);
        video_format_Setup(&fmt,
                           rgbchroma,
                           ov->width, ov->height,
                           ov->width, ov->height, 1, 1);
        p_reg = subpicture_region_New(&fmt);
        if (unlikely(p_reg == NULL)) {
            vlc_mutex_unlock(&ov->lock);
            return;
        }
        /* Java may start with a dirty rectangle. Keep untouched pixels
         * transparent for both composition and parent-panel detection. */
        if (eventov->w != ov->width || eventov->h != ov->height) {
            plane_t *plane = &p_reg->p_picture->p[0];
            memset(plane->p_pixels, 0, (size_t)plane->i_pitch * plane->i_lines);
        }
        p_reg->i_x = 0;
        p_reg->i_y = 0;
        vlc_spu_regions_push(&ov->regions, p_reg);
    }

    /* Find a region to update */
    if (p_reg->p_picture->format.i_chroma != rgbchroma) {
        vlc_mutex_unlock(&ov->lock);
        return;
    }

    /* Now we can update the region */
    const uint32_t *src0 = eventov->argb;
    uint8_t        *dst0 = p_reg->p_picture->p[0].p_pixels +
                           p_reg->p_picture->p[0].i_pitch * eventov->y +
                           eventov->x * 4;

    /* Only whole, tightly packed rows can be copied in one operation. */
    if (eventov->w == eventov->stride && eventov->x == 0 &&
        eventov->stride == p_reg->p_picture->p[0].i_pitch / 4)
    {
        memcpy(dst0, src0, (size_t)eventov->stride * eventov->h * 4);
    }
    else
    {
        for(uint16_t h = 0; h < eventov->h; h++)
        {
            memcpy(dst0, src0, eventov->w * 4);
            src0 += eventov->stride;
            dst0 += p_reg->p_picture->p[0].i_pitch;
        }
    }

    vlc_mutex_unlock(&ov->lock);
    /*
     * /!\ The region is now stored in our internal list, but not in the subpicture /!\
     */
}

/* BD-J may leave its plane open for an entire feature. Check the
 * composed surface on flush, including unchanged parts of dirty draws.
 * Only plane 1 carries the interactive graphics. */
static bool javaMenuVisible(bluray_overlay_t *ov)
{
    if (!ov)
        return false;
    bool visible = false;
    vlc_mutex_lock(&ov->lock);
    subpicture_region_t *reg = vlc_spu_regions_first_or_null(&ov->regions);
    if (reg) {
        const plane_t *plane = &reg->p_picture->p[0];
        const unsigned offset = reg->p_picture->format.i_chroma == VLC_CODEC_BGRA ? 3 : 0;
        visible = blurayHasGraphics(plane->p_pixels + offset, plane->i_pitch,
                                    ov->width, ov->height);
    }
    vlc_mutex_unlock(&ov->lock);
    return visible;
}

static void blurayArgbOverlayProc(void *ptr, const BD_ARGB_OVERLAY *const overlay)
{
    demux_t *p_demux = (demux_t*)ptr;
    demux_sys_t *p_sys = p_demux->p_sys;

    if (!overlay || overlay->plane >= MAX_OVERLAY)
        return;

    /* Serialize plane lifetime with draw and flush callbacks from Java. */
    vlc_mutex_lock(&p_sys->bdj.lock);
    switch (overlay->cmd) {
    case BD_ARGB_OVERLAY_INIT:
        if (overlay->plane == 1) {
            atomic_store(&p_sys->hd_java_plane, overlay->w == 1920 && overlay->h == 1080);
            atomic_store(&p_sys->java_menu, 0);
        }
        msg_Dbg(p_demux, "BD-J graphics plane %d: %ux%u", overlay->plane,
                overlay->w, overlay->h);
        p_sys->i_argb_flush_logged = 0;
        blurayInitArgbOverlay(p_demux, overlay->plane, overlay->w, overlay->h);
        break;
    case BD_ARGB_OVERLAY_CLOSE:
        if (overlay->plane == 1) {
            atomic_store(&p_sys->hd_java_plane, false);
            atomic_store(&p_sys->java_menu, -1);
        }
        blurayClearOverlay(p_demux, overlay->plane);
        blurayCloseOverlay(p_demux, overlay->plane);
        break;
    case BD_ARGB_OVERLAY_FLUSH:
        if (overlay->plane == 1)
            atomic_store(&p_sys->java_menu, javaMenuVisible(p_sys->bdj.p_overlays[1]));
        if (p_sys->i_argb_flush_logged < 3)
        {
            p_sys->i_argb_flush_logged++;
            msg_Dbg(p_demux, "BD-J graphics plane %d drawn", overlay->plane);
        }
        blurayActivateOverlay(p_demux, overlay->plane);
        break;
    case BD_ARGB_OVERLAY_DRAW:
        blurayDrawArgbOverlay(p_demux, overlay);
        break;
    default:
        msg_Warn(p_demux, "Unknown BD ARGB overlay command: %u", overlay->cmd);
        break;
    }
    vlc_mutex_unlock(&p_sys->bdj.lock);
}

static void bluraySendOverlayToVout(demux_t *p_demux, int plane, bluray_overlay_t *p_ov)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    assert(p_ov != NULL);

    if (p_ov->p_updater) {
        unref_subpicture_updater(p_ov->p_updater);
        p_ov->p_updater = NULL;
    }

    subpicture_t *p_pic = bluraySubpictureCreate(p_ov);
    if (!p_pic) {
        msg_Err(p_demux, "bluraySubpictureCreate() failed");
        return;
    }

    /*
     * After this point, the picture should not be accessed from the demux thread,
     * as it is held by the vout thread.
     * This must be done only once per subpicture, ie. only once between each
     * blurayInitOverlay & blurayCloseOverlay call.
     */
    /* Publish before transfer. The vout can destroy the picture immediately. */
    vlc_mutex_lock(&p_ov->lock);
    p_ov->b_on_vout = true;
    p_ov->status = Outdated;
    vlc_mutex_unlock(&p_ov->lock);
    int ret = es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_CREATE_OVERLAY,
                             plane, p_pic);
    if (ret != VLC_SUCCESS)
    {
        if (!p_sys->b_overlay_refused)
            msg_Warn(p_demux, "the video output did not take the menu graphics");
        p_sys->b_overlay_refused = true;
        unref_subpicture_updater(p_ov->p_updater);
        p_ov->p_updater = NULL;
        vlc_mutex_lock(&p_ov->lock);
        p_ov->b_on_vout = false;
        p_ov->status = ToDisplay;
        vlc_mutex_unlock(&p_ov->lock);
        subpicture_Delete(p_pic);
        return;
    }
    p_sys->b_overlay_refused = false;
    msg_Dbg(p_demux, "menu graphics plane %d sent to the video output", plane);
}

static bool blurayTitleIsRepeating(BLURAY_TITLE_INFO *title_info,
                                   unsigned repeats, unsigned ratio)
{
#if BLURAY_VERSION >= BLURAY_VERSION_CODE(1, 0, 0)
    const BLURAY_CLIP_INFO *prev = NULL;
    unsigned maxrepeats = 0;
    unsigned sequence = 0;
    if(!title_info->chapter_count)
        return false;

    for (unsigned int j = 0; j < title_info->chapter_count; j++)
    {
        unsigned i = title_info->chapters[j].clip_ref;
        if(i < title_info->clip_count)
        {
            if(prev == NULL ||
               /* non repeated does not need start time offset */
               title_info->clips[i].start_time == 0 ||
               /* repeats occurs on same segment */
               memcmp(title_info->clips[i].clip_id, prev->clip_id, 6) ||
               prev->in_time != title_info->clips[i].in_time ||
               prev->pkt_count != title_info->clips[i].pkt_count)
            {
                sequence = 0;
                prev = &title_info->clips[i];
                continue;
            }
            else
            {
                if(maxrepeats < sequence++)
                    maxrepeats = sequence;
            }
        }
    }
    return (maxrepeats > repeats &&
            (100 * maxrepeats / title_info->chapter_count) >= ratio);
#else
    return false;
#endif
}

static void blurayUpdateTitleInfo(input_title_t *t, BLURAY_TITLE_INFO *title_info)
{
    t->i_length = FROM_SCALE_NZ(title_info->duration);

    for (int i = 0; i < t->i_seekpoint; i++)
        vlc_seekpoint_Delete( t->seekpoint[i] );
    TAB_CLEAN(t->i_seekpoint, t->seekpoint);

    /* FIXME: have libbluray expose repeating titles */
    if(blurayTitleIsRepeating(title_info, 50, 90))
        return;

    for (unsigned int j = 0; j < title_info->chapter_count; j++) {
        seekpoint_t *s = vlc_seekpoint_New();
        if (!s) {
            break;
        }
        s->i_time_offset = FROM_SCALE_NZ(title_info->chapters[j].start);
        /* MPLS chapter marks have timestamps but no descriptive names. */
        char time[MSTRTIME_MAX_SIZE];
        vlc_tick_to_str(time, s->i_time_offset);
        if (asprintf(&s->psz_name, _("Chapter %u (%s)"), j + 1, time) < 0)
            s->psz_name = NULL;

        TAB_APPEND(t->i_seekpoint, t->seekpoint, s);
    }
}

/* Menu strings are not ordered by playlist. Accept only reviewed local
 * mappings with an exact disc name, playlist number and running time. */
static void blurayEpisodeNames(demux_sys_t *sys)
{
    const char *disc = sys->p_meta ? sys->p_meta->di_name : NULL;
    if (EMPTY_STR(disc))
        disc = bd_get_disc_info(sys->bluray)->udf_volume_id;
    if (EMPTY_STR(disc))
        return;

    char *dir = config_GetUserDir(VLC_USERDATA_DIR), *path;
    if (!dir)
        return;
    int ret = asprintf(&path, "%s" DIR_SEP "bluray-episodes.tsv", dir);
    free(dir);
    if (ret < 0)
        return;
    FILE *file = vlc_fopen(path, "rb");
    free(path);
    if (!file)
        return;

    char line[1024];
    bool skip = false;
    for (unsigned row = 0; row < 4096 && fgets(line, sizeof(line), file); ++row) {
        bool continuation = skip;
        skip = !strchr(line, '\n') && !feof(file);
        if (skip || continuation)
            continue;
        line[strcspn(line, "\r\n")] = 0;
        char *name = strrchr(line, '\t');
        if (!name || !*++name || strlen(name) > 256 || !IsUTF8(name))
            continue;
        unsigned end = sys->b_menu ? 1 + sys->playlist_count : sys->i_title;
        for (unsigned i = sys->b_menu ? 1 : 0; i < end; ++i) {
            input_title_t *t = sys->pp_title[i];
            const char *id = episodePlaylistId(t->psz_name);
            if (!id)
                continue;
            char key[1024];
            int n = snprintf(key, sizeof(key), "%s\t%.5s.mpls\t%" PRId64 "\t",
                             disc, id,
                             (int64_t)SEC_FROM_VLC_TICK(t->i_length));
            if (n != name - line || memcmp(key, line, n) || !t->psz_name ||
                strstr(t->psz_name, " | "))
                continue;
            char *label;
            if (asprintf(&label, "%s | %s", t->psz_name, name) >= 0) {
                free(t->psz_name);
                t->psz_name = label;
            }
            break;
        }
    }
    fclose(file);
}

/* One BD-J title can play many episodes. Keep authored navigation
 * available and expose distinct playlists including short extras as additional choices. */
static void blurayAddPlaylists(demux_t *demux)
{
    demux_sys_t *sys = demux->p_sys;
    const vlc_tick_t start = vlc_tick_now();
    uint32_t count = bd_get_titles(sys->bluray, TITLES_RELEVANT, 60);
    /* Preserve long-title navigation on discs with many short clips. */
    if (count > ARRAY_SIZE(sys->playlists))
        count = bd_get_titles(sys->bluray, TITLES_RELEVANT, 600);
    msg_Dbg(demux, "Blu-ray playlist scan: %u candidates in %" PRId64 " ms (limit %zu)",
            count, MS_FROM_VLC_TICK(vlc_tick_now() - start), ARRAY_SIZE(sys->playlists));
    if (count < 2 || count > ARRAY_SIZE(sys->playlists))
        return;

    /* Save the fields needed by the menu before releasing each title.
     * Re-opening every playlist in sorted order costs optical seeks. */
    struct candidate {
        uint32_t id;
        unsigned chapters;
        vlc_tick_t length;
    } entries[ARRAY_SIZE(sys->playlists)];
    unsigned n = 0;
    for (uint32_t i = 0; i < count; ++i) {
        BLURAY_TITLE_INFO *info = bd_get_title_info(sys->bluray, i, 0);
        if (!info)
            continue;
        unsigned pos = n;
        while (pos && entries[pos-1].id > info->playlist) {
            entries[pos] = entries[pos-1];
            --pos;
        }
        entries[pos] = (struct candidate) {
            info->playlist, info->chapter_count, FROM_SCALE_NZ(info->duration)
        };
        ++n;
        bd_free_title_info(info);
    }

    if (n < 2)
        return;
    for (unsigned i = 0; i < n; ++i) {
        const struct candidate *entry = &entries[i];
        input_title_t *t = vlc_input_title_New();
        if (t) {
            if (asprintf(&t->psz_name, _("%05u.mpls (%u chapters)"),
                         entry->id, entry->chapters) < 0)
                t->psz_name = NULL;
            t->i_length = entry->length;
            sys->playlists[sys->playlist_count++] = entry->id;
            TAB_APPEND(sys->i_title, sys->pp_title, t);
            msg_Dbg(demux, "Direct title %u: %05u.mpls (%u chapters)",
                    sys->playlist_count, entry->id, entry->chapters);
        }
    }
    blurayEpisodeNames(sys);
}

static void blurayInitTitles(demux_t *p_demux, uint32_t menu_titles)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    const BLURAY_DISC_INFO *di = bd_get_disc_info(p_sys->bluray);

    /* get and set the titles */
    struct bd_feature_scan scan = {0};
    uint32_t i_title = menu_titles;
    p_sys->playlist_count = 0;
    p_sys->menu_title = 0;
    p_sys->menu_playlist = UINT32_MAX;
    p_sys->direct_title = 0;

    if (!p_sys->b_menu) {
        const vlc_tick_t start = vlc_tick_now();
        i_title = bd_get_titles(p_sys->bluray, TITLES_RELEVANT, 60);
        p_sys->i_main_title = bd_get_main_title(p_sys->bluray);
        msg_Dbg(p_demux, "Blu-ray main title scan: %u candidates in %" PRId64 " ms",
                i_title, MS_FROM_VLC_TICK(vlc_tick_now() - start));
    }

    for (uint32_t i = 0; i < i_title; i++) {
        input_title_t *t = vlc_input_title_New();
        if (!t)
            break;

        if (!p_sys->b_menu) {
            BLURAY_TITLE_INFO *title_info = bd_get_title_info(p_sys->bluray, i, 0);
            if (title_info) {
                if (asprintf(&t->psz_name, "%05u.mpls", title_info->playlist) < 0)
                    t->psz_name = NULL;
                blurayUpdateTitleInfo(t, title_info);
                /* Keep just the selected playlist, angle zero. A failed
                 * menu falling back to direct playback has a live output
                 * already and must still reset its parser. */
                if (!bdFeatureRemember(&scan, title_info, i)) {
                    if (i == p_sys->i_main_title && !p_sys->p_out)
                        p_sys->opening_title = title_info;
                    else
                        bd_free_title_info(title_info);
                }
            }

        } else if (i == 0) {
            t->psz_name = strdup(_("Top Menu"));
            t->i_flags = INPUT_TITLE_MENU | INPUT_TITLE_INTERACTIVE;
        } else if (i == i_title - 1) {
            t->psz_name = strdup(_("First Play"));
            if (di && di->first_play && di->first_play->interactive) {
                t->i_flags = INPUT_TITLE_INTERACTIVE;
            }
        } else {
            /* add possible title name from disc metadata */
            if (di && di->titles && i <= di->num_titles) {
                if (di->titles[i]->name) {
                    t->psz_name = strdup(di->titles[i]->name);
                }
                if (di->titles[i]->interactive) {
                    t->i_flags = INPUT_TITLE_INTERACTIVE;
                }
            }
        }

        TAB_APPEND(p_sys->i_title, p_sys->pp_title, t);
        if (i == 0 && p_sys->b_menu && di)
            blurayAddPlaylists(p_demux);
    }

    if (!p_sys->b_menu) {
        for (unsigned i = 0; i < scan.count; ++i)
            bdTrackRemember(&p_sys->track_hints, scan.movies[i]);
        unsigned selected = bdFeatureChoice(&scan, p_sys->i_main_title);
        if (selected != p_sys->i_main_title)
            msg_Dbg(p_demux, "Prefer feature %u over title %u with interleaved extras",
                    selected, p_sys->i_main_title);
        const BLURAY_TITLE_INFO *feature = NULL;
        for (unsigned i = 0; i < scan.count; ++i)
            if (scan.indices[i] == selected)
                feature = scan.movies[i];

        /* Only group the shorter titles when the scan distinguished
         * interleaved extras from the film, not for episodic discs. */
        if (feature && selected != p_sys->i_main_title)
            for (unsigned i = 0; i < p_sys->i_title; ++i) {
                input_title_t *title = p_sys->pp_title[i];
                if (!title->psz_name || title->i_length <= 0 ||
                    title->i_length >= FROM_SCALE_NZ(feature->duration / 2))
                    continue;
                char *name;
                if (asprintf(&name, "%s · %s", _("Bonus feature"), title->psz_name) >= 0) {
                    free(title->psz_name);
                    title->psz_name = name;
                }
            }
        for (unsigned i = 0; i < scan.count; i++) {
            BLURAY_TITLE_INFO *info = scan.movies[i];
            input_title_t *title = p_sys->pp_title[scan.indices[i]];
            const char *label = NULL;
            if (scan.indices[i] == selected)
                label = _("Main feature");
            else if (selected != p_sys->i_main_title && bdFeatureExtras(&scan, info) >= 3)
                label = _("With extras");
            else if (feature && info->duration == feature->duration &&
                     bdFeatureOverlap(info, feature) == feature->duration)
                label = _("Alternate edition");
            if (label) {
                char *name;
                if (asprintf(&name, "%s · %05u.mpls", label, info->playlist) >= 0) {
                    free(title->psz_name);
                    title->psz_name = name;
                }
            }
        }
        for (unsigned i = 0; i < scan.count; ++i) {
            BLURAY_TITLE_INFO *info = scan.movies[i];
            if (scan.indices[i] == selected && !p_sys->p_out)
                p_sys->opening_title = info;
            else
                bd_free_title_info(info);
        }
        p_sys->i_main_title = selected;
        blurayEpisodeNames(p_sys);
    }

    if (p_sys->i_main_title < p_sys->i_title)
        p_sys->pp_title[p_sys->i_main_title]->i_flags |= INPUT_TITLE_MAIN;
}

static void blurayRestartParser(demux_t *p_demux, bool b_flush, bool b_random_access)
{
    /*
     * This is a hack and will have to be removed.
     * The parser should be flushed, and not destroy/created each time
     * we are changing title.
     */
    demux_sys_t *p_sys = p_demux->p_sys;

    discardOpeningTitle(p_sys);
    if(b_flush)
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_DISABLE_OUTPUT);

    if (p_sys->p_parser)
        vlc_demux_chained_Delete(p_sys->p_parser);

    if(b_flush)
    {
        es_out_Control(p_sys->p_tf_out, ES_OUT_TF_FILTER_RESET);
        /* Time stamps start again from the clip that is read next. */
        p_sys->b_normal_time_pending = true;
    }

    p_sys->p_parser = vlc_demux_chained_New(VLC_OBJECT(p_demux), "ts", p_sys->p_out);
    if (!p_sys->p_parser)
        msg_Err(p_demux, "Failed to create TS demuxer");

    es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_ENABLE_OUTPUT);

    es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_RANDOM_ACCESS, b_random_access);
}

/* Back within a Java top menu, after the disc rejected a normal menu
 * request. Release both locks before sending input back into libbluray. */
static enum bluray_panel_action blurayParentKey(demux_sys_t *sys)
{
    if (sys->menu_title || sys->cur_title || sys->direct_title)
        return PANEL_ABSENT;
    enum bluray_panel_action action = PANEL_ABSENT;
    vlc_mutex_lock(&sys->bdj.lock);
    bluray_overlay_t *ov = sys->bdj.p_overlays[1];
    if (ov) {
        vlc_mutex_lock(&ov->lock);
        subpicture_region_t *reg = vlc_spu_regions_first_or_null(&ov->regions);
        if (reg && ov->b_on_vout && !ov->suspended) {
            const picture_t *pic = reg->p_picture;
            const plane_t *plane = &pic->p[0];
            const vlc_fourcc_t fmt = pic->format.i_chroma;
            if ((fmt == VLC_CODEC_BGRA || fmt == VLC_CODEC_ARGB) &&
                plane->i_pitch > 0 && plane->i_lines >= ov->height)
            {
                const uint8_t *alpha = plane->p_pixels + (fmt == VLC_CODEC_BGRA ? 3 : 0);
                action = blurayPanelBack(alpha, plane->i_pitch, ov->width, ov->height);
            }
        }
        vlc_mutex_unlock(&ov->lock);
    }
    vlc_mutex_unlock(&sys->bdj.lock);
    return action;
}

static int blurayReturnToMenu(demux_t *demux)
{
    demux_sys_t *sys = demux->p_sys;
    if (bd_menu_call(sys->bluray, -1) == 1)
        return 1;
    if (!sys->direct_title)
        return 0;
    /* Direct playlist playback can leave BD-J in the top menu already.
     * Restore its background and live overlay without starting a second VM. */
    if (sys->menu_title != 0 || sys->menu_playlist == UINT32_MAX)
        return 0;
    msg_Dbg(demux, "Restoring menu playlist %05u.mpls", sys->menu_playlist);
    return bd_select_playlist(sys->bluray, sys->menu_playlist);
}

/*****************************************************************************
 * bluraySetTitle: select new BD title
 *****************************************************************************/
static int bluraySetTitle(demux_t *p_demux, int i_title)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    if (p_sys->b_menu) {
        int result;
        bool direct = i_title > 0 && (unsigned)i_title <= p_sys->playlist_count;
        if (i_title <= 0) {
            msg_Dbg(p_demux, "Playing TopMenu Title");
            result = blurayReturnToMenu(p_demux);
        } else if ((unsigned)i_title >= p_sys->i_title) {
            return VLC_EGENERIC;
        } else if (direct) {
            uint32_t id = p_sys->playlists[i_title - 1];
            msg_Dbg(p_demux, "Selecting playlist %05u.mpls", id);
            result = bd_select_playlist(p_sys->bluray, id);
        } else if (i_title == (int)p_sys->i_title - 1) {
            msg_Dbg(p_demux, "Playing FirstPlay Title");
            result = bd_play_title(p_sys->bluray, BLURAY_TITLE_FIRST_PLAY);
        } else {
            msg_Dbg(p_demux, "Playing Title %i", i_title);
            result = bd_play_title(p_sys->bluray, i_title - p_sys->playlist_count);
        }

        if (result == 0) {
            msg_Err(p_demux, "cannot play bd title '%d'", i_title);
            return VLC_EGENERIC;
        }

        p_sys->direct_title = direct ? (unsigned)i_title : 0;
        if (direct) {
            /* The top menu and its default audio PID belong to the previous
             * Java title. Let the core select audio for the new playlist. */
            bluray_esout_priv_t *out = container_of(p_sys->p_out, bluray_esout_priv_t, es_out);
            vlc_mutex_lock(&out->lock);
            out->selected.i_audio_pid = -1;
            vlc_mutex_unlock(&out->lock);
        }
        return VLC_SUCCESS;
    }

    /* Looking for the main title */
    if (i_title < 0)
        i_title = p_sys->i_main_title;
    else if ((unsigned)i_title >= p_sys->i_title)
        return VLC_EGENERIC;

    msg_Dbg(p_demux, "Selecting Title %i", i_title);

    if (bd_select_title(p_sys->bluray, i_title) == 0) {
        msg_Err(p_demux, "cannot select bd title '%d'", i_title);
        return VLC_EGENERIC;
    }

    return VLC_SUCCESS;
}

/*****************************************************************************
 * blurayPlayWithoutMenu: the menu failed, play the main title instead
 *****************************************************************************/
static int blurayPlayWithoutMenu(demux_t *p_demux)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    msg_Warn(p_demux, "the disc menu could not start, playing the main title without it");

    vlc_mutex_lock(&p_sys->bdj.lock);
    for (int i = 0; i < MAX_OVERLAY; i++)
        blurayCloseOverlay(p_demux, i);
    vlc_mutex_unlock(&p_sys->bdj.lock);

    episodeStop(p_sys);
    p_sys->b_menu = false;
    p_sys->b_fatal_error = false;

    /* The titles of the menu mode (Top Menu, First Play...) give way to the
     * playlists of the disc, as when the menu is off from the start. */
    for (unsigned int i = 0; i < p_sys->i_title; i++)
        vlc_input_title_Delete(p_sys->pp_title[i]);
    TAB_CLEAN(p_sys->i_title, p_sys->pp_title);
    blurayInitTitles(p_demux, 0);
    episodeStart(p_demux);
    p_sys->cur_title = 0;
    p_sys->cur_seekpoint = 0;
    p_sys->updates |= INPUT_UPDATE_TITLE_LIST | INPUT_UPDATE_TITLE | INPUT_UPDATE_SEEKPOINT;

    if (p_sys->i_title == 0 || bluraySetTitle(p_demux, p_sys->i_main_title) != VLC_SUCCESS)
        return VLC_EGENERIC;

    vlc_dialog_display_error(p_demux, _("Disc menu"),
        _("The menu of this disc could not start. The film plays without the menu."));
    return VLC_SUCCESS;
}

#if BLURAY_VERSION < BLURAY_VERSION_CODE(0,9,2)
#  define BLURAY_AUDIO_STREAM 0
#endif

static void blurayOnUserStreamSelection(demux_t *p_demux, int i_pid)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    vlc_mutex_lock(&p_sys->pl_info_lock);

    if(i_pid == -AUDIO_ES)
        bd_select_stream(p_sys->bluray, BLURAY_AUDIO_STREAM, 0, 0);
    else if(i_pid == -SPU_ES)
        bd_select_stream(p_sys->bluray, BLURAY_PG_TEXTST_STREAM, 0, 0);
    else if (p_sys->p_clip_info)
    {
        if ((i_pid & 0xff00) == 0x1100) {
            bool b_in_playlist = false;
            // audio
            for (int i_id = 0; i_id < p_sys->p_clip_info->audio_stream_count; i_id++) {
                if (i_pid == p_sys->p_clip_info->audio_streams[i_id].pid) {
                    bd_select_stream(p_sys->bluray, BLURAY_AUDIO_STREAM, i_id + 1, 1);

                    if(!p_sys->b_menu)
                        bd_set_player_setting_str(p_sys->bluray, BLURAY_PLAYER_SETTING_AUDIO_LANG,
                                  (const char *) p_sys->p_clip_info->audio_streams[i_id].lang);
                    b_in_playlist = true;
                    break;
                }
            }
            if(!b_in_playlist && !p_sys->b_menu)
            {
                /* Without menu, the selected playlist might not be correct and only
                   exposing a subset of PID, although same length */
                msg_Warn(p_demux, "Incorrect playlist for menuless track, forcing");
                es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID,
                               BD_EVENT_AUDIO_STREAM, i_pid);
            }
        } else if ((i_pid & 0xff00) == 0x1200 || i_pid == 0x1800) {
            bool b_in_playlist = false;
            // subtitle
            for (int i_id = 0; i_id < p_sys->p_clip_info->pg_stream_count; i_id++) {
                if (i_pid == p_sys->p_clip_info->pg_streams[i_id].pid) {
                    bd_select_stream(p_sys->bluray, BLURAY_PG_TEXTST_STREAM, i_id + 1, 1);
                    if(!p_sys->b_menu)
                        bd_set_player_setting_str(p_sys->bluray, BLURAY_PLAYER_SETTING_PG_LANG,
                                   (const char *) p_sys->p_clip_info->pg_streams[i_id].lang);
                    b_in_playlist = true;
                    break;
                }
            }
            if(!b_in_playlist && !p_sys->b_menu)
            {
                msg_Warn(p_demux, "Incorrect playlist for menuless track, forcing");
                es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID,
                               BD_EVENT_PG_TEXTST_STREAM, i_pid);
            }
        }
    }

    vlc_mutex_unlock(&p_sys->pl_info_lock);
}

/*****************************************************************************
 * blurayControl: handle the controls
 *****************************************************************************/
static int blurayControl(demux_t *p_demux, int query, va_list args)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    bool     *pb_bool;

    switch (query) {
    case DEMUX_CAN_SEEK:
    case DEMUX_CAN_PAUSE:
    case DEMUX_CAN_CONTROL_PACE:
         pb_bool = va_arg(args, bool *);
         *pb_bool = true;
         break;

    case DEMUX_GET_PTS_DELAY:
        *va_arg(args, vlc_tick_t *) =
            VLC_TICK_FROM_MS(p_sys->hd_cache_ms ? p_sys->hd_cache_ms :
                             var_InheritInteger(p_demux, "disc-caching"));
        break;

    case DEMUX_SET_PAUSE_STATE:
    {
#ifdef BLURAY_RATE_NORMAL
        bool b_paused = (bool)va_arg(args, int);
        if (bd_set_rate(p_sys->bluray, BLURAY_RATE_NORMAL * (!b_paused)) < 0) {
            return VLC_EGENERIC;
        }
#endif
        break;
    }
    case DEMUX_SET_ES:
    {
        int i_id = va_arg(args, int);
        blurayOnUserStreamSelection(p_demux, i_id);
        break;
    }
    case DEMUX_SET_ES_LIST:
        return VLC_EGENERIC; /* TODO */
    case DEMUX_SET_TITLE:
    {
        int i_title = va_arg(args, int);
        if (bluraySetTitle(p_demux, i_title) != VLC_SUCCESS) {
            /* make sure GUI restores the old setting in title menu ... */
            p_sys->updates |= INPUT_UPDATE_TITLE | INPUT_UPDATE_SEEKPOINT;
            return VLC_EGENERIC;
        }
        blurayRestartParser(p_demux, true, false);
        notifyDiscontinuityToParser(p_sys);
        p_sys->b_draining = false;
        es_out_Control(p_demux->out, ES_OUT_RESET_PCR);
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY);
        break;
    }
    case DEMUX_SET_SEEKPOINT:
    {
        int i_chapter = va_arg(args, int);
        if (p_sys->cur_title >= p_sys->i_title || i_chapter < 0 ||
            i_chapter >= CURRENT_TITLE->i_seekpoint ||
            bd_seek_chapter(p_sys->bluray, i_chapter) < 0)
            return VLC_EGENERIC;
        p_sys->cur_seekpoint = i_chapter;
        blurayRestartParser(p_demux, true, false);
        notifyDiscontinuityToParser(p_sys);
        p_sys->b_draining = false;
        es_out_Control(p_demux->out, ES_OUT_RESET_PCR);
        p_sys->updates |= INPUT_UPDATE_SEEKPOINT;
        break;
    }
    case DEMUX_TEST_AND_CLEAR_FLAGS:
    {
        unsigned *restrict flags = va_arg(args, unsigned *);
        *flags &= p_sys->updates;
        p_sys->updates &= ~*flags;
        break;
    }
    case DEMUX_GET_TITLE:
        *va_arg(args, int *) = p_sys->cur_title;
        break;

    case DEMUX_GET_SEEKPOINT:
        *va_arg(args, int *) = p_sys->direct_title ?
            bd_get_current_chapter(p_sys->bluray) : p_sys->cur_seekpoint;
        break;

    case DEMUX_GET_TITLE_INFO:
    {
        input_title_t ***ppp_title = va_arg(args, input_title_t***);
        int *pi_int             = va_arg(args, int *);
        int *pi_title_offset    = va_arg(args, int *);
        int *pi_chapter_offset  = va_arg(args, int *);

        /* */
        *pi_title_offset   = 0;
        *pi_chapter_offset = 1;

        /* Duplicate local title infos */
        *pi_int = 0;
        *ppp_title = vlc_alloc(p_sys->i_title, sizeof(input_title_t *));
        if(!*ppp_title)
            return VLC_EGENERIC;
        for (unsigned int i = 0; i < p_sys->i_title; i++)
        {
            input_title_t *p_dup = vlc_input_title_Duplicate(p_sys->pp_title[i]);
            if(p_dup)
                (*ppp_title)[(*pi_int)++] = p_dup;
        }

        return VLC_SUCCESS;
    }

    case DEMUX_GET_LENGTH:
    {
        if(p_sys->cur_title < p_sys->i_title &&
           (CURRENT_TITLE->i_flags & INPUT_TITLE_INTERACTIVE))
                return VLC_EGENERIC;
        *va_arg(args, vlc_tick_t *) = p_sys->cur_title < p_sys->i_title ? CUR_LENGTH : 0;
        return VLC_SUCCESS;
    }
    case DEMUX_SET_TIME:
    {
        bd_seek_time(p_sys->bluray, TO_SCALE_NZ(va_arg(args, vlc_tick_t)));
        blurayRestartParser(p_demux, true, true);
        notifyDiscontinuityToParser(p_sys);
        p_sys->b_draining = false;
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY);
        return VLC_SUCCESS;
    }
    case DEMUX_GET_TIME:
    {
        vlc_tick_t *pi_time = va_arg(args, vlc_tick_t *);
        if(p_sys->cur_title < p_sys->i_title &&
           (CURRENT_TITLE->i_flags & INPUT_TITLE_INTERACTIVE))
                return VLC_EGENERIC;
        *pi_time = FROM_SCALE_NZ(bd_tell_time(p_sys->bluray));
        return VLC_SUCCESS;
    }

    case DEMUX_GET_NORMAL_TIME:
    {
        /* Without this the player takes the time stamps as playing time: a
         * film whose clip starts at 1:09:58 showed that at its first frame,
         * and the progress bar started in the middle. */
        vlc_tick_t *pi_time = va_arg(args, vlc_tick_t *);
        if(p_sys->cur_title < p_sys->i_title &&
           (CURRENT_TITLE->i_flags & INPUT_TITLE_INTERACTIVE))
                return VLC_EGENERIC;

        vlc_mutex_lock(&p_sys->pl_info_lock);
        if(p_sys->b_normal_time_pending &&
           p_sys->p_pl_info && p_sys->p_pl_info->clip_count > 0)
        {
            /* The clip at the place that is read now. After it the time
             * stamp filter keeps the clips of the title in one line. */
            const uint64_t i_read = bd_tell_time(p_sys->bluray);
            const BLURAY_CLIP_INFO *p_clip = &p_sys->p_pl_info->clips[0];
            for(uint32_t i = 1; i < p_sys->p_pl_info->clip_count; i++)
            {
                if(p_sys->p_pl_info->clips[i].start_time > i_read)
                    break;
                p_clip = &p_sys->p_pl_info->clips[i];
            }
            p_sys->i_normal_time = VLC_TICK_0 + FROM_SCALE_NZ(p_clip->in_time)
                                              - FROM_SCALE_NZ(p_clip->start_time);
            p_sys->b_normal_time_pending = false;
        }
        const vlc_tick_t i_normal_time = p_sys->i_normal_time;
        vlc_mutex_unlock(&p_sys->pl_info_lock);

        if(i_normal_time == VLC_TICK_INVALID)
            return VLC_EGENERIC;
        *pi_time = i_normal_time;
        return VLC_SUCCESS;
    }

    case DEMUX_GET_POSITION:
    {
        double *pf_position = va_arg(args, double *);
        if(p_sys->cur_title < p_sys->i_title &&
           (CURRENT_TITLE->i_flags & INPUT_TITLE_INTERACTIVE))
                return VLC_EGENERIC;
        *pf_position = p_sys->cur_title < p_sys->i_title && CUR_LENGTH > 0 ?
                      (double)FROM_SCALE_NZ(bd_tell_time(p_sys->bluray))/CUR_LENGTH : 0.0;
        return VLC_SUCCESS;
    }
    case DEMUX_SET_POSITION:
    {
        double f_position = va_arg(args, double);
        bd_seek_time(p_sys->bluray, TO_SCALE_NZ(f_position*CUR_LENGTH));
        blurayRestartParser(p_demux, true, true);
        notifyDiscontinuityToParser(p_sys);
        p_sys->b_draining = false;
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY);
        return VLC_SUCCESS;
    }

    case DEMUX_GET_META:
    {
        vlc_meta_t *p_meta = va_arg(args, vlc_meta_t *);
        const META_DL *meta = p_sys->p_meta;
        if (meta == NULL)
            return VLC_EGENERIC;

        if (!EMPTY_STR(meta->di_name)) vlc_meta_SetTitle(p_meta, meta->di_name);

        if (!EMPTY_STR(meta->language_code)) vlc_meta_SetExtra(p_meta, "Language", meta->language_code);
        if (!EMPTY_STR(meta->filename)) vlc_meta_SetExtra(p_meta, "Filename", meta->filename);
        if (!EMPTY_STR(meta->di_alternative)) vlc_meta_SetExtra(p_meta, "Alternative", meta->di_alternative);

        // if (meta->di_set_number > 0) vlc_meta_SetTrackNum(p_meta, meta->di_set_number);
        // if (meta->di_num_sets > 0) vlc_meta_SetExtra(p_meta, "Discs numbers in Set", meta->di_num_sets);

        if (p_sys->i_cover_idx >= 0 && p_sys->i_cover_idx < p_sys->i_attachments) {
            char psz_url[128];
            snprintf( psz_url, sizeof(psz_url), "attachment://%s",
                      p_sys->attachments[p_sys->i_cover_idx]->psz_name );
            vlc_meta_Set( p_meta, vlc_meta_ArtworkURL, psz_url );
        }
        else if (meta->thumb_count > 0 && meta->thumbnails && p_sys->psz_bd_path) {
            char *psz_thumbpath;
            if (asprintf(&psz_thumbpath, "%s" DIR_SEP "BDMV" DIR_SEP "META" DIR_SEP "DL" DIR_SEP "%s",
                          p_sys->psz_bd_path, meta->thumbnails[0].path) > -1) {
                char *psz_thumburl = vlc_path2uri(psz_thumbpath, "file");
                free(psz_thumbpath);
                if (unlikely(psz_thumburl == NULL))
                    return VLC_ENOMEM;

                vlc_meta_SetArtURL(p_meta, psz_thumburl);
                free(psz_thumburl);
            }
        }

        return VLC_SUCCESS;
    }

    case DEMUX_GET_ATTACHMENTS:
    {
        input_attachment_t ***ppp_attach =
            va_arg(args, input_attachment_t ***);
        int *pi_int = va_arg(args, int *);

        if (p_sys->i_attachments <= 0)
            return VLC_EGENERIC;

        *pi_int = 0;
        *ppp_attach = vlc_alloc(p_sys->i_attachments, sizeof(input_attachment_t *));
        if(!*ppp_attach)
            return VLC_EGENERIC;
        for (int i = 0; i < p_sys->i_attachments; i++)
        {
            (*ppp_attach)[(*pi_int)++] = vlc_input_attachment_Hold(p_sys->attachments[i]);
        }
        return VLC_SUCCESS;
    }

    case DEMUX_NAV_ACTIVATE:
        if (p_sys->b_popup_available && !p_sys->b_menu_open) {
            return sendKeyEvent(p_sys, BD_VK_POPUP);
        }
        return sendKeyEvent(p_sys, BD_VK_ENTER);
    case DEMUX_NAV_UP:
        return sendKeyEvent(p_sys, BD_VK_UP);
    case DEMUX_NAV_DOWN:
        return sendKeyEvent(p_sys, BD_VK_DOWN);
    case DEMUX_NAV_LEFT:
        return sendKeyEvent(p_sys, BD_VK_LEFT);
    case DEMUX_NAV_RIGHT:
        return sendKeyEvent(p_sys, BD_VK_RIGHT);
    case DEMUX_NAV_POPUP:
        return sendKeyEvent(p_sys, BD_VK_POPUP);
    case DEMUX_NAV_MENU:
        if (p_sys->b_menu) {
            enum bluray_panel_action panel = blurayParentKey(p_sys);
            if (panel == PANEL_UP || panel == PANEL_LEFT) {
                unsigned key = panel == PANEL_UP ? BD_VK_UP : BD_VK_LEFT;
                msg_Dbg(p_demux, "BD-J parent panel via %s",
                        key == BD_VK_UP ? "Up" : "Left");
                return sendKeyEvent(p_sys, key);
            }
            if (blurayReturnToMenu(p_demux) == 1) {
                p_sys->direct_title = 0;
                p_sys->updates |= INPUT_UPDATE_TITLE | INPUT_UPDATE_SEEKPOINT;
                return VLC_SUCCESS;
            }
            if (panel == PANEL_UNKNOWN) {
                /* A popup is a separate command. Do not toggle it when the
                 * visible Java menu has no identifiable parent. */
                msg_Dbg(p_demux, "BD-J parent panel unavailable");
                return VLC_EGENERIC;
            }
            msg_Dbg(p_demux, "Top Menu unavailable, trying popup");
            return sendKeyEvent(p_sys, BD_VK_POPUP);
        }
        return VLC_EGENERIC;

    case DEMUX_GET_TYPE:
    {
        *va_arg( args, int* ) = ITEM_TYPE_DISC;
        break;
    }

    case DEMUX_CAN_RECORD:
    case DEMUX_GET_FPS:
    case DEMUX_SET_GROUP_DEFAULT:
    case DEMUX_SET_GROUP_ALL:
    case DEMUX_SET_GROUP_LIST:
    case DEMUX_HAS_UNSUPPORTED_META:
    default:
        return VLC_EGENERIC;
    }
    return VLC_SUCCESS;
}

/*****************************************************************************
 * libbluray event handling
 *****************************************************************************/
static void writeTsPacketWDiscontinuity( uint8_t *p_buf, uint16_t i_pid,
                                         const uint8_t *p_payload, uint8_t i_payload )
{
    uint8_t ts_header[] = {
        0x00, 0x00, 0x00, 0x00,                /* TP extra header (ATC) */
        0x47,
        0x40 | ((i_pid & 0x1f00) >> 8), i_pid & 0xFF, /* PUSI + PID */
        i_payload ? 0x30 : 0x20,               /* adaptation field, payload / no payload */
        192 - (4 + 5) - i_payload,             /* adaptation field length */
        0x82,                                  /* af: discontinuity indicator + priv data */
        0x0E,                                  /* priv data size */
         'V',  'L',  'C',  '_',
         'D',  'I',  'S',  'C',  'O',  'N',  'T',  'I',  'N',  'U',
    };

    memcpy( p_buf, ts_header, sizeof(ts_header) );
    memset( &p_buf[sizeof(ts_header)], 0xFF, 192 - sizeof(ts_header) - i_payload );
    if( i_payload )
        memcpy( &p_buf[192 - i_payload], p_payload, i_payload );
}

static void notifyStreamsDiscontinuity( vlc_demux_chained_t *p_parser,
                                        const BLURAY_STREAM_INFO *p_sinfo, size_t i_sinfo )
{
    for( size_t i=0; i< i_sinfo; i++ )
    {
        const uint16_t i_pid = p_sinfo[i].pid;

        block_t *p_block = block_Alloc(192);
        if (!p_block)
            return;

        writeTsPacketWDiscontinuity( p_block->p_buffer, i_pid, NULL, 0 );

        vlc_demux_chained_Send(p_parser, p_block);
    }
}

#define DONOTIFY(memb) notifyStreamsDiscontinuity( p_sys->p_parser, p_clip->memb##_streams, \
                                                   p_clip->memb##_stream_count )

static void notifyDiscontinuityToParser( demux_sys_t *p_sys )
{
    const BLURAY_CLIP_INFO *p_clip = p_sys->p_clip_info;
    if( p_clip )
    {
        DONOTIFY(audio);
        DONOTIFY(video);
        DONOTIFY(pg);
        DONOTIFY(ig);
        DONOTIFY(sec_audio);
        DONOTIFY(sec_video);
    }
}

#undef DONOTIFY

static void streamFlush( demux_sys_t *p_sys )
{
    /*
     * MPEG-TS demuxer does not flush last video frame if size of PES packet is unknown.
     * Packet is flushed only when TS packet with PUSI flag set is received.
     *
     * Fix this by emitting (video) ts packet with PUSI flag set.
     * Add video sequence end code to payload so that also video decoder is flushed.
     * Set PES packet size in the payload so that it will be sent to decoder immediately.
     */

    if (p_sys->b_flushed)
        return;

    block_t *p_block = block_Alloc(192);
    if (!p_block)
        return;

    bd_stream_type_e i_coding_type;

    /* set correct sequence end code */
    vlc_mutex_lock(&p_sys->pl_info_lock);
    if (p_sys->p_clip_info != NULL)
        i_coding_type = p_sys->p_clip_info->video_streams[0].coding_type;
    else
        i_coding_type = 0;
    vlc_mutex_unlock(&p_sys->pl_info_lock);

    uint8_t i_eos;
    switch( i_coding_type )
    {
        case BLURAY_STREAM_TYPE_VIDEO_MPEG1:
        case BLURAY_STREAM_TYPE_VIDEO_MPEG2:
        default:
            i_eos = 0xB7; /* MPEG2 sequence end */
            break;
        case BLURAY_STREAM_TYPE_VIDEO_VC1:
        case BLURAY_STREAM_TYPE_VIDEO_H264:
            i_eos = 0x0A; /* VC1 / H.264 sequence end */
            break;
        case BD_STREAM_TYPE_VIDEO_HEVC:
            i_eos = 0x48; /* HEVC sequence end NALU */
            break;
    }

    uint8_t seq_end_pes[] = {
        0x00, 0x00, 0x01, 0xe0, 0x00, 0x08, 0x80, 0x00, 0x00,  /* PES header */
        0x00, 0x00, 0x01, i_eos,                               /* PES payload: sequence end */
        0x00, /* 2nd byte for HEVC NAL, pads others */
    };

    writeTsPacketWDiscontinuity( p_block->p_buffer, 0x1011, seq_end_pes, sizeof(seq_end_pes) );

    vlc_demux_chained_Send(p_sys->p_parser, p_block);
    p_sys->b_flushed = true;
}

static void blurayResetStillImage( demux_t *p_demux )
{
    demux_sys_t *p_sys = p_demux->p_sys;

    if (p_sys->i_still_end_time != STILL_IMAGE_NOT_SET) {
        p_sys->i_still_end_time = STILL_IMAGE_NOT_SET;

        blurayRestartParser(p_demux, false, false);
        es_out_Control( p_demux->out, ES_OUT_RESET_PCR );
    }
}

static void blurayStillImage( demux_t *p_demux, unsigned i_timeout )
{
    demux_sys_t *p_sys = p_demux->p_sys;

    /* time period elapsed ? */
    if (p_sys->i_still_end_time != STILL_IMAGE_NOT_SET &&
        p_sys->i_still_end_time != STILL_IMAGE_INFINITE &&
        p_sys->i_still_end_time <= vlc_tick_now()) {
        msg_Dbg(p_demux, "Still image end");
        bd_read_skip_still(p_sys->bluray);

        blurayResetStillImage(p_demux);
        return;
    }

    /* show last frame as still image */
    if (p_sys->i_still_end_time == STILL_IMAGE_NOT_SET) {
        if (i_timeout) {
            msg_Dbg(p_demux, "Still image (%d seconds)", i_timeout);
            p_sys->i_still_end_time = vlc_tick_now() + vlc_tick_from_sec( i_timeout );
        } else {
            msg_Dbg(p_demux, "Still image (infinite)");
            p_sys->i_still_end_time = STILL_IMAGE_INFINITE;
        }

        /* flush demuxer and decoder (there won't be next video packet starting with ts PUSI) */
        streamFlush(p_sys);

        /* stop buffering */
        es_out_Control( p_demux->out, ES_OUT_DRAIN );
    }

    /* avoid busy loops (read returns no data) */
    vlc_tick_sleep( VLC_TICK_FROM_MS(40) );
}

static void blurayOnStreamSelectedEvent(demux_t *p_demux, uint32_t i_type, uint32_t i_id)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    int i_pid = -1;

    /* The param we get is the real stream id, not an index, ie. it starts from 1 */
    i_id--;

    if (i_type == BD_EVENT_AUDIO_STREAM) {
        if (p_sys->direct_title)
            return;
        i_pid = blurayGetStreamPID(p_sys, i_type, i_id);
    } else if (i_type == BD_EVENT_PG_TEXTST_STREAM) {
        i_pid = blurayGetStreamPID(p_sys, i_type, i_id);
    }

    if (i_pid > 0)
    {
        if (i_type == BD_EVENT_PG_TEXTST_STREAM && !p_sys->b_spu_enable)
            es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_UNSET_ES_BY_PID, (int)i_type, i_pid);
        else
            es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_SET_ES_BY_PID, (int)i_type, i_pid);
    }
}

static void blurayUpdatePlaylist(demux_t *p_demux, unsigned i_playlist)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    /* bd_read queues the initial playlist before the first block is sent.
     * The TS parser is still empty, and the title index already supplied
     * the same clip and chapter data. Never carry it through a seek,
     * another playlist, a parser reset or a subsequent read. */
    BLURAY_TITLE_INFO *p_title_info = p_sys->opening_title;
    if (p_title_info && p_title_info->playlist == i_playlist &&
        p_sys->i_main_title == bd_get_current_title(p_sys->bluray)) {
        p_sys->opening_title = NULL;
        msg_Dbg(p_demux, "Blu-ray reusing initial parser and %05u.mpls index", i_playlist);
    } else {
        p_title_info = NULL;
        blurayRestartParser(p_demux, true, false);
    }

    /* The previous parser is gone. Do not restart its replacement a
     * second time just because the previous playlist was a slideshow. */
    if (p_sys->clip_application_type == BD_CLIP_APP_TYPE_TS_MAIN_PATH_TIMED_SLIDESHOW)
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_DISABLE_LOW_DELAY);
    p_sys->clip_application_type = 0;

    /* read title info and init some values */
    if (!p_sys->b_menu)
        p_sys->cur_title = bd_get_current_title(p_sys->bluray);
    else {
        p_sys->cur_title = p_sys->menu_title;
        for (unsigned i = 0; i < p_sys->playlist_count; ++i)
            if (p_sys->playlists[i] == i_playlist) {
                p_sys->cur_title = i + 1;
                break;
            }
    }
    if (p_sys->b_menu && p_sys->cur_title == 0)
        p_sys->menu_playlist = i_playlist;
    p_sys->cur_seekpoint = 0;
    p_sys->updates |= INPUT_UPDATE_TITLE | INPUT_UPDATE_SEEKPOINT;

    const bool indexed = p_title_info != NULL;
    if (!indexed)
        p_title_info = bd_get_playlist_info(p_sys->bluray, i_playlist, 0);
    if (p_sys->cur_title != p_sys->direct_title)
        p_sys->direct_title = 0;
    if (p_title_info && p_sys->cur_title < p_sys->i_title) {
        msg_Dbg(p_demux, "Active title %u: %05u.mpls (%u chapters), %" PRId64 " ms since open",
                p_sys->cur_title, i_playlist, p_title_info->chapter_count,
                MS_FROM_VLC_TICK(vlc_tick_now() - p_sys->open_started));
        if (!indexed)
            blurayUpdateTitleInfo(p_sys->pp_title[p_sys->cur_title], p_title_info);
        if (p_sys->b_menu)
            p_sys->updates |= INPUT_UPDATE_TITLE_LIST;
    }
    setTitleInfo(p_sys, p_title_info);

    blurayResetStillImage(p_demux);
}

static void blurayOnClipUpdate(demux_t *p_demux, uint32_t clip)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    vlc_mutex_lock(&p_sys->pl_info_lock);

    p_sys->p_clip_info = NULL;

    if (p_sys->p_pl_info && clip < p_sys->p_pl_info->clip_count) {

        p_sys->p_clip_info = &p_sys->p_pl_info->clips[clip];

    /* Let's assume a single video track for now.
     * This may brake later, but it's enough for now.
     */
        assert(p_sys->p_clip_info->video_stream_count >= 1);
    }

    atomic_store(&p_sys->uhd_video, p_sys->p_clip_info &&
        p_sys->p_clip_info->video_stream_count &&
        p_sys->p_clip_info->video_streams[0].format == BLURAY_VIDEO_FORMAT_2160P);

    CLPI_CL *clpi = bd_get_clpi(p_sys->bluray, clip);
    const unsigned type = clpi ? clpi->clip.application_type : 0;
    if (clpi)
        bd_free_clpi(clpi);
    if (type != p_sys->clip_application_type)
    {
        if(p_sys->clip_application_type == BD_CLIP_APP_TYPE_TS_MAIN_PATH_TIMED_SLIDESHOW ||
           type == BD_CLIP_APP_TYPE_TS_MAIN_PATH_TIMED_SLIDESHOW)
            blurayRestartParser(p_demux, false, false);

        if(type == BD_CLIP_APP_TYPE_TS_MAIN_PATH_TIMED_SLIDESHOW)
            es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_ENABLE_LOW_DELAY);
        else
            es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_DISABLE_LOW_DELAY);
        p_sys->clip_application_type = type;
    }

    vlc_mutex_unlock(&p_sys->pl_info_lock);

    blurayResetStillImage(p_demux);
}

static void blurayHandleEvent(demux_t *p_demux, const BD_EVENT *e, bool b_delayed)
{
    demux_sys_t *p_sys = p_demux->p_sys;

    blurayDebugEvent(e->event, e->param);

    switch (e->event) {
    case BD_EVENT_TITLE:
        if (e->param == BLURAY_TITLE_FIRST_PLAY)
            p_sys->cur_title = p_sys->i_title - 1;
        else if (e->param == 0)
            p_sys->cur_title = 0;
        else if (e->param < p_sys->i_title - p_sys->playlist_count)
            p_sys->cur_title = e->param + p_sys->playlist_count;
        else
            break;
        p_sys->menu_title = p_sys->cur_title;
        /* A Java menu can announce a title before its playlist. Never
         * publish the previous movie's chapter with that new title. */
        p_sys->cur_seekpoint = 0;
        p_sys->direct_title = 0;
        /* this is feature title, we don't know yet which playlist it will play (if any) */
        setTitleInfo(p_sys, NULL);
        /* reset title infos here ? */
        p_sys->updates |= INPUT_UPDATE_TITLE | INPUT_UPDATE_SEEKPOINT;
        /* might be BD-J title with no video */
        break;
    case BD_EVENT_PLAYLIST:
        /* Start of playlist playback (?????.mpls) */
        blurayUpdatePlaylist(p_demux, e->param);
        if (p_sys->b_pl_playing) {
            /* previous playlist was stopped in middle. flush to avoid delay */
            msg_Info(p_demux, "Stopping playlist playback");
            blurayRestartParser(p_demux, false, false);
            es_out_Control( p_demux->out, ES_OUT_RESET_PCR );
        }
        p_sys->b_pl_playing = true;
        break;
    case BD_EVENT_PLAYITEM:
        notifyDiscontinuityToParser(p_sys);
        blurayOnClipUpdate(p_demux, e->param);
        break;
    case BD_EVENT_CHAPTER:
        if (e->param && e->param < 0xffff)
          p_sys->cur_seekpoint = e->param - 1;
        else
          p_sys->cur_seekpoint = 0;
        p_sys->updates |= INPUT_UPDATE_SEEKPOINT;
        break;
    case BD_EVENT_PLAYMARK:
    case BD_EVENT_ANGLE:
        break;
    case BD_EVENT_SEEK:
        /* Seek will happen with any chapter/title or bd_seek(),
           but also BD-J initiated. We can't make the difference
           between input or vm ones, better double flush/pcr reset
           than break the clock by throwing post random access PCR */
        blurayRestartParser(p_demux, true, true);
        notifyDiscontinuityToParser(p_sys);
        es_out_Control(p_sys->p_out, ES_OUT_RESET_PCR);
        break;
#if BLURAY_VERSION >= BLURAY_VERSION_CODE(0,8,1)
    case BD_EVENT_UO_MASK_CHANGED:
        /* This event could be used to grey out unselectable items in title menu */
        break;
#endif
    case BD_EVENT_MENU:
        p_sys->b_menu_open = e->param;
        break;
    case BD_EVENT_POPUP:
        p_sys->b_popup_available = e->param;
        /* TODO: show / hide pop-up menu button in gui ? */
        break;

    /*
     * Errors
     */
    case BD_EVENT_ERROR:
        /* fatal error (with menus) */
        if (p_sys->b_menu)
        {
            /* Often a Java menu that the installed Java cannot run. The
             * film itself can still be played: blurayDemux() switches. */
            p_sys->b_menu_failed = true;
            break;
        }
        vlc_dialog_display_error(p_demux, _("Blu-ray error"),
                                 "Playback with BluRay menus failed");
        p_sys->b_fatal_error = true;
        break;
    case BD_EVENT_ENCRYPTED:
        vlc_dialog_display_error(p_demux, _("Blu-ray error"),
                                 "This disc seems to be encrypted");
        p_sys->b_fatal_error = true;
        break;
    case BD_EVENT_READ_ERROR:
        msg_Err(p_demux, "bluray: read error\n");
        break;

    /*
     * stream selection events
     */
    case BD_EVENT_PG_TEXTST:
        p_sys->b_spu_enable = e->param;
        break;
    case BD_EVENT_AUDIO_STREAM:
    case BD_EVENT_PG_TEXTST_STREAM:
         if(b_delayed)
             blurayOnStreamSelectedEvent(p_demux, e->event, e->param);
         else
             ARRAY_APPEND(p_sys->events_delayed, *e);
        break;
    case BD_EVENT_IG_STREAM:
    case BD_EVENT_SECONDARY_AUDIO:
    case BD_EVENT_SECONDARY_AUDIO_STREAM:
    case BD_EVENT_SECONDARY_VIDEO:
    case BD_EVENT_SECONDARY_VIDEO_STREAM:
    case BD_EVENT_SECONDARY_VIDEO_SIZE:
        break;

    /*
     * playback control events
     */
    case BD_EVENT_STILL_TIME:
        blurayStillImage(p_demux, e->param);
        break;
    case BD_EVENT_DISCONTINUITY:
        /* reset demuxer (partially decoded PES packets must be dropped) */
        blurayRestartParser(p_demux, false, true);
        es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY);
        break;
    case BD_EVENT_END_OF_TITLE:
        if(p_sys->b_pl_playing)
        {
            notifyDiscontinuityToParser(p_sys);
            blurayRestartParser(p_demux, false, false);
            p_sys->b_draining = true;
            const int64_t cache = var_InheritInteger(p_demux, "disc-caching");
            p_sys->drain_deadline = vlc_tick_now() +
                VLC_TICK_FROM_MS(VLC_CLIP(cache, 1000, 9000) + 1000);
            p_sys->b_pl_playing = false;
        }
        break;
    case BD_EVENT_IDLE:
        /* nothing to do (ex. BD-J is preparing menus, waiting user input or running animation) */
        /* avoid busy loop (bd_read() returns no data) */
        vlc_tick_sleep( VLC_TICK_FROM_MS(40) );
        break;

    default:
        msg_Warn(p_demux, "event: %d param: %d", e->event, e->param);
        break;
    }
}

static void blurayHandleOverlays(demux_t *p_demux)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    vlc_mutex_lock(&p_sys->bdj.lock);

    for (int i = 0; i < MAX_OVERLAY; i++) {
        bluray_overlay_t *ov = p_sys->bdj.p_overlays[i];
        if (!ov) {
            continue;
        }
        vlc_mutex_lock(&ov->lock);
        bool suspend = p_sys->direct_title != 0;
        if (ov->suspended != suspend) {
            ov->suspended = suspend;
            ov->status = ov->b_on_vout ? Outdated : ToDisplay;
        }
        bool display = !suspend && !ov->b_on_vout && ov->status == ToDisplay;
        vlc_mutex_unlock(&ov->lock);
        if (display)
        {
            /* NOTE: we might want to enable background video always when there's no video stream playing.
               Now, with some discs, there are perioids (even seconds) during which the video window
               disappears and just playlist is shown.
               (sometimes BD-J runs slowly ...)
            */
            bluraySendOverlayToVout(p_demux, i, ov);
        }
    }

    vlc_mutex_unlock(&p_sys->bdj.lock);
}

static int blurayDemux(demux_t *p_demux)
{
    demux_sys_t *p_sys = p_demux->p_sys;
    BD_EVENT e;
    episodePoll(p_demux);

    if(p_sys->b_draining)
    {
        int ret = es_out_Control(p_sys->p_out, ES_OUT_DRAIN);

        bool b_empty = true;
        if (ret == VLC_SUCCESS)
            es_out_Control(p_sys->p_out, ES_OUT_IS_EMPTY, &b_empty);
        /* Keep Java menus interactive during end-of-title drain. A stalled
         * decoder must not prevent the next menu playlist from starting. */
        blurayHandleOverlays(p_demux);
        if (b_empty || (p_sys->b_menu && vlc_tick_now() >= p_sys->drain_deadline))
        {
            if (!b_empty)
                msg_Warn(p_demux, "Menu drain timed out, resetting PCR");
            es_out_Control(p_sys->p_out, ES_OUT_RESET_PCR);
            p_sys->b_draining = false;
            /* Check the current mode after draining so switching Repeat off
             * or selecting another title during the last seconds wins. */
            if (blurayRepeatPlaylist(var_InheritBool(p_demux, "repeat-disc-title"),
                                     p_sys->b_menu, p_sys->cur_title,
                                     p_sys->playlist_count, p_sys->i_title)
             && bluraySetTitle(p_demux, p_sys->cur_title) == VLC_SUCCESS)
            {
                msg_Dbg(p_demux, "Repeating Blu-ray playlist at title %u", p_sys->cur_title);
                es_out_Control(p_sys->p_out, BLURAY_ES_OUT_CONTROL_FLAG_DISCONTINUITY);
                return VLC_DEMUXER_SUCCESS;
            }
        }
        else
        {
            msg_Dbg(p_demux, "Draining...");
            vlc_tick_sleep(VLC_TICK_FROM_MS(40));
            return VLC_DEMUXER_SUCCESS;
        }
    }

    /* A full movie read can contain many seconds of a sparse menu.
     * Return to the navigation loop after one M2TS packet on timed slideshows. */
    const int read_size = p_sys->b_menu &&
        p_sys->clip_application_type == BD_CLIP_APP_TYPE_TS_MAIN_PATH_TIMED_SLIDESHOW
        ? 192 : BD_READ_SIZE;
    block_t *p_block = block_Alloc(read_size);
    if (!p_block)
        return VLC_DEMUXER_EGENERIC;

    int nread;

    if (p_sys->b_menu == false) {
        const vlc_tick_t start = p_sys->opening_title ? vlc_tick_now() : VLC_TICK_INVALID;
        nread = bd_read(p_sys->bluray, p_block->p_buffer, read_size);
        if (start != VLC_TICK_INVALID)
            msg_Dbg(p_demux, "Blu-ray first read: %d bytes in %" PRId64 " ms",
                    nread, MS_FROM_VLC_TICK(vlc_tick_now() - start));
        while (bd_get_event(p_sys->bluray, &e))
            blurayHandleEvent(p_demux, &e, false);
        discardOpeningTitle(p_sys);
    } else {
        nread = bd_read_ext(p_sys->bluray, p_block->p_buffer, read_size, &e);
        while (e.event != BD_EVENT_NONE) {
            blurayHandleEvent(p_demux, &e, false);
            bd_get_event(p_sys->bluray, &e);
        }
    }

    const int java_menu = atomic_load(&p_sys->java_menu);
    const bool menu_frame = blurayMenuFrame(p_sys->b_menu, p_sys->direct_title,
        p_sys->cur_title == 0, p_sys->b_menu_open, java_menu);
    if (menu_frame != p_sys->menu_frame) {
        p_sys->menu_frame = menu_frame;
        p_sys->updates &= ~(INPUT_UPDATE_MENU_FRAME | INPUT_UPDATE_USER_FRAME);
        p_sys->updates |= menu_frame ? INPUT_UPDATE_MENU_FRAME : INPUT_UPDATE_USER_FRAME;
        msg_Dbg(p_demux, "Blu-ray framing: %s (title %u, Java plane %d, menu %d)",
                menu_frame ? "original" : "user", p_sys->cur_title, java_menu, p_sys->b_menu_open);
    }

    /* Process delayed selections events */
    for(int i=0; i<p_sys->events_delayed.i_size; i++)
        blurayHandleEvent(p_demux, &p_sys->events_delayed.p_elems[i], true);
    p_sys->events_delayed.i_size = 0;

    blurayHandleOverlays(p_demux);

    if (p_sys->b_menu_failed) {
        p_sys->b_menu_failed = false;
        block_Release(p_block);
        if (blurayPlayWithoutMenu(p_demux) != VLC_SUCCESS) {
            vlc_dialog_display_error(p_demux, _("Blu-ray error"),
                                     "Playback with BluRay menus failed");
            return VLC_DEMUXER_EGENERIC;
        }
        return VLC_DEMUXER_SUCCESS;
    }

    if (nread <= 0) {
        block_Release(p_block);
        if (p_sys->b_fatal_error || nread < 0) {
            msg_Err(p_demux, "bluray: stopping playback after fatal error\n");
            return VLC_DEMUXER_EGENERIC;
        }
        if (!p_sys->b_menu) {
            return VLC_DEMUXER_EOF;
        }
        return VLC_DEMUXER_SUCCESS;
    }

    p_block->i_buffer = nread;

    vlc_demux_chained_Send(p_sys->p_parser, p_block);

    p_sys->b_flushed = false;

    return VLC_DEMUXER_SUCCESS;
}

/*****************************************************************************
 * avahi.c: Bonjour services discovery module
 *****************************************************************************
 * Copyright (C) 2005-2009, 2016 VideoLAN and VLC authors
 *
 * Authors: Jon Lech Johansen <jon@nanocrew.net>
 *          Jean-Baptiste Kempf <jb@videolan.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

/*****************************************************************************
 * Includes
 *****************************************************************************/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#define VLC_MODULE_LICENSE VLC_LICENSE_GPL_2_PLUS
#include <vlc_common.h>
#include <vlc_arrays.h>
#include <vlc_plugin.h>
#include <vlc_services_discovery.h>
#include <vlc_renderer_discovery.h>
#include <vlc_charset.h>
#include <errno.h>
#if defined(__linux__) && !defined(__ANDROID__)
# define HAVE_AIRPLAY2_DISCOVERY
# include <vlc_configuration.h>
# include <vlc_modules.h>
# include <sys/stat.h>
# include <unistd.h>
# include <arpa/inet.h>
#endif

#include <avahi-client/client.h>
#include <avahi-client/publish.h>
#include <avahi-client/lookup.h>
#include <avahi-common/thread-watch.h>
#include <avahi-common/timeval.h>
#include <avahi-common/malloc.h>
#include <avahi-common/error.h>
#include <avahi-common/domain.h>

/*****************************************************************************
 * Module descriptor
 *****************************************************************************/

/* Callbacks */
static int  OpenSD ( vlc_object_t * );
static void CloseSD( vlc_object_t * );
static int  OpenRD ( vlc_object_t * );
static void CloseRD( vlc_object_t * );

VLC_SD_PROBE_HELPER("avahi", N_("Zeroconf network services"), SD_CAT_LAN)
VLC_RD_PROBE_HELPER( "avahi_renderer", "Avahi Zeroconf renderer Discovery" )

vlc_module_begin ()
    set_shortname( "Avahi" )
    set_description( N_("Zeroconf services") )
    set_subcategory( SUBCAT_PLAYLIST_SD )
    set_capability( "services_discovery", 0 )
    set_callbacks( OpenSD, CloseSD )
    add_shortcut( "mdns", "avahi" )

    VLC_SD_PROBE_SUBMODULE
    add_submodule() \
        set_description( N_( "Avahi Renderer Discovery" ) )
        set_subcategory( SUBCAT_SOUT_RENDERER )
        set_capability( "renderer_discovery", 0 )
        set_callbacks( OpenRD, CloseRD )
        add_shortcut( "mdns_renderer", "avahi_renderer" )
        VLC_RD_PROBE_SUBMODULE
vlc_module_end ()

/*****************************************************************************
 * Local structures
 *****************************************************************************/

typedef struct
{
    AvahiThreadedPoll   *poll;
    AvahiClient         *client;
    vlc_dictionary_t    services_name_to_input_item;
    vlc_object_t        *parent;
    bool                renderer;
    struct renderer_source *sources;
#ifdef HAVE_AIRPLAY2_DISCOVERY
    bool                airplay_audio;
    bool                airplay_video;
#endif
} discovery_sys_t;

static const struct
{
    const char *psz_protocol;
    const char *psz_service_name;
    bool        b_renderer;
} protocols[] = {
    { "ftp", "_ftp._tcp", false },
    { "smb", "_smb._tcp", false },
    { "nfs", "_nfs._tcp", false },
    { "sftp", "_sftp-ssh._tcp", false },
    { "webdav", "_webdav._tcp", false },
    { "webdavs", "_webdavs._tcp", false },
    { "rtsp", "_rtsp._tcp", false },
    { "chromecast", "_googlecast._tcp", true },
#ifdef HAVE_AIRPLAY2_DISCOVERY
    { "airplay2", "_airplay._tcp", true },
#endif
};

static char* get_string_list_value( AvahiStringList* txt, const char* key )
{
    AvahiStringList *asl = avahi_string_list_find( txt, key );
    if( asl == NULL || memchr(avahi_string_list_get_text(asl), 0,
                              avahi_string_list_get_size(asl)) )
        return NULL;
    char* res = NULL;
    char *sl_key = NULL;
    char *sl_value = NULL;
    if( avahi_string_list_get_pair( asl, &sl_key, &sl_value, NULL ) == 0 &&
        sl_value != NULL )
    {
        res = strdup( sl_value );
    }

    if( sl_key != NULL )
        avahi_free( (void *)sl_key );
    if( sl_value != NULL )
        avahi_free( (void *)sl_value );
    return res;
}

/*****************************************************************************
 * helpers
 *****************************************************************************/
static int cast_flags(AvahiStringList *txt)
{
    char *value = get_string_list_value(txt, "ca");
    if (!value)
        return 0;
    char *end;
    errno = 0;
    unsigned long ca = strtoul(value, &end, 10);
    if (errno || *value < '0' || *value > '9' || *end || ca > UINT32_MAX)
        ca = 0;
    free(value);
    // Cast output bits. Input and group flags do not imply playback.
    return ((ca & 1) ? VLC_RENDERER_CAN_VIDEO : 0) |
           ((ca & 4) ? VLC_RENDERER_CAN_AUDIO : 0);
}

#ifdef HAVE_AIRPLAY2_DISCOVERY
static bool airplay_available(const char *shortcut, const char *helper)
{
    // Match the sout shortcut, which may differ from the module name.
    module_t **modules = NULL;
    ssize_t matches = vlc_module_match("sout output", shortcut, true, &modules, NULL);
    free(modules);
    if (matches <= 0)
        return false;
    char *path = config_GetSysPath(VLC_PKG_LIB_DIR, helper);
    if (!path)
        return false;
    struct stat st;
    bool available = stat(path, &st) == 0 && S_ISREG(st.st_mode) &&
                     access(path, X_OK) == 0;
    free(path);
    return available;
}

// AirPlay advertises a single integer or low,high 32-bit words. Audio
// (bit 9) and screen mirroring (bit 7) are independent of URL playback.
static bool airplay_supports(AvahiStringList *txt, bool mirror)
{
    const unsigned required = (1u << 9) | (mirror ? (1u << 7) : 0);
    char *value = get_string_list_value(txt, "features");
    if (!value)
        return false;
    bool supported = false;
    const char *p = value;
    for (unsigned word = 0; word < 2; ++word)
    {
        if (*p < '0' || *p > '9')
            break;
        int base = p[0] == '0' && (p[1] == 'x' || p[1] == 'X') ? 16 : 10;
        char *end;
        errno = 0;
        unsigned long long n = strtoull(p, &end, base);
        if (errno || ((word || *end) && n > UINT32_MAX))
            break;
        if (!word && (n & required) != required)
            break;
        if (!*end)
        {
            supported = true;
            break;
        }
        if (*end != ',')
            break;
        p = end + 1;
    }
    free(value);
    return supported;
}
#endif

static vlc_renderer_item_t *create_renderer( const char *psz_protocol, const char *psz_name,
                          const char *psz_addr, uint16_t i_port,
                          AvahiStringList *txt )
{
    vlc_renderer_item_t *item = NULL;
    char *friendly_name = NULL;
    char *icon_uri = NULL;
    char *uri = NULL;
    char *model = NULL;
    const char *demux = NULL;
    const char *extra_uri = NULL;
    int renderer_flags = 0;

    if( !strcmp( "chromecast", psz_protocol ) ) {
        renderer_flags = cast_flags(txt);
        if (!i_port || !renderer_flags)
            return NULL;

        /* Friendly name */
        friendly_name = get_string_list_value( txt, "fn" );

        /* Icon */
        char* icon_raw = get_string_list_value( txt, "ic" );
        if( icon_raw != NULL ) {
            if( asprintf( &icon_uri, "http://%s:8008%s", psz_addr, icon_raw) < 0 )
                icon_uri = NULL;
            free( icon_raw );
        }

        model = get_string_list_value( txt, "md" );

        if( asprintf( &uri, "%s://%s:%u", psz_protocol, psz_addr, i_port ) < 0 )
        {
            uri = NULL;
            goto error;
        }

        extra_uri = renderer_flags & VLC_RENDERER_CAN_VIDEO ? NULL : "no-video";
        demux = "cc_demux";
    }

#ifdef HAVE_AIRPLAY2_DISCOVERY
    else if (!strcmp(psz_protocol, "airplay2") || !strcmp(psz_protocol, "airplay-video"))
    {
        const bool mirror = !strcmp(psz_protocol, "airplay-video");
        struct in_addr address;
        if (!i_port || !airplay_supports(txt, mirror) ||
            (mirror && inet_pton(AF_INET, psz_addr, &address) != 1))
            return NULL;
        if (asprintf(&friendly_name, "%s • %s",
                     mirror ? "AirPlay Video" : "AirPlay 2", psz_name) < 0)
            return NULL;
        if (asprintf(&uri, "%s://%s:%u", mirror ? "airplayvideo" : "airplay2",
                     psz_addr, i_port) < 0)
        {
            free(friendly_name);
            return NULL;
        }
        model = get_string_list_value(txt, "model");
        renderer_flags = VLC_RENDERER_CAN_AUDIO | (mirror ? VLC_RENDERER_CAN_VIDEO : 0);
    }
#endif
    else
        return NULL;

    if (!friendly_name || !*friendly_name) {
        free(friendly_name);
        friendly_name = strdup(psz_name);
    }
    if (friendly_name && model && *model && IsUTF8(model) && !strstr(friendly_name, model)) {
        char* combined;
        if ( asprintf( &combined, "%s (%s)", friendly_name, model ) == -1 )
            combined = NULL;
        if ( combined != NULL ) {
            free(friendly_name);
            friendly_name = combined;
        }
    }

    // The renderer core also interpolates the display label into its sout
    // chain as device-name. Never allow DNS labels to supply chain syntax.
    if (!friendly_name || !IsUTF8(friendly_name))
        goto error;
    for (unsigned char *c = (unsigned char *)friendly_name; *c; ++c)
        if (*c < 0x20 || *c == 0x7f || strchr(",{}:=\\\"'", *c))
            *c = '_';

    item = vlc_renderer_item_new(psz_protocol, friendly_name, uri, extra_uri,
                                 demux, icon_uri, renderer_flags);

error:
    free( friendly_name );
    free( icon_uri );
    free( uri );
    free( model );
    return item;
}

// Avahi reports NEW and REMOVE per (service, interface, transport). The
// player sees a single renderer per device and output profile instead.
struct renderer_source {
    struct renderer_source *next;
    discovery_sys_t *sys;
    AvahiIfIndex interface;
    AvahiProtocol transport;
    AvahiServiceResolver *resolver;
    AvahiTimeout *delay;
    char *identity;
    vlc_renderer_item_t *items[2]; // Cast or audio, and optional AirPlay mirror
    char service[];
};

static struct renderer_source **find_source(discovery_sys_t *sys, AvahiIfIndex interface,
                                             AvahiProtocol transport, const char *service)
{
    struct renderer_source **link = &sys->sources;
    while (*link && ((*link)->interface != interface || (*link)->transport != transport ||
                     !avahi_domain_equal((*link)->service, service)))
        link = &(*link)->next;
    return link;
}

static struct renderer_source *new_source(discovery_sys_t *sys, AvahiIfIndex interface,
                                           AvahiProtocol transport, const char *service)
{
    if (*find_source(sys, interface, transport, service))
        return NULL;
    struct renderer_source *source = calloc(1, sizeof(*source) + strlen(service) + 1);
    if (source) {
        source->sys = sys;
        source->interface = interface;
        source->transport = transport;
        strcpy(source->service, service);
        source->next = sys->sources;
        sys->sources = source;
    }
    return source;
}

// Receiver IDs are protocol-local. Never merge based on the friendly name
// or model: two receivers can have identical display labels.
static char *receiver_identity(const char *protocol, const char *service, AvahiStringList *txt)
{
    bool cast = !strcmp(protocol, "chromecast");
    char *id = get_string_list_value(txt, cast ? "id" : "deviceid");
    char digits[33];
    unsigned n = 0;
    for (const char *p = id; p && *p; ++p) {
        if (*p == ':' || *p == '-')
            continue;
        if (n == 32 || !strchr("0123456789abcdefABCDEF", *p)) {
            n = 0;
            break;
        }
        digits[n++] = *p >= 'A' && *p <= 'F' ? *p + 'a' - 'A' : *p;
    }
    free(id);
    digits[n] = 0;
    char *key;
    if (n == (cast ? 32u : 12u) && strspn(digits, "0") != n) {
        if (asprintf(&key, "%s:%s", protocol, digits) < 0)
            return NULL;
    } else if (asprintf(&key, "service:%s", service) < 0)
        return NULL;
    return key;
}

static void publish_renderers(AvahiTimeout *timeout, void *opaque)
{
    struct renderer_source *source = opaque;
    discovery_sys_t *sys = source->sys;
    if (timeout) {
        avahi_threaded_poll_get(sys->poll)->timeout_free(timeout);
        source->delay = NULL;
    }
    for (unsigned i = 0; i < ARRAY_SIZE(source->items); ++i) {
        vlc_renderer_item_t *item = source->items[i];
        if (!item)
            continue;
        char key[AVAHI_DOMAIN_NAME_MAX + 32];
        snprintf(key, sizeof(key), "%u:%s", i, source->identity);
        if (!vlc_dictionary_has_key(&sys->services_name_to_input_item, key)) {
            vlc_dictionary_insert(&sys->services_name_to_input_item, key, vlc_renderer_item_hold(item));
            vlc_rd_add_item((vlc_renderer_discovery_t *)sys->parent, item);
        }
    }
}

static void resolve_renderers(struct renderer_source *source, const char *protocol,
                              const char *name, const char *addr, uint16_t port,
                              AvahiStringList *txt)
{
    discovery_sys_t *sys = source->sys;
    source->identity = receiver_identity(protocol, source->service, txt);
    if (!source->identity)
        return;
#ifdef HAVE_AIRPLAY2_DISCOVERY
    if (!strcmp(protocol, "airplay2")) {
        if (sys->airplay_video)
            source->items[1] = create_renderer("airplay-video", name, addr, port, txt);
        if (!sys->airplay_audio)
            protocol = NULL;
    }
#endif
    if (protocol)
        source->items[0] = create_renderer(protocol, name, addr, port, txt);

    // Prefer the same IPv4 endpoint as the Cast backend when both families
    // answer. Never block the poll thread or drop IPv6-only receivers.
    if (addr[0] == '[' && source->items[0]) {
        const AvahiPoll *poll = avahi_threaded_poll_get(sys->poll);
        struct timeval at;
        source->delay = poll->timeout_new(poll, avahi_elapse_time(&at, 300, 0),
                                          publish_renderers, source);
        if (source->delay)
            return;
    }
    publish_renderers(NULL, source);
}

static void discard_source(struct renderer_source **link, bool notify)
{
    struct renderer_source *source = *link;
    discovery_sys_t *sys = source->sys;
    *link = source->next;
    if (source->resolver)
        avahi_service_resolver_free(source->resolver);
    if (source->delay)
        avahi_threaded_poll_get(sys->poll)->timeout_free(source->delay);

    for (unsigned i = 0; i < ARRAY_SIZE(source->items); ++i) {
        if (!source->items[i])
            continue;
        vlc_renderer_item_release(source->items[i]);
        if (!notify)
            continue;
        struct renderer_source *other = sys->sources;
        while (other && !(other->items[i] && !strcmp(other->identity, source->identity)))
            other = other->next;
        if (other)
            continue;
        char key[AVAHI_DOMAIN_NAME_MAX + 32];
        snprintf(key, sizeof(key), "%u:%s", i, source->identity);
        vlc_renderer_item_t *item = vlc_dictionary_value_for_key(&sys->services_name_to_input_item, key);
        if (item) {
            vlc_rd_remove_item((vlc_renderer_discovery_t *)sys->parent, item);
            vlc_renderer_item_release(item);
            vlc_dictionary_remove_value_for_key(&sys->services_name_to_input_item, key, NULL, NULL);
        }
    }
    free(source->identity);
    free(source);
}

/*****************************************************************************
 * client_callback
 *****************************************************************************/
static void client_callback( AvahiClient *c, AvahiClientState state,
                             void * userdata )
{
    discovery_sys_t *p_sys = userdata;

    if( state == AVAHI_CLIENT_FAILURE &&
        (avahi_client_errno(c) == AVAHI_ERR_DISCONNECTED) )
    {
        msg_Err( p_sys->parent, "avahi client disconnected" );
        avahi_threaded_poll_quit( p_sys->poll );
    }
}

/*****************************************************************************
 * resolve_callback
 *****************************************************************************/
static void resolve_callback(
    AvahiServiceResolver *r,
    AvahiIfIndex interface,
    AvahiProtocol protocol,
    AvahiResolverEvent event,
    const char *name,
    const char *type,
    const char *domain,
    const char *host_name,
    const AvahiAddress *address,
    uint16_t port,
    AvahiStringList *txt,
    AvahiLookupResultFlags flags,
    void* userdata )
{
    discovery_sys_t *p_sys = userdata;

    VLC_UNUSED(interface); VLC_UNUSED(host_name); VLC_UNUSED(protocol);
    struct renderer_source *source = NULL;
    if (p_sys->renderer) {
        source = p_sys->sources;
        while (source && source->resolver != r)
            source = source->next;
        if (!source) {
            avahi_service_resolver_free(r);
            return;
        }
        source->resolver = NULL;
    }
    VLC_UNUSED(flags);

    if( event == AVAHI_RESOLVER_FAILURE )
    {
        msg_Warn( p_sys->parent,
                  "failed to resolve service '%s' of type '%s' in domain '%s'",
                  name, type, domain );
    }
    else if( event == AVAHI_RESOLVER_FOUND )
    {
        char a[AVAHI_ADDRESS_STR_MAX];
        char *psz_uri = NULL;
        char *psz_addr = NULL;
        AvahiStringList *asl = NULL;
        input_item_t *p_input = NULL;

        msg_Dbg( p_sys->parent, "service '%s' of type '%s' in domain '%s' port %i",
                 name, type, domain, port );

        if( avahi_address_snprint(a, sizeof(a), address) == NULL )
        {
            avahi_service_resolver_free( r );
            return;
        }

        if( address->proto == AVAHI_PROTO_INET6 )
            if( asprintf( &psz_addr, "[%s]", a ) == -1 )
            {
                avahi_service_resolver_free( r );
                return;
            }

        const char *psz_protocol = NULL;
        bool is_renderer = false;
        for (size_t i = 0; i < ARRAY_SIZE(protocols); i++)
        {
            if( !strcmp(type, protocols[i].psz_service_name) )
            {
                psz_protocol = protocols[i].psz_protocol;
                is_renderer = protocols[i].b_renderer;
                break;
            }
        }
        if( psz_protocol == NULL )
        {
            free( psz_addr );
            avahi_service_resolver_free( r );
            return;
        }

        if( is_renderer )
        {
            if (txt && source)
                resolve_renderers(source, psz_protocol, name, psz_addr ? psz_addr : a, port, txt);
            free( psz_addr );
            avahi_service_resolver_free( r );
            return;
        }

        if( txt != NULL )
            asl = avahi_string_list_find( txt, "path" );
        if( asl != NULL )
        {
            size_t size;
            char *key = NULL;
            char *value = NULL;
            if( avahi_string_list_get_pair( asl, &key, &value, &size ) == 0 &&
                value != NULL )
            {
                if( asprintf( &psz_uri, "%s://%s:%d%s",
                          psz_protocol,
                          psz_addr != NULL ? psz_addr : a,
                          port, value ) == -1 )
                {
                    free( psz_addr );
                    avahi_service_resolver_free( r );
                    return;
                }
            }
            if( key != NULL )
                avahi_free( (void *)key );
            if( value != NULL )
                avahi_free( (void *)value );
        }
        else
        {
            if( asprintf( &psz_uri, "%s://%s:%d",
                      psz_protocol,
                      psz_addr != NULL ? psz_addr : a, port ) == -1 )
            {
                free( psz_addr );
                avahi_service_resolver_free( r );
                return;
            }
        }

        free( psz_addr );

        if( psz_uri != NULL )
        {
            p_input = input_item_NewDirectory( psz_uri, name, ITEM_NET );
            free( psz_uri );
        }
        if( p_input != NULL )
        {
            services_discovery_t *p_sd = ( services_discovery_t* )(p_sys->parent);
            vlc_dictionary_insert( &p_sys->services_name_to_input_item,
                name, p_input );
            services_discovery_AddItem( p_sd, p_input );
       }
    }

    avahi_service_resolver_free( r );
}

/*****************************************************************************
 * browser_callback
 *****************************************************************************/
static void browse_callback(
    AvahiServiceBrowser *b,
    AvahiIfIndex interface,
    AvahiProtocol protocol,
    AvahiBrowserEvent event,
    const char *name,
    const char *type,
    const char *domain,
    AvahiLookupResultFlags flags,
    void* userdata )
{
    VLC_UNUSED(b);
    VLC_UNUSED(flags);
    discovery_sys_t *p_sys = userdata;
    if( event == AVAHI_BROWSER_NEW )
    {
        struct renderer_source *source = NULL;
        if (p_sys->renderer) {
            char key[AVAHI_DOMAIN_NAME_MAX];
            if (avahi_service_name_join(key, sizeof(key), name, type, domain) != 0)
                return;
            source = new_source(p_sys, interface, protocol, key);
            if (!source)
                return;
        }
        AvahiServiceResolver *resolver = avahi_service_resolver_new(
            p_sys->client, interface, protocol, name, type, domain, AVAHI_PROTO_UNSPEC,
            0, resolve_callback, userdata);
        if (source)
            source->resolver = resolver;
        if (!resolver)
        {
            if (source)
                discard_source(&p_sys->sources, false);
            msg_Err( p_sys->parent, "failed to resolve service '%s': %s", name,
                     avahi_strerror( avahi_client_errno( p_sys->client ) ) );
        }
    }
    else if( event == AVAHI_BROWSER_REMOVE && name )
    {
        /** \todo Store the input id and search it, rather than searching the items */
        char key[AVAHI_DOMAIN_NAME_MAX];
        if (p_sys->renderer)
        {
            if (avahi_service_name_join(key, sizeof(key), name, type, domain) != 0)
                return;
            struct renderer_source **link = find_source(p_sys, interface, protocol, key);
            if (*link)
                discard_source(link, true);
            return;
        }
        input_item_t *p_item = vlc_dictionary_value_for_key(
            &p_sys->services_name_to_input_item, name);
        if( !p_item )
            msg_Err( p_sys->parent, "failed to find service '%s' in playlist", name );
        else
        {
            services_discovery_t *p_sd = ( services_discovery_t* )(p_sys->parent);
            services_discovery_RemoveItem( p_sd, p_item );
            input_item_Release( p_item );
            vlc_dictionary_remove_value_for_key(
                        &p_sys->services_name_to_input_item,
                        name, NULL, NULL );
        }
    }
}

static void clear_input_item( void* p_item, void* p_obj )
{
    VLC_UNUSED( p_obj );
    input_item_Release( p_item );
}

static void clear_renderer_item( void* p_item, void* p_obj )
{
    VLC_UNUSED( p_obj );
    vlc_renderer_item_release( p_item );
}

/*****************************************************************************
 * Open: initialize and create stuff
 *****************************************************************************/
static int OpenCommon( discovery_sys_t *p_sys )
{
    int err;

    vlc_dictionary_init( &p_sys->services_name_to_input_item, 1 );

    p_sys->poll = avahi_threaded_poll_new();
    if( p_sys->poll == NULL )
    {
        msg_Err( p_sys->parent, "failed to create Avahi threaded poll" );
        goto error;
    }

    p_sys->client = avahi_client_new( avahi_threaded_poll_get(p_sys->poll),
                                      0, client_callback, p_sys, &err );
    if( p_sys->client == NULL )
    {
        msg_Err( p_sys->parent, "failed to create avahi client: %s",
                 avahi_strerror( err ) );
        goto error;
    }

    for (size_t i = 0; i < ARRAY_SIZE(protocols); i++)
    {
        if( protocols[i].b_renderer != p_sys->renderer )
            continue;

#ifdef HAVE_AIRPLAY2_DISCOVERY
        if (!strcmp(protocols[i].psz_protocol, "airplay2")) {
            p_sys->airplay_audio = airplay_available("airplay2", "vlccraft-airplay2");
            p_sys->airplay_video = airplay_available("airplayvideo", "vlccraft-airplay-video");
            if (!p_sys->airplay_audio && !p_sys->airplay_video)
                continue;
        }
#endif
        AvahiServiceBrowser *sb;
        sb = avahi_service_browser_new( p_sys->client, AVAHI_IF_UNSPEC,
                AVAHI_PROTO_UNSPEC,
                protocols[i].psz_service_name, NULL,
                0, browse_callback, p_sys );
        if( sb == NULL )
        {
            msg_Err( p_sys->parent, "failed to create avahi service browser %s", avahi_strerror( avahi_client_errno(p_sys->client) ) );
            goto error;
        }
    }

    avahi_threaded_poll_start( p_sys->poll );

    return VLC_SUCCESS;

error:
    if( p_sys->client != NULL )
        avahi_client_free( p_sys->client );
    if( p_sys->poll != NULL )
        avahi_threaded_poll_free( p_sys->poll );

    return VLC_EGENERIC;
}

static int OpenSD( vlc_object_t *p_this )
{
    services_discovery_t *p_sd = ( services_discovery_t* )p_this;
    p_sd->description = _("Zeroconf network services");

    discovery_sys_t *p_sys = p_sd->p_sys = calloc( 1, sizeof( discovery_sys_t ) );
    if( !p_sd->p_sys )
        return VLC_ENOMEM;
    p_sys->parent = p_this;
    p_sys->renderer = false;

    int ret = OpenCommon( p_sys );
    if( ret != VLC_SUCCESS )
    {
        vlc_dictionary_clear( &p_sys->services_name_to_input_item,
                              clear_input_item, NULL );
        free( p_sys );
    }
    return ret;
}

static int OpenRD( vlc_object_t *p_this )
{
    vlc_renderer_discovery_t *p_rd = (vlc_renderer_discovery_t *)p_this;

    discovery_sys_t *p_sys = p_rd->p_sys = calloc( 1, sizeof( discovery_sys_t ) );
    if( !p_rd->p_sys )
        return VLC_ENOMEM;
    p_sys->parent = p_this;
    p_sys->renderer = true;

    int ret = OpenCommon( p_sys );
    if( ret != VLC_SUCCESS )
    {
        vlc_dictionary_clear( &p_sys->services_name_to_input_item,
                              clear_renderer_item, NULL );
        free( p_sys );
    }
    return ret;
}

/*****************************************************************************
 * Close: cleanup
 *****************************************************************************/
static void CloseCommon( discovery_sys_t *p_sys )
{
    avahi_threaded_poll_stop( p_sys->poll );
    while (p_sys->sources)
        discard_source(&p_sys->sources, false);

    avahi_client_free( p_sys->client );
    avahi_threaded_poll_free( p_sys->poll );

}

static void CloseSD( vlc_object_t *p_this )
{
    services_discovery_t *p_sd = ( services_discovery_t* )p_this;
    discovery_sys_t *p_sys = p_sd->p_sys;
    CloseCommon( p_sys );
    vlc_dictionary_clear( &p_sys->services_name_to_input_item,
                          clear_input_item, NULL );
    free( p_sys );
}

static void CloseRD( vlc_object_t *p_this )
{
    vlc_renderer_discovery_t *p_rd = (vlc_renderer_discovery_t *)p_this;
    discovery_sys_t *p_sys = p_rd->p_sys;
    CloseCommon( p_sys );
    vlc_dictionary_clear( &p_sys->services_name_to_input_item,
                          clear_renderer_item, NULL );
    free( p_sys );
}

// SPDX-License-Identifier: GPL-2.0-or-later
/* Standalone Linux test using an already configured VLC build directory B.
 * From the source root:
 * cc -std=gnu17 -I"$B" -I. -Iinclude test/modules/services_discovery/avahi.c \
 *   -L"$B/src/.libs" -Wl,-rpath,"$B/src/.libs" -lvlccore -lavahi-common \
 *   -lavahi-client -pthread -o /tmp/test-avahi && /tmp/test-avahi
 * No Avahi client, network, helper process or physical receiver is used.
 */
#include "config.h"
#undef NDEBUG
#define MODULE_NAME avahi
#define VLC_DYNAMIC_PLUGIN
#include "modules/services_discovery/avahi.c"
#include <assert.h>

static unsigned audio, video, cast, removed;

static void added(vlc_renderer_discovery_t *rd, vlc_renderer_item_t *item)
{
    (void)rd;
    const char *type = vlc_renderer_item_type(item);
    const char *sout = vlc_renderer_item_sout(item);
    if (!strcmp(type, "chromecast")) {
        assert(vlc_renderer_item_flags(item) == (VLC_RENDERER_CAN_AUDIO | VLC_RENDERER_CAN_VIDEO));
        assert(strstr(sout, "chromecast{ip=192.0.2.") == sout);
        cast++;
        return;
    }
    assert(strstr(vlc_renderer_item_name(item), "(S90D)"));
    assert(!strstr(sout, "}:dummy") && !strstr(sout, ",ip=bad"));
    if (!strcmp(type, "airplay-video")) {
        assert(vlc_renderer_item_flags(item) == (VLC_RENDERER_CAN_AUDIO | VLC_RENDERER_CAN_VIDEO));
        assert(strstr(sout, "airplayvideo{ip=192.0.2.7,port=7000,device-name=") == sout);
        video++;
    } else {
        assert(!strcmp(type, "airplay2"));
        assert(vlc_renderer_item_flags(item) == VLC_RENDERER_CAN_AUDIO);
        assert(strstr(sout, "airplay2{ip=") == sout);
        audio++;
    }
}

static void gone(vlc_renderer_discovery_t *rd, vlc_renderer_item_t *item)
{
    (void)rd;
    (void)item;
    removed++;
}

int main(void)
{
    const char *invalid[] = {"features=0x0,0x280", "features=0x80", "features=640,",
        "features=640,1,2", "features=640,-1", "features=640,0x100000000",
        "features=0x280}", "features=0x20000000000000000", "features=", "other=640"};
    for (size_t i = 0; i < ARRAY_SIZE(invalid); ++i) {
        AvahiStringList *txt = avahi_string_list_new(invalid[i], NULL);
        assert(!airplay_supports(txt, false) && !airplay_supports(txt, true));
        avahi_string_list_free(txt);
    }
    const uint8_t binary[] = "features=0x280\0other";
    AvahiStringList *txt = avahi_string_list_add_arbitrary(NULL, binary, sizeof(binary) - 1);
    assert(!airplay_supports(txt, false));
    avahi_string_list_free(txt);

    txt = avahi_string_list_new("features=0x445F8A00,0x1C340", "ca=199172", NULL);
    assert(airplay_supports(txt, false) && !airplay_supports(txt, true));
    assert(cast_flags(txt) == VLC_RENDERER_CAN_AUDIO);
    avahi_string_list_free(txt);
    txt = avahi_string_list_new("ca=5x", NULL);
    assert(cast_flags(txt) == 0);
    avahi_string_list_free(txt);

    vlc_renderer_discovery_t rd = { .owner = { .item_added = added, .item_removed = gone } };
    discovery_sys_t sys = { .parent = VLC_OBJECT(&rd), .renderer = true,
                            .airplay_audio = true, .airplay_video = true };
    vlc_dictionary_init(&sys.services_name_to_input_item, 1);
    const char *name = "TV,ip=bad}:dummy{";
    const char *type = "_airplay._tcp";
    char key[AVAHI_DOMAIN_NAME_MAX];
    assert(!avahi_service_name_join(key, sizeof(key), name, type, "local"));
    txt = avahi_string_list_new("features=0x7F8AD0,0x38BCF46", "model=S90D", "ca=5", NULL);
    assert(cast_flags(txt) == (VLC_RENDERER_CAN_VIDEO | VLC_RENDERER_CAN_AUDIO));
    sys.poll = avahi_threaded_poll_new();
    assert(sys.poll);
    struct renderer_source *v6 = new_source(&sys, 1, AVAHI_PROTO_INET6, key);
    resolve_renderers(v6, "airplay2", name, "[2001:db8::7]", 7000, txt);
    assert(!audio && !video && v6->delay);
    struct renderer_source *v4 = new_source(&sys, 1, AVAHI_PROTO_INET, key);
    resolve_renderers(v4, "airplay2", name, "192.0.2.7", 7000, txt);
    assert(!new_source(&sys, 1, AVAHI_PROTO_INET, key));
    publish_renderers(v6->delay, v6);
    assert(audio == 1 && video == 1);
    resolve_renderers(new_source(&sys, 2, AVAHI_PROTO_INET, key),
                      "airplay2", name, "192.0.2.7", 7000, txt);
    assert(audio == 1 && video == 1);
    browse_callback(NULL, 1, AVAHI_PROTO_INET, AVAHI_BROWSER_REMOVE, name, type, "local", 0, &sys);
    assert(removed == 0);
    browse_callback(NULL, 2, AVAHI_PROTO_INET, AVAHI_BROWSER_REMOVE, name, type, "local", 0, &sys);
    assert(removed == 1); // Only the IPv4 mirror disappeared.
    browse_callback(NULL, 1, AVAHI_PROTO_INET6, AVAHI_BROWSER_REMOVE, name, type, "local", 0, &sys);
    assert(removed == 2);
    sys.airplay_audio = false;
    resolve_renderers(new_source(&sys, 1, AVAHI_PROTO_INET, key),
                      "airplay2", name, "192.0.2.7", 7000, txt);
    assert(audio == 1 && video == 2);
    browse_callback(NULL, 1, AVAHI_PROTO_INET, AVAHI_BROWSER_REMOVE, name, type, "local", 0, &sys);
    assert(removed == 3);
    sys.airplay_audio = true;
    v6 = new_source(&sys, 1, AVAHI_PROTO_INET6, key);
    resolve_renderers(v6, "airplay2", name, "[2001:db8::7]", 7000, txt);
    publish_renderers(v6->delay, v6);
    assert(audio == 2 && video == 2);
    browse_callback(NULL, 1, AVAHI_PROTO_INET6, AVAHI_BROWSER_REMOVE, name, type, "local", 0, &sys);
    // A withdrawn IPv6 service must not be published by a late timer.
    v6 = new_source(&sys, 1, AVAHI_PROTO_INET6, key);
    resolve_renderers(v6, "airplay2", name, "[2001:db8::7]", 7000, txt);
    assert(v6->delay);
    browse_callback(NULL, 1, AVAHI_PROTO_INET6, AVAHI_BROWSER_REMOVE, name, type, "local", 0, &sys);
    assert(audio == 2 && video == 2);
    avahi_string_list_free(txt);
    assert(removed == 4 && !sys.sources);

    // Distinct service names and addresses for the same receiver. A
    // different receiver with the same friendly name must remain distinct.
    type = "_googlecast._tcp";
    txt = avahi_string_list_new("ca=5", "fn=TV", "id=1234567812341234123412345678abcd", NULL);
    assert(!avahi_service_name_join(key, sizeof(key), "A", type, "local"));
    v6 = new_source(&sys, 1, AVAHI_PROTO_INET6, key);
    resolve_renderers(v6, "chromecast", "A", "[2001:db8::2]", 8009, txt);
    avahi_string_list_free(txt);
    txt = avahi_string_list_new("ca=5", "fn=TV", "id=12345678-1234-1234-1234-12345678ABCD", NULL);
    assert(!avahi_service_name_join(key, sizeof(key), "B", type, "local"));
    resolve_renderers(new_source(&sys, 2, AVAHI_PROTO_INET, key),
                      "chromecast", "B", "192.0.2.8", 8009, txt);
    publish_renderers(v6->delay, v6);
    assert(cast == 1);
    avahi_string_list_free(txt);
    txt = avahi_string_list_new("ca=5", "fn=TV", "id=1234567812341234123412345678abce", NULL);
    assert(!avahi_service_name_join(key, sizeof(key), "C", type, "local"));
    resolve_renderers(new_source(&sys, 2, AVAHI_PROTO_INET, key),
                      "chromecast", "C", "192.0.2.9", 8009, txt);
    assert(cast == 2);
    browse_callback(NULL, 1, AVAHI_PROTO_INET6, AVAHI_BROWSER_REMOVE, "A", type, "local", 0, &sys);
    assert(removed == 4);
    browse_callback(NULL, 2, AVAHI_PROTO_INET, AVAHI_BROWSER_REMOVE, "B", type, "local", 0, &sys);
    browse_callback(NULL, 2, AVAHI_PROTO_INET, AVAHI_BROWSER_REMOVE, "C", type, "local", 0, &sys);
    assert(removed == 6 && !sys.sources);
    avahi_string_list_free(txt);
    avahi_threaded_poll_free(sys.poll);
    vlc_dictionary_clear(&sys.services_name_to_input_item, clear_renderer_item, NULL);
}

/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_WIN32_PLAYBACK_MONITOR_H
#define VLC_WIN32_PLAYBACK_MONITOR_H

#include <windows.h>

/* Local numeric diagnostics only. A mapped ring avoids filesystem writes
 * on the playback callback path. Reader implementation: extras/mcp/history.cjs.
 * One sequence counter, then 128 slots of sixteen little-endian 64-bit words. */
#define MONITOR_SLOTS 128
#define MONITOR_WORDS 16
#define MONITOR_BYTES ((1 + MONITOR_SLOTS * MONITOR_WORDS) * sizeof(uint64_t))

static void monitorOpen(struct vlc_player_input *input)
{
    input->monitor = NULL;
    if (getenv("VLCCRAFT_NO_DIAGNOSTICS") ||
        !var_InheritBool(input->player, "single-instance-default"))
        return;

    WCHAR path[MAX_PATH];
    static const WCHAR suffix[] = L"\\VLCCraft-playback-v1.bin";
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
    if (n < 3 || n >= MAX_PATH - ARRAY_SIZE(suffix) || path[1] != L':')
        return;
    memcpy(path + n, suffix, sizeof(suffix));
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE mapping = NULL;
    if (GetFileInformationByHandle(file, &info) && info.nNumberOfLinks == 1 &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        info.nFileSizeHigh == 0 &&
        (info.nFileSizeLow == 0 || info.nFileSizeLow == MONITOR_BYTES))
        mapping = CreateFileMappingW(file, NULL, PAGE_READWRITE, 0, MONITOR_BYTES, NULL);
    CloseHandle(file);
    if (!mapping)
        return;
    uint64_t *ring = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, MONITOR_BYTES);
    CloseHandle(mapping);
    if (!ring)
        return;
    input->monitor = ring;
    input->monitor_id = InterlockedIncrement64((LONG64 *)ring);
}

static void monitorUpdate(struct vlc_player_input *input, bool closed)
{
    if (!input->monitor)
        return;
    uint64_t id = input->monitor_id;
    uint64_t *slot = input->monitor + 1 + (id % MONITOR_SLOTS) * MONITOR_WORDS;
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t now = (((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime)
                   / 10000 - 11644473600000ULL;
    const struct input_stats_t *s = &input->stats;
    /* A long playback may have been evicted by newer sessions. */
    if (input->monitor[0] - id >= MONITOR_SLOTS)
        return;
    LONG64 seq = InterlockedIncrement64((LONG64 *)slot);
    if (!(seq & 1))
        InterlockedIncrement64((LONG64 *)slot); /* recover interrupted writer */
    if (slot[1] != id)
        slot[3] = now;
    slot[1] = id;
    slot[2] = GetCurrentProcessId();
    slot[4] = now;
    slot[5] = closed ? VLC_PLAYER_STATE_STOPPED : input->state;
    slot[6] = input->error;
    slot[7] = s->i_decoded_video;
    slot[8] = s->i_displayed_pictures;
    slot[9] = s->i_late_pictures;
    slot[10] = s->i_lost_pictures;
    slot[11] = s->i_played_abuffers;
    slot[12] = s->i_lost_abuffers;
    slot[13] = s->i_demux_corrupted;
    slot[14] = s->i_demux_discontinuity;
    slot[15] = closed;
    InterlockedIncrement64((LONG64 *)slot);
}

static void monitorClose(struct vlc_player_input *input)
{
    monitorUpdate(input, true);
    if (input->monitor)
        UnmapViewOfFile(input->monitor);
}
#endif

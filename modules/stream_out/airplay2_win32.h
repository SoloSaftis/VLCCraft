/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Windows transport for the AirPlay 2 renderer. The helpers are the same
 * programs as on Linux. Two private named pipes, one for each direction,
 * replace the Unix socket pair, with overlapped I/O on our ends for the same
 * bounded waits. The helper needs one pipe per direction: Windows runs the
 * requests on a plain handle one at a time, so on a shared pipe its replies
 * would wait behind its own pending read of media. */
#ifndef VLCCRAFT_AIRPLAY2_WIN32_H
#define VLCCRAFT_AIRPLAY2_WIN32_H

#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <vlc_rand.h>
#include <vlc_charset.h>

/* The video sender has its own folder, with the GStreamer runtime it uses:
 * programs and libraries in bin, plugins in lib/gstreamer-1.0. */
#define AIRPLAY_VIDEO_SENDER "airplay\\bin\\vlccraft-doubletake.exe"

/* Make one private pipe. Our end is overlapped and written when outbound,
 * read otherwise. *child receives a descriptor for the helper end. */
static HANDLE WinPipe(bool outbound, DWORD buffer, int *child)
{
    uint8_t random[12];
    vlc_rand_bytes(random, sizeof(random));
    wchar_t pipe_name[80] = L"\\\\.\\pipe\\vlccraft-airplay-";
    size_t len = wcslen(pipe_name);
    for (size_t i = 0; i < sizeof(random); i++) {
        pipe_name[len++] = L"0123456789abcdef"[random[i] >> 4];
        pipe_name[len++] = L"0123456789abcdef"[random[i] & 15];
    }
    pipe_name[len] = 0;

    /* One instance, local clients only. Our own client end takes it at once. */
    HANDLE server = CreateNamedPipeW(pipe_name,
        (outbound ? PIPE_ACCESS_OUTBOUND : PIPE_ACCESS_INBOUND)
            | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, buffer, buffer, 0, NULL);
    if (server == INVALID_HANDLE_VALUE)
        return NULL;
    HANDLE client = CreateFileW(pipe_name, outbound ? GENERIC_READ : GENERIC_WRITE, 0, NULL,
                                OPEN_EXISTING, 0, NULL);
    *child = client == INVALID_HANDLE_VALUE ? -1
           : _open_osfhandle((intptr_t)client, _O_BINARY | _O_NOINHERIT);
    if (*child == -1) {
        if (client != INVALID_HANDLE_VALUE)
            CloseHandle(client);
        CloseHandle(server);
        return NULL;
    }
    return server;
}

/* Start a helper which reads media on standard input and answers on standard
 * output. buffer is the amount of media that may wait in the pipe. */
static int WinStart(vlc_object_t *obj, struct sender *sys, const char *name,
                    const char *const *args, DWORD buffer)
{
    int input = -1, output = -1;
    HANDLE media = WinPipe(true, buffer, &input);
    HANDLE reply = media ? WinPipe(false, 4096, &output) : NULL;
    char *helper = reply ? config_GetSysPath(VLC_PKG_LIBEXEC_DIR, name) : NULL;
    if (!helper) {
        if (input != -1)
            close(input);
        if (output != -1)
            close(output);
        if (media)
            CloseHandle(media);
        if (reply)
            CloseHandle(reply);
        return VLC_EGENERIC;
    }

    /* Optional sender log for diagnostics. A window program has no console. */
    int log = -1;
    const wchar_t *log_path = _wgetenv(L"VLCCRAFT_AIRPLAY_LOG");
    if (log_path && *log_path)
        log = _wopen(log_path, _O_WRONLY | _O_CREAT | _O_APPEND | _O_BINARY | _O_NOINHERIT, 0600);

    const int fds[4] = { input, output, log != -1 ? log : 2, -1 };
    pid_t pid;
    const int err = vlc_spawn(&pid, helper, fds, args);
    free(helper);
    close(input);
    close(output);
    if (log != -1)
        close(log);
    if (err) {
        CloseHandle(media);
        CloseHandle(reply);
        return VLC_EGENERIC;
    }

    sys->process = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    sys->done = CreateEventW(NULL, TRUE, FALSE, NULL);
    sys->wake = CreateEventW(NULL, TRUE, FALSE, NULL);
    sys->pipe = media;
    sys->reply = reply;
    sys->pending = 0;
    sys->pid = pid;
    sys->fd = 0; /* Marks an open session for the shared code. */
    if (!sys->process || !sys->done || !sys->wake) {
        msg_Err(obj, "Cannot watch the AirPlay sender");
        return VLC_EGENERIC; /* The caller stops the half-open session. */
    }
    return VLC_SUCCESS;
}

static void WinWake(void *event)
{
    SetEvent(event);
}

/* Finish one overlapped request. Returns the byte count, or -1 with
 * ERROR_TIMEOUT or ERROR_CANCELLED when the wait ended first. */
static ssize_t WinWait(struct sender *sys, HANDLE pipe, OVERLAPPED *request, BOOL started,
                       DWORD timeout, bool interruptible)
{
    DWORD count = 0;
    if (!started) {
        if (GetLastError() != ERROR_IO_PENDING)
            return -1;
        HANDLE events[2] = { sys->done, sys->wake };
        if (interruptible) {
            ResetEvent(sys->wake);
            vlc_interrupt_register(WinWake, sys->wake);
        }
        const DWORD waited = WaitForMultipleObjects(interruptible ? 2 : 1, events, FALSE, timeout);
        if (interruptible)
            vlc_interrupt_unregister();
        if (waited != WAIT_OBJECT_0) {
            CancelIoEx(pipe, request);
            GetOverlappedResult(pipe, request, &count, TRUE);
            SetLastError(waited == WAIT_TIMEOUT ? ERROR_TIMEOUT : ERROR_CANCELLED);
            return -1;
        }
    }
    if (!GetOverlappedResult(pipe, request, &count, FALSE))
        return -1;
    return count;
}

static ssize_t WinWrite(struct sender *sys, const void *data, size_t size,
                        DWORD timeout, bool interruptible)
{
    OVERLAPPED request = { .hEvent = sys->done };
    ResetEvent(sys->done);
    const DWORD part = size > (1u << 20) ? (1u << 20) : (DWORD)size;
    return WinWait(sys, sys->pipe, &request, WriteFile(sys->pipe, data, part, NULL, &request),
                   timeout, interruptible);
}

/* Read exactly size bytes within the time limit. */
static ssize_t WinReadAll(struct sender *sys, void *data, size_t size, DWORD timeout)
{
    size_t done = 0;
    const ULONGLONG deadline = GetTickCount64() + timeout;
    while (done < size) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) {
            SetLastError(ERROR_TIMEOUT);
            return -1;
        }
        OVERLAPPED request = { .hEvent = sys->done };
        ResetEvent(sys->done);
        ssize_t n = WinWait(sys, sys->reply, &request,
                            ReadFile(sys->reply, (char *)data + done, (DWORD)(size - done), NULL, &request),
                            (DWORD)(deadline - now), false);
        if (n < 0)
            return GetLastError() == ERROR_TIMEOUT ? -1 : (ssize_t)done;
        if (n == 0)
            break;
        done += n;
    }
    return done;
}

/* The video sender prints one statistics line per second. Take the newest
 * complete line without ever waiting for one. */
static ssize_t WinStats(struct sender *sys, char *packet, size_t size)
{
    DWORD available = 0;
    if (!PeekNamedPipe(sys->reply, NULL, 0, NULL, &available, NULL) || !available)
        return 0;
    if (sys->pending >= sizeof(sys->line))
        sys->pending = 0; /* Not a statistics line. Start again. */
    DWORD want = (DWORD)(sizeof(sys->line) - sys->pending);
    if (want > available)
        want = available;
    OVERLAPPED request = { .hEvent = sys->done };
    ResetEvent(sys->done);
    ssize_t n = WinWait(sys, sys->reply, &request,
                        ReadFile(sys->reply, sys->line + sys->pending, want, NULL, &request), 0, false);
    if (n <= 0)
        return 0;
    sys->pending += n;

    size_t end = sys->pending;
    while (end && sys->line[end - 1] != '\n')
        end--;
    if (!end)
        return 0;
    size_t start = end - 1;
    while (start && sys->line[start - 1] != '\n')
        start--;
    size_t length = end - 1 - start;
    if (length && sys->line[start + length - 1] == '\r')
        length--;
    if (length >= size)
        length = size - 1;
    memcpy(packet, sys->line + start, length);
    memmove(sys->line, sys->line + end, sys->pending - end);
    sys->pending -= end;
    return length;
}

static void Stop(struct sender *sys)
{
    if (sys->fd < 0)
        return;
    sys->fd = -1;
    /* End of input lets the sender drain its final packets. Never leave the
     * player waiting for a receiver which disappeared during setup. */
    CloseHandle(sys->pipe);
    CloseHandle(sys->reply);
    const DWORD grace = sys->ready ? 3200 : 100;
    sys->ready = false;
    if (sys->process) {
        if (WaitForSingleObject(sys->process, grace) == WAIT_TIMEOUT) {
            TerminateProcess(sys->process, 1);
            WaitForSingleObject(sys->process, 2000);
        }
        CloseHandle(sys->process);
    }
    if (sys->done)
        CloseHandle(sys->done);
    if (sys->wake)
        CloseHandle(sys->wake);
    sys->process = sys->done = sys->wake = NULL;
}

/* The Linux launcher script sets these for the sender. Windows starts the
 * sender directly, so set them on the environment it inherits. */
static void WinSetPath(const wchar_t *name, char *path)
{
    wchar_t *wide = path ? ToWide(path) : NULL;
    if (wide)
        SetEnvironmentVariableW(name, wide);
    free(wide);
    free(path);
}

static void WinVideoEnvironment(void)
{
    /* Use only the bundled plugins, with a registry of their own, whatever
     * other GStreamer the computer has. */
    SetEnvironmentVariableW(L"GST_PLUGIN_PATH", NULL);
    SetEnvironmentVariableW(L"GST_PLUGIN_PATH_1_0", NULL);
    WinSetPath(L"GST_PLUGIN_SYSTEM_PATH_1_0",
               config_GetSysPath(VLC_PKG_LIBEXEC_DIR, "airplay\\lib\\gstreamer-1.0"));
    char *cache = config_GetUserDir(VLC_CACHE_DIR);
    char *registry = NULL;
    if (cache && asprintf(&registry, "%s\\airplay-gstreamer.bin", cache) < 0)
        registry = NULL;
    free(cache);
    WinSetPath(L"GST_REGISTRY_1_0", registry);

    SetEnvironmentVariableW(L"VLCCRAFT_AIRPLAY_DIALOG", L"1");
    SetEnvironmentVariableW(L"VLCCRAFT_CAST_STATS", L"1");
    SetEnvironmentVariableW(L"VLCCRAFT_SR_MODE", NULL);
    SetEnvironmentVariableW(L"VLCCRAFT_AIRPLAY_VAAPI_TEST", NULL);
    SetEnvironmentVariableW(L"DOUBLETAKE_CODE", NULL);
    wchar_t timing[8];
    const DWORD n = GetEnvironmentVariableW(L"VLCCRAFT_AIRPLAY_TIMING", timing, ARRAY_SIZE(timing));
    if (!n && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        SetEnvironmentVariableW(L"VLCCRAFT_AIRPLAY_TIMING", L"NTP");
}

#endif

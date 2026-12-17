// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef VLC_WIN32_DISC_TRAY_H
#define VLC_WIN32_DISC_TRAY_H
#include <winioctl.h>
#include <vlc_actions.h>
#include <vlc_dialog.h>
#include <stdatomic.h>

/* One operation per instance. No persistent drive handles, no dismounts,
 * no drive locks and no tray commands from media URLs or playlist options. */
struct disc_tray {
    libvlc_int_t *instance;
    vlc_timer_t timer;
    atomic_uint request;
};

static DWORD trayIo(HANDLE device, DWORD code, void *output, DWORD size)
{
    OVERLAPPED op = { 0 };
    op.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!op.hEvent)
        return GetLastError();

    DWORD bytes = 0, error = ERROR_SUCCESS;
    if (!DeviceIoControl(device, code, NULL, 0, output, size, &bytes, &op))
    {
        error = GetLastError();
        if (error == ERROR_IO_PENDING)
        {
            if (WaitForSingleObject(op.hEvent, 10000) != WAIT_OBJECT_0)
                CancelIoEx(device, &op);
            /* Keep the stack buffers alive until cancellation completes. */
            error = GetOverlappedResult(device, &op, &bytes, TRUE)
                  ? ERROR_SUCCESS : GetLastError();
        }
    }
    CloseHandle(op.hEvent);
    if (!error && bytes < size)
        return ERROR_INVALID_DATA;
    return error;
}

static DWORD trayOperate(unsigned drive, bool eject)
{
    if (drive >= 26)
        return ERROR_INVALID_DRIVE;
    WCHAR root[] = L"A:\\";
    WCHAR path[] = L"\\\\.\\A:";
    path[4] = root[0] = L'A' + drive;
    if (GetDriveTypeW(root) != DRIVE_CDROM)
        return ERROR_INVALID_DRIVE;

    HANDLE device = CreateFileW(path, eject ? GENERIC_READ : 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED, NULL);
    if (device == INVALID_HANDLE_VALUE)
        return GetLastError();

    /* A removable drive letter may have changed after opening the menu. */
    STORAGE_DEVICE_NUMBER number = { 0 };
    DWORD error = trayIo(device, IOCTL_STORAGE_GET_DEVICE_NUMBER,
                         &number, sizeof(number));
    if (!error && number.DeviceType != FILE_DEVICE_CD_ROM)
        error = ERROR_INVALID_DRIVE;
    if (!error)
        error = trayIo(device, eject ? IOCTL_STORAGE_EJECT_MEDIA
                                     : IOCTL_STORAGE_LOAD_MEDIA2, NULL, 0);
    CloseHandle(device);
    return error;
}

static void trayRun(void *opaque)
{
    struct disc_tray *tray = opaque;
    unsigned key = atomic_load(&tray->request);
    bool eject = key < KEY_MEDIA_CLOSE_TRAY;
    unsigned drive = key - (eject ? KEY_MEDIA_EJECT : KEY_MEDIA_CLOSE_TRAY);
    DWORD error = trayOperate(drive, eject);
    if (error)
        vlc_dialog_display_error(tray->instance, _("Disc drive"),
            eject ? _("Cannot eject %c: (Windows error %lu). Stop other applications using the disc.")
                  : _("Cannot close %c: (Windows error %lu). This drive may require manual closing."),
            (int)('A' + drive), (unsigned long)error);
    else
        msg_Dbg(tray->instance, "Optical drive %c: accepted %s", (int)('A' + drive),
                eject ? "eject" : "close tray");
    atomic_store(&tray->request, 0);
}

static int trayKey(vlc_object_t *obj, const char *name, vlc_value_t old,
                   vlc_value_t value, void *opaque)
{
    VLC_UNUSED(obj); VLC_UNUSED(name); VLC_UNUSED(old);
    if (!((value.i_int >= KEY_MEDIA_EJECT && value.i_int < KEY_MEDIA_EJECT + 26) ||
          (value.i_int >= KEY_MEDIA_CLOSE_TRAY && value.i_int < KEY_MEDIA_CLOSE_TRAY + 26)))
        return VLC_SUCCESS;
    struct disc_tray *tray = opaque;
    unsigned idle = 0;
    if (atomic_compare_exchange_strong(&tray->request, &idle, (unsigned)value.i_int))
        vlc_timer_schedule_asap(tray->timer, VLC_TIMER_FIRE_ONCE);
    return VLC_SUCCESS;
}

static void trayInit(libvlc_int_t *instance)
{
    struct disc_tray *tray = malloc(sizeof(*tray));
    if (!tray)
        return;
    tray->instance = instance;
    atomic_init(&tray->request, 0);
    if (vlc_timer_create(&tray->timer, trayRun, tray) != VLC_SUCCESS)
    {
        free(tray);
        return;
    }
    if (var_Create(instance, "win32-disc-tray", VLC_VAR_ADDRESS) != VLC_SUCCESS ||
        var_SetAddress(instance, "win32-disc-tray", tray) != VLC_SUCCESS)
    {
        vlc_timer_destroy(tray->timer);
        free(tray);
        return;
    }
    var_AddCallback(instance, "key-pressed", trayKey, tray);
}
#endif

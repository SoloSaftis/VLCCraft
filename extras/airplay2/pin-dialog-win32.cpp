// SPDX-License-Identifier: GPL-3.0-or-later
// Windows dialogs for the AirPlay video sender, in the design of the Linux
// dialog (pin-dialog.cpp). Without arguments it asks for the four-digit code
// shown on the TV, one cell for each digit. With the zenity-style arguments
// the sender uses elsewhere it asks for a receiver password (--entry) or
// reports a failed pairing (--error). The answer goes to standard output.
// Exit status 1 means cancelled.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <algorithm>
#include <string>
using std::max;
using std::min;
#include <gdiplus.h>

using namespace Gdiplus;

namespace {

enum Mode { MODE_PIN, MODE_ENTRY, MODE_ERROR };
enum { ID_VALUE = 100, ID_LABEL };

struct State {
    Mode mode = MODE_PIN;
    std::wstring title = L"VLCCraft \u00b7 AirPlay 2";
    std::wstring text = L"Enter the four-digit code shown on your TV.";
    std::wstring ok, cancel = L"Cancel", value;
    unsigned timeout = 0; // seconds, 0 for none
    bool accepted = false;
    float scale = 1;
    HWND window = nullptr, edit = nullptr, pair = nullptr;
    HFONT font = nullptr;
    HBRUSH field = nullptr;
    RectF logo, heading, message, entry, buttons;
    int width = 0, height = 0;
} g;

Color Rgb(unsigned value) { return Color(255, (value >> 16) & 255, (value >> 8) & 255, value & 255); }
REAL Px(REAL value) { return value * g.scale; }

void Rounded(GraphicsPath &path, RectF r, REAL radius)
{
    const REAL d = radius * 2;
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

std::wstring Value()
{
    wchar_t buffer[128] = L"";
    GetWindowTextW(g.edit, buffer, ARRAYSIZE(buffer));
    std::wstring value = buffer;
    SecureZeroMemory(buffer, sizeof(buffer));
    return value;
}

bool Complete(const std::wstring &value)
{
    if (g.mode != MODE_PIN)
        return !value.empty();
    return value.size() == 4 && value.find_first_not_of(L"0123456789") == std::wstring::npos;
}

// The same measures as the Linux dialog: 36 px side margins, 12 px spacing,
// a 268 px wide entry and two buttons below it.
void Layout()
{
    // Like the Linux dialog, grow sideways for a longer line before wrapping.
    REAL inner = Px(268);
    const REAL left = Px(36);
    HDC screen = GetDC(nullptr);
    REAL text_height = Px(20);
    {
        Graphics graphics(screen);
        graphics.SetPageUnit(UnitPixel);
        Font font(L"Segoe UI", Px(15), FontStyleRegular, UnitPixel);
        StringFormat format;
        format.SetAlignment(StringAlignmentCenter);
        RectF box;
        graphics.MeasureString(g.text.c_str(), -1, &font, PointF(0, 0), &format, &box);
        inner = min(Px(420), max(inner, box.Width + Px(4)));
        graphics.MeasureString(g.text.c_str(), -1, &font, RectF(0, 0, inner, 1000), &format, &box);
        text_height = max(text_height, box.Height + 2);
    }
    ReleaseDC(nullptr, screen);
    REAL y = Px(26);
    g.logo = RectF(left + (inner - Px(60)) / 2, y, Px(60), Px(47));
    y += Px(47 + 12);
    g.heading = RectF(left, y, inner, Px(34));
    y += Px(34 + 12);

    g.message = RectF(left, y, inner, text_height);
    y += text_height + Px(12);

    g.entry = RectF();
    if (g.mode == MODE_PIN) {
        g.entry = RectF(left + (inner - Px(268)) / 2, y, Px(268), Px(78));
        y += Px(78 + 12 + 4);
    } else if (g.mode == MODE_ENTRY) {
        g.entry = RectF(left, y, inner, Px(44));
        y += Px(44 + 12 + 4);
    }
    y += Px(4);
    g.buttons = RectF(left, y, inner, Px(42));
    g.width = int(inner + 2 * left + 0.5f);
    g.height = int(y + Px(42 + 30) + 0.5f);
}

void PaintWindow(HDC target)
{
    Bitmap buffer(g.width, g.height, PixelFormat32bppPARGB);
    Graphics p(&buffer);
    p.SetSmoothingMode(SmoothingModeAntiAlias);
    p.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    p.Clear(Rgb(0x202024));

    // A screen with the AirPlay triangle.
    {
        const REAL x = g.logo.X, y = g.logo.Y;
        GraphicsPath screen;
        Rounded(screen, RectF(x + Px(3), y + Px(3), Px(54), Px(34)), Px(5));
        Pen outline(Rgb(0x65b2ff), Px(3));
        p.DrawPath(&outline, &screen);
        const PointF triangle[] = { { x + Px(30), y + Px(23) }, { x + Px(9), y + Px(46) }, { x + Px(51), y + Px(46) } };
        SolidBrush blue(Rgb(0x65b2ff));
        Pen gap(Rgb(0x202024), Px(2));
        p.FillPolygon(&blue, triangle, 3);
        p.DrawPolygon(&gap, triangle, 3);
    }

    StringFormat centered;
    centered.SetAlignment(StringAlignmentCenter);
    centered.SetLineAlignment(StringAlignmentCenter);
    Font heading(L"Segoe UI Semibold", Px(25), FontStyleRegular, UnitPixel);
    SolidBrush bright(Rgb(0xf6f6f8)), soft(Rgb(0xc8c8cf));
    p.DrawString(g.mode == MODE_ERROR ? L"AirPlay pairing" : L"AirPlay 2", -1, &heading, g.heading, &centered, &bright);
    Font body(L"Segoe UI", Px(15), FontStyleRegular, UnitPixel);
    p.DrawString(g.text.c_str(), -1, &body, g.message, &centered, &soft);

    if (g.mode == MODE_PIN) {
        // Four cells. Entered digits show as dots, never as numbers.
        const size_t length = Value().size();
        const bool focused = GetFocus() == g.edit;
        for (size_t i = 0; i < 4; i++) {
            const RectF cell(g.entry.X + Px(3 + 68 * REAL(i)), g.entry.Y + Px(4), Px(58), Px(70));
            const bool active = focused && i == min<size_t>(length, 3);
            GraphicsPath path;
            Rounded(path, cell, Px(13));
            SolidBrush fill(Rgb(0x303035));
            Pen border(active ? Rgb(0x62afff) : Rgb(0x535359), Px(active ? 2.5f : 1));
            p.FillPath(&fill, &path);
            p.DrawPath(&border, &path);
            const REAL cx = cell.X + cell.Width / 2, cy = cell.Y + cell.Height / 2;
            if (i < length) {
                SolidBrush white(Rgb(0xffffff));
                p.FillEllipse(&white, cx - Px(7), cy - Px(7), Px(14), Px(14));
            } else if (active) {
                SolidBrush caret(Rgb(0x62afff));
                p.FillRectangle(&caret, cx - Px(1), g.entry.Y + Px(25), Px(2), Px(28));
            }
        }
    } else if (g.mode == MODE_ENTRY) {
        GraphicsPath path;
        Rounded(path, g.entry, Px(11));
        SolidBrush fill(Rgb(0x303035));
        const bool focused = GetFocus() == g.edit;
        Pen border(focused ? Rgb(0x62afff) : Rgb(0x535359), Px(focused ? 2.5f : 1));
        p.FillPath(&fill, &path);
        p.DrawPath(&border, &path);
    }

    Graphics screen(target);
    screen.SetPageUnit(UnitPixel);
    screen.DrawImage(&buffer, Rect(0, 0, g.width, g.height), 0, 0, g.width, g.height, UnitPixel);
}

void PaintButton(const DRAWITEMSTRUCT *item)
{
    const int w = item->rcItem.right - item->rcItem.left, h = item->rcItem.bottom - item->rcItem.top;
    Bitmap buffer(w, h, PixelFormat32bppPARGB);
    Graphics p(&buffer);
    p.SetSmoothingMode(SmoothingModeAntiAlias);
    p.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    p.Clear(Rgb(0x202024));

    const bool primary = item->CtlID == IDOK;
    const bool disabled = item->itemState & ODS_DISABLED;
    const bool pressed = item->itemState & ODS_SELECTED;
    unsigned fill = primary ? (disabled ? 0x29445e : pressed ? 0x218bff : 0x007aff)
                            : (pressed ? 0x54545a : 0x414146);
    GraphicsPath path;
    Rounded(path, RectF(Px(1), Px(1), w - Px(2), h - Px(2)), Px(11));
    SolidBrush background(Rgb(fill));
    p.FillPath(&background, &path);
    if (item->itemState & ODS_FOCUS) {
        Pen ring(Rgb(0x89c4ff), Px(2));
        p.DrawPath(&ring, &path);
    }
    wchar_t label[64] = L"";
    GetWindowTextW(item->hwndItem, label, ARRAYSIZE(label));
    Font font(primary ? L"Segoe UI Semibold" : L"Segoe UI", Px(15), FontStyleRegular, UnitPixel);
    StringFormat centered;
    centered.SetAlignment(StringAlignmentCenter);
    centered.SetLineAlignment(StringAlignmentCenter);
    SolidBrush text(disabled ? Rgb(0x9daebf) : Rgb(0xffffff));
    p.DrawString(label, -1, &font, RectF(0, 0, REAL(w), REAL(h)), &centered, &text);

    Graphics screen(item->hDC);
    screen.SetPageUnit(UnitPixel);
    screen.DrawImage(&buffer, Rect(item->rcItem.left, item->rcItem.top, w, h), 0, 0, w, h, UnitPixel);
}

HWND Child(const wchar_t *type, const wchar_t *text, DWORD style, RectF r, int id)
{
    return CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, int(r.X), int(r.Y),
                           int(r.Width), int(r.Height), g.window, (HMENU)(INT_PTR)id,
                           GetModuleHandleW(nullptr), nullptr);
}

void CreateControls()
{
    // The label and, for the code, the editor are real controls placed out of
    // sight, so the keyboard, paste and screen readers work as usual. The
    // window paints what is seen.
    Child(L"STATIC", g.text.c_str(), SS_NOPREFIX, RectF(-400, -400, 10, 10), ID_LABEL);
    if (g.mode == MODE_PIN) {
        g.edit = Child(L"EDIT", L"", WS_TABSTOP | ES_NUMBER | ES_PASSWORD, RectF(-400, -200, 40, 20), ID_VALUE);
        SendMessageW(g.edit, EM_SETLIMITTEXT, 4, 0);
    } else if (g.mode == MODE_ENTRY) {
        g.font = CreateFontW(-int(Px(16)), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, 0, L"Segoe UI");
        const RectF inside(g.entry.X + Px(12), g.entry.Y + Px(11), g.entry.Width - Px(24), Px(22));
        g.edit = Child(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, inside, ID_VALUE);
        SendMessageW(g.edit, WM_SETFONT, (WPARAM)g.font, FALSE);
        SendMessageW(g.edit, EM_SETLIMITTEXT, 127, 0);
    }
    const REAL gap = Px(12), half = (g.buttons.Width - gap) / 2;
    if (g.mode == MODE_ERROR) {
        g.pair = Child(L"BUTTON", g.ok.c_str(), WS_TABSTOP | BS_OWNERDRAW,
                       RectF(g.buttons.X + (g.buttons.Width - half) / 2, g.buttons.Y, half, g.buttons.Height), IDOK);
    } else {
        Child(L"BUTTON", g.cancel.c_str(), WS_TABSTOP | BS_OWNERDRAW,
              RectF(g.buttons.X, g.buttons.Y, half, g.buttons.Height), IDCANCEL);
        g.pair = Child(L"BUTTON", g.ok.c_str(), WS_TABSTOP | BS_OWNERDRAW,
                       RectF(g.buttons.X + half + gap, g.buttons.Y, half, g.buttons.Height), IDOK);
        EnableWindow(g.pair, FALSE);
    }
}

LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        PaintWindow(BeginPaint(window, &paint));
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DRAWITEM:
        PaintButton((const DRAWITEMSTRUCT *)lparam);
        return TRUE;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wparam, RGB(0xf6, 0xf6, 0xf8));
        SetBkColor((HDC)wparam, RGB(0x30, 0x30, 0x35));
        return (LRESULT)g.field;
    case WM_LBUTTONDOWN:
    case WM_SETFOCUS:
        SetFocus(g.edit ? g.edit : g.pair);
        return 0;
    case WM_TIMER:
        DestroyWindow(window);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == ID_VALUE) {
            if (HIWORD(wparam) == EN_CHANGE) {
                std::wstring value = Value();
                if (g.mode == MODE_PIN && value.find_first_not_of(L"0123456789") != std::wstring::npos) {
                    // Pasted text may hold other characters. Keep the digits.
                    value.erase(std::remove_if(value.begin(), value.end(),
                                               [](wchar_t c) { return c < L'0' || c > L'9'; }), value.end());
                    SetWindowTextW(g.edit, value.c_str());
                    SendMessageW(g.edit, EM_SETSEL, value.size(), value.size());
                    return 0;
                }
                EnableWindow(g.pair, Complete(value));
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (LOWORD(wparam) == IDOK) {
            if (g.mode != MODE_ERROR) {
                g.value = Value();
                if (!Complete(g.value))
                    return 0;
            }
            g.accepted = true;
            DestroyWindow(window);
            return 0;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            DestroyWindow(window);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool Show()
{
    SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    g.scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, screen);
    Layout();
    g.field = CreateSolidBrush(RGB(0x30, 0x30, 0x35));

    WNDCLASSW type = {};
    type.lpfnWndProc = Proc;
    type.hInstance = GetModuleHandleW(nullptr);
    type.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    type.lpszClassName = L"VLCCraftAirPlayDialog";
    if (!RegisterClassW(&type))
        return false;
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU, extended = WS_EX_TOPMOST | WS_EX_DLGMODALFRAME;
    RECT frame = { 0, 0, g.width, g.height };
    AdjustWindowRectEx(&frame, style, FALSE, extended);
    RECT area;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const int w = frame.right - frame.left, h = frame.bottom - frame.top;
    g.window = CreateWindowExW(extended, type.lpszClassName, g.title.c_str(), style,
                               area.left + (area.right - area.left - w) / 2,
                               area.top + (area.bottom - area.top - h) / 2, w, h,
                               nullptr, nullptr, type.hInstance, nullptr);
    if (!g.window)
        return false;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(g.window, 20 /* dark title bar */, &dark, sizeof(dark));
    CreateControls();
    if (g.timeout)
        SetTimer(g.window, 1, g.timeout * 1000, nullptr);
    ShowWindow(g.window, SW_SHOW);
    SetForegroundWindow(g.window);
    SetFocus(g.edit ? g.edit : g.pair);

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (IsDialogMessageW(g.window, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (g.font)
        DeleteObject(g.font);
    DeleteObject(g.field);
    return g.accepted;
}

const wchar_t *Option(const wchar_t *arg, const wchar_t *name)
{
    const size_t n = wcslen(name);
    return wcsncmp(arg, name, n) ? nullptr : arg + n;
}

} // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; i++) {
        const wchar_t *value;
        if (!wcscmp(argv[i], L"--entry"))
            g.mode = MODE_ENTRY;
        else if (!wcscmp(argv[i], L"--error"))
            g.mode = MODE_ERROR;
        else if ((value = Option(argv[i], L"--title=")))
            g.title = value;
        else if ((value = Option(argv[i], L"--text=")))
            g.text = value;
        else if ((value = Option(argv[i], L"--ok-label=")))
            g.ok = value;
        else if ((value = Option(argv[i], L"--cancel-label=")))
            g.cancel = value;
        else if ((value = Option(argv[i], L"--timeout=")))
            g.timeout = min(3600ul, wcstoul(value, nullptr, 10));
        else if (wcscmp(argv[i], L"--hide-text") && wcscmp(argv[i], L"--no-markup"))
            return 2;
    }
    if (g.ok.empty())
        g.ok = g.mode == MODE_ERROR ? L"OK" : L"Pair";

    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &input, nullptr) != Ok)
        return 1;
    const bool accepted = Show();
    GdiplusShutdown(token);
    if (!accepted)
        return 1;
    if (g.mode == MODE_ERROR)
        return 0;

    char out[128 * 4 + 2];
    int n = WideCharToMultiByte(CP_UTF8, 0, g.value.c_str(), -1, out, sizeof(out) - 1, nullptr, nullptr);
    SecureZeroMemory(&g.value[0], g.value.size() * sizeof(wchar_t));
    if (n <= 0)
        return 1;
    out[n - 1] = '\n';
    DWORD written = 0;
    const BOOL ok = WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), out, DWORD(n), &written, nullptr)
                 && written == DWORD(n);
    SecureZeroMemory(out, sizeof(out));
    return ok ? 0 : 1;
}

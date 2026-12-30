// What Win32 only offers through a window procedure or COM: the frame without a title bar, files
// dropped on the window, and handing files over to a Bloodypad that is already open. The rest of
// the app is Blood.
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern void *ui_win_hwnd_for_host(uint64_t host);

enum { EV_CLOSE = 1, EV_SETTINGS = 2, EV_ACTIVE = 4, EV_INACTIVE = 8 };
enum { MAX_RECTS = 80, STRIP = 40, BUTTONS = 138 };

static HWND window;
static HWND inbox;
static uint32_t events;
static RECT client_rects[MAX_RECTS]; // the parts of the title strip that take clicks
static int client_count;
static int held; // there is unsaved work

// Paths waiting for the app, as UTF-8 with a newline after each.
static char *waiting;
static size_t waiting_len;

static void add_waiting(const char *text, size_t n) {
    char *grown = realloc(waiting, waiting_len + n + 1);
    if (!grown) return;
    waiting = grown;
    memcpy(waiting + waiting_len, text, n);
    waiting_len += n;
}

static float scale_of(HWND hwnd) { return (float)GetDpiForWindow(hwnd) / 96.0f; }

static LRESULT hit(HWND hwnd, LPARAM lp) {
    POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    RECT r;
    ScreenToClient(hwnd, &p);
    GetClientRect(hwnd, &r);
    float scale = scale_of(hwnd);
    if (!IsZoomed(hwnd)) {
        int edge = (int)(6.0f * scale);
        int left = p.x < edge, right = p.x >= r.right - edge;
        int top = p.y < edge / 2 + 1, bottom = p.y >= r.bottom - edge;
        if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
        if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
    }
    if (p.y >= (int)(STRIP * scale) || p.x >= r.right - (int)(BUTTONS * scale)) return HTCLIENT;
    POINT at = { (int)(p.x / scale), (int)(p.y / scale) };
    for (int i = 0; i < client_count; i++) if (PtInRect(&client_rects[i], at)) return HTCLIENT;
    return HTCAPTION;
}

static LRESULT CALLBACK frame(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    (void)ref;
    switch (msg) {
        case WM_NCCALCSIZE:
            if (!wp) break;
            if (IsZoomed(hwnd)) {
                // A maximized window hangs over the monitor edge by its frame; pull it back in.
                UINT dpi = GetDpiForWindow(hwnd);
                int x = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                int y = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                RECT *r = &((NCCALCSIZE_PARAMS *)lp)->rgrc[0];
                r->left += x; r->right -= x; r->top += y; r->bottom -= y;
            }
            return 0;
        case WM_NCHITTEST:
            return hit(hwnd, lp);
        case WM_NCACTIVATE:
            return DefWindowProcW(hwnd, msg, wp, -1);
        case WM_CLOSE:
            // The app asks about unsaved work first.
            events |= EV_CLOSE;
            return 0;
        case WM_QUERYENDSESSION:
            // Without this, Windows shows the reason given in pad_hold but closes the app anyway.
            if (held) return FALSE;
            break;
        case WM_SETTINGCHANGE:
            events |= EV_SETTINGS;
            break;
        case WM_ACTIVATE:
            events |= LOWORD(wp) == WA_INACTIVE ? EV_INACTIVE : EV_ACTIVE;
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, frame, id);
            window = NULL;
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// Files dragged over the window

static LONG drag_refs = 1;
static int drag_over;
static float drag_x, drag_y;
static int drag_files;

static HRESULT STDMETHODCALLTYPE drag_query(IDropTarget *self, REFIID iid, void **out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IDropTarget)) {
        *out = self;
        InterlockedIncrement(&drag_refs);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE drag_add(IDropTarget *self) { (void)self; return (ULONG)InterlockedIncrement(&drag_refs); }
static ULONG STDMETHODCALLTYPE drag_release(IDropTarget *self) { (void)self; return (ULONG)InterlockedDecrement(&drag_refs); }

static FORMATETC file_format = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };

static void drag_at(POINTL at) {
    POINT p = { at.x, at.y };
    if (!window) return;
    ScreenToClient(window, &p);
    drag_x = (float)p.x / scale_of(window);
    drag_y = (float)p.y / scale_of(window);
}

// What to do with the files, out of what the program they come from allows.
static DWORD drag_effect(DWORD allowed) {
    if (!drag_files) return DROPEFFECT_NONE;
    return allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : allowed & DROPEFFECT_LINK;
}

static HRESULT STDMETHODCALLTYPE drag_enter(IDropTarget *self, IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    (void)self; (void)keys;
    drag_files = IDataObject_QueryGetData(data, &file_format) == S_OK;
    drag_over = drag_files;
    drag_at(at);
    *effect = drag_effect(*effect);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE drag_move(IDropTarget *self, DWORD keys, POINTL at, DWORD *effect) {
    (void)self; (void)keys;
    drag_at(at);
    *effect = drag_effect(*effect);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE drag_leave(IDropTarget *self) { (void)self; drag_over = 0; return S_OK; }
static HRESULT STDMETHODCALLTYPE drag_drop(IDropTarget *self, IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    (void)self; (void)keys;
    STGMEDIUM got;
    DWORD done = drag_effect(*effect);
    drag_over = 0;
    drag_at(at);
    *effect = DROPEFFECT_NONE;
    if (IDataObject_GetData(data, &file_format, &got) != S_OK) return S_OK;
    HDROP drop = (HDROP)got.hGlobal;
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
    for (UINT i = 0; i < count; i++) {
        UINT n = DragQueryFileW(drop, i, NULL, 0);
        WCHAR *wide = malloc((n + 1) * sizeof *wide);
        char *text = malloc((size_t)n * 3 + 2);
        if (wide && text && DragQueryFileW(drop, i, wide, n + 1)) {
            int len = WideCharToMultiByte(CP_UTF8, 0, wide, (int)n, text, (int)n * 3 + 1, NULL, NULL);
            text[len] = '\n';
            add_waiting(text, (size_t)len + 1);
        }
        free(wide);
        free(text);
    }
    ReleaseStgMedium(&got);
    if (window) SetForegroundWindow(window);
    *effect = done;
    return S_OK;
}

static IDropTargetVtbl drag_table = { drag_query, drag_add, drag_release, drag_enter, drag_move, drag_leave, drag_drop };
static IDropTarget drag_target = { &drag_table };

// One window for everything

static const WCHAR INBOX[] = L"BloodypadInbox";

static LRESULT CALLBACK receive(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COPYDATA) {
        COPYDATASTRUCT *got = (COPYDATASTRUCT *)lp;
        if (got->dwData != 0xB100D) return 0;
        add_waiting(got->lpData, got->cbData);
        if (window) {
            if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
        }
        return 1;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Gives `paths` to the Bloodypad that is already open and returns 1, or becomes that one and returns 0.
int32_t pad_claim(const uint8_t *paths, uint64_t n) {
    CreateMutexW(NULL, FALSE, L"Local\\BloodypadOne");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        for (int tries = 0; tries < 40; tries++) {
            HWND other = FindWindowExW(HWND_MESSAGE, NULL, INBOX, NULL);
            if (other) {
                DWORD process = 0;
                DWORD_PTR taken = 0;
                COPYDATASTRUCT send = { 0xB100D, (DWORD)n, (void *)paths };
                GetWindowThreadProcessId(other, &process);
                AllowSetForegroundWindow(process);
                if (SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&send, SMTO_ABORTIFHUNG, 3000, &taken) && taken) return 1;
                break;
            }
            Sleep(25);
        }
    }
    WNDCLASSW c = { .lpfnWndProc = receive, .hInstance = GetModuleHandleW(NULL), .lpszClassName = INBOX };
    RegisterClassW(&c);
    inbox = CreateWindowExW(0, INBOX, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, c.hInstance, NULL);
    return 0;
}

int32_t pad_frame(uint64_t host, int32_t w, int32_t h, int32_t dark) {
    window = (HWND)ui_win_hwnd_for_host(host);
    if (!window || !SetWindowSubclass(window, frame, 1, 0)) return 0;
    HINSTANCE self = GetModuleHandleW(NULL);
    for (int i = 0; i < 2; i++) {
        int side = GetSystemMetrics(i ? SM_CXICON : SM_CXSMICON);
        HANDLE icon = LoadImageW(self, MAKEINTRESOURCEW(1), IMAGE_ICON, side, side, 0);
        if (icon) SendMessageW(window, WM_SETICON, i ? ICON_BIG : ICON_SMALL, (LPARAM)icon);
    }
    BOOL use = dark;
    DwmSetWindowAttribute(window, 20, &use, sizeof use); // DWMWA_USE_IMMERSIVE_DARK_MODE
    MARGINS shadow = { 0, 0, 0, 1 };
    DwmExtendFrameIntoClientArea(window, &shadow);
    float scale = scale_of(window);
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
    int room_w = mi.rcWork.right - mi.rcWork.left, room_h = mi.rcWork.bottom - mi.rcWork.top;
    int pw = min((int)(w * scale), room_w), ph = min((int)(h * scale), room_h);
    SetWindowPos(window, NULL, mi.rcWork.left + (room_w - pw) / 2, mi.rcWork.top + (room_h - ph) / 2, pw, ph,
        SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    if (SUCCEEDED(OleInitialize(NULL))) RegisterDragDrop(window, &drag_target);
    return 1;
}

void pad_unframe(void) {
    if (window) RevokeDragDrop(window);
}

// Tells the frame which parts of the title strip are controls: x, y, width and height of each, in points.
void pad_controls(const float *xywh, int32_t count) {
    client_count = min(count, MAX_RECTS);
    for (int i = 0; i < client_count; i++) {
        const float *r = xywh + i * 4;
        SetRect(&client_rects[i], (int)r[0], (int)r[1], (int)(r[0] + r[2]), (int)(r[1] + r[3]));
    }
}

// 0 minimizes, 1 toggles maximized.
void pad_window(int32_t action) {
    if (window) ShowWindow(window, action == 0 ? SW_MINIMIZE : IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
}

int32_t pad_maximized(void) { return window && IsZoomed(window); }

// What happened to the window since the last call.
uint32_t pad_events(void) {
    uint32_t got = events;
    events = 0;
    return got;
}

// Moves the waiting paths into `out` and returns their length; 0 when there are none.
uint64_t pad_take(uint8_t *out, uint64_t cap) {
    if (waiting_len == 0 || waiting_len > cap) return waiting_len;
    uint64_t n = waiting_len;
    memcpy(out, waiting, n);
    free(waiting);
    waiting = NULL;
    waiting_len = 0;
    return n;
}

int32_t pad_drag(float *x, float *y) {
    *x = drag_x;
    *y = drag_y;
    return drag_over;
}

// 1 when Windows apps are set to dark.
int32_t pad_dark(void) {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
    return light == 0;
}

// 1 when Windows is set to show animations.
int32_t pad_motion(void) {
    BOOL on = TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0) || on;
}

// While `why` is not empty, Windows says so instead of shutting down over unsaved work.
void pad_hold(const uint8_t *why, uint64_t n) {
    WCHAR text[200];
    if (!window || held == (n > 0)) return;
    held = n > 0;
    if (!held) { ShutdownBlockReasonDestroy(window); return; }
    int len = MultiByteToWideChar(CP_UTF8, 0, (const char *)why, (int)n, text, 199);
    text[len] = 0;
    ShutdownBlockReasonCreate(window, text);
}

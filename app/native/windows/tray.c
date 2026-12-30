// The notification-area icon and its menu, the same entries as the menu bar item on macOS.
#include "win.h"

#include "../common/menu.h"

#define ICON_ID 1u

static struct {
    bool wanted; // the settings show it
    bool added;
    uint32_t flags;
    HICON picture; // the app's logo, once given
    bool menu_open;
} tray;

static NOTIFYICONDATAW icon_data(void) {
    NOTIFYICONDATAW data = { 0 };
    data.cbSize = sizeof data;
    data.hWnd = sona_message_window();
    data.uID = ICON_ID;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = SONA_WM_TRAY;
    data.hIcon = tray.picture ? tray.picture : LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    memcpy(data.szTip, L"SONA", sizeof L"SONA");
    return data;
}

static void add(void) {
    NOTIFYICONDATAW data = icon_data();
    tray.added = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
    if (tray.added) {
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }
}

void sona_tray_remove(void) {
    if (!tray.added) return;
    NOTIFYICONDATAW data = icon_data();
    Shell_NotifyIconW(NIM_DELETE, &data);
    tray.added = false;
}

void sona_tray_restore(void) {
    tray.added = false;
    if (tray.wanted) add();
}

void sona_menu(uint32_t flags) {
    tray.flags = flags;
    tray.wanted = (flags & SONA_MENU_ON) != 0;
    if (!sona_message_window()) return;
    if (tray.wanted && !tray.added) add(); // asked every turn: retried until Explorer takes it
    else if (!tray.wanted && tray.added) sona_tray_remove();
}

void sona_set_tray_icon(const uint8_t *rgba, size_t len, uint32_t size) {
    if (!size || size > 256 || len != (size_t)size * size * 4) return;
    int side = GetSystemMetrics(SM_CXSMICON);
    uint32_t to = side > 0 && side <= 256 ? (uint32_t)side : 16;
    uint8_t *scaled = malloc((size_t)to * to * 4);
    if (!scaled) return;
    sona_scale_rgba(rgba, size, size, scaled, to, to);
    HICON picture = sona_icon_of_rgba(scaled, to);
    free(scaled);
    if (!picture) return;
    HICON old = tray.picture;
    tray.picture = picture;
    if (tray.added) {
        NOTIFYICONDATAW data = icon_data();
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }
    if (old) DestroyIcon(old);
}

static void show_menu(int x, int y) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    SonaMenuItem items[SONA_MENU_CAP];
    int count = sona_menu_items(tray.flags, items);
    for (int i = 0; i < count; i++) {
        if (!items[i].label) {
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            continue;
        }
        WCHAR *label = sona_wide(items[i].label);
        if (label) AppendMenuW(menu, items[i].enabled ? MF_STRING : MF_STRING | MF_GRAYED, (UINT_PTR)items[i].id, label);
        free(label);
    }
    HWND owner = sona_message_window();
    SetForegroundWindow(owner); // so a click elsewhere closes the menu
    UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    int chosen = TrackPopupMenu(menu, align | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, x, y,
                                0, owner, NULL);
    PostMessageW(owner, WM_NULL, 0, 0);
    DestroyMenu(menu);
    for (int i = 0; chosen > 0 && i < count; i++) {
        if (items[i].id == chosen) sona_event("menu", items[i].word);
    }
}

// With NOTIFYICON_VERSION_4 the event is in the low word of `lp` and the icon's place in `wp`.
void sona_tray_message(WPARAM wp, LPARAM lp) {
    UINT what = LOWORD(lp);
    if (what != NIN_SELECT && what != NIN_KEYSELECT && what != WM_CONTEXTMENU) return;
    if (tray.menu_open) return; // Enter on the icon sends two of these
    tray.menu_open = true;
    show_menu((short)LOWORD(wp), (short)HIWORD(wp));
    tray.menu_open = false;
}

// Files dropped on the island, and files dragged out of it, as desktop_mac.m does them.
#include "win.h"

#include <math.h>
#include <shobjidl.h>
#include <stdio.h>

#define CONTENTS_MAX (1024ull * 1024 * 1024) // the largest file a program may hand over

static struct {
    HWND window; // the island, once registered
    bool accept; // the drag over it holds files
    bool over;   // an `over` was sent
    int dx;
    bool own;    // our own drag, not a drop
    IDropTargetHelper *helper; // shows the dragged files over the island
} drag;

static CLIPFORMAT descriptor_format(void) { return (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW); }
static CLIPFORMAT contents_format(void) { return (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILECONTENTS); }

static bool offers(IDataObject *data, CLIPFORMAT format) {
    FORMATETC wanted = { format, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    return IDataObject_QueryGetData(data, &wanted) == S_OK;
}

// Points right of the island's centre, which is the window's.
static int offset_of(POINTL at) {
    RECT window;
    if (!GetWindowRect(drag.window, &window)) return 0;
    UINT dpi = GetDpiForWindow(drag.window);
    float scale = dpi >= 48 ? (float)dpi / 96.0f : 1.0f;
    return (int)lroundf(((float)at.x - (float)(window.left + window.right) / 2.0f) / scale);
}

static void over(POINTL at) {
    if (!drag.accept) return;
    int dx = offset_of(at);
    if (drag.over && dx == drag.dx) return;
    drag.over = true;
    drag.dx = dx;
    char text[16];
    snprintf(text, sizeof text, "%d", dx);
    sona_event("over", text);
}

// ---- Files handed over as contents: a picture from a browser, a mail attachment ----

static bool save_stream(IStream *stream, HANDLE file) {
    uint8_t chunk[65536];
    uint64_t total = 0;
    for (;;) {
        ULONG got = 0;
        HRESULT result = IStream_Read(stream, chunk, sizeof chunk, &got);
        if (FAILED(result)) return false;
        DWORD wrote = 0;
        if (got && (!WriteFile(file, chunk, got, &wrote, NULL) || wrote != got)) return false;
        total += got;
        if (total > CONTENTS_MAX) return false;
        if (got < sizeof chunk) return true;
    }
}

static bool save_global(HGLOBAL data, uint64_t size, HANDLE file) {
    SIZE_T held = GlobalSize(data);
    const uint8_t *bytes = GlobalLock(data);
    if (!bytes) return false;
    SIZE_T len = size && size <= held ? (SIZE_T)size : held; // blocks are rounded up
    DWORD wrote = 0;
    bool ok = len <= CONTENTS_MAX && WriteFile(file, bytes, (DWORD)len, &wrote, NULL) && wrote == len;
    GlobalUnlock(data);
    return ok;
}

static bool save_one(IDataObject *data, LONG index, uint64_t size, const char *path) {
    FORMATETC wanted = { contents_format(), NULL, DVASPECT_CONTENT, index, TYMED_ISTREAM | TYMED_HGLOBAL };
    STGMEDIUM medium;
    if (FAILED(IDataObject_GetData(data, &wanted, &medium))) return false;
    WCHAR *wide = sona_shell_path(path);
    HANDLE file = wide ? CreateFileW(wide, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                       : INVALID_HANDLE_VALUE;
    bool ok = false;
    if (file != INVALID_HANDLE_VALUE) {
        if (medium.tymed == TYMED_ISTREAM) ok = save_stream(medium.pstm, file);
        else if (medium.tymed == TYMED_HGLOBAL) ok = save_global(medium.hGlobal, size, file);
        CloseHandle(file);
        if (!ok) DeleteFileW(wide);
    }
    free(wide);
    ReleaseStgMedium(&medium);
    return ok;
}

static size_t save_contents(IDataObject *data, char *paths[SONA_MAX_PATHS]) {
    FORMATETC wanted = { descriptor_format(), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM medium;
    if (FAILED(IDataObject_GetData(data, &wanted, &medium))) return 0;
    size_t count = 0, size = GlobalSize(medium.hGlobal);
    const FILEGROUPDESCRIPTORW *group = GlobalLock(medium.hGlobal);
    for (UINT i = 0; group && i < group->cItems && count < SONA_MAX_PATHS; i++) {
        if (offsetof(FILEGROUPDESCRIPTORW, fgd) + ((size_t)i + 1) * sizeof group->fgd[0] > size) break;
        const FILEDESCRIPTORW *item = &group->fgd[i];
        if ((item->dwFlags & FD_ATTRIBUTES) && (item->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        WCHAR name[MAX_PATH + 1] = { 0 };
        memcpy(name, item->cFileName, sizeof item->cFileName);
        char *utf8 = sona_utf8(name);
        char *path = utf8 ? sona_drop_path(utf8) : NULL;
        uint64_t length = item->dwFlags & FD_FILESIZE
                              ? (uint64_t)item->nFileSizeHigh << 32 | item->nFileSizeLow : 0;
        if (path && save_one(data, (LONG)i, length, path)) paths[count++] = path;
        else free(path);
        free(utf8);
    }
    if (group) GlobalUnlock(medium.hGlobal);
    ReleaseStgMedium(&medium);
    return count;
}

// ---- The drop target ----

static HRESULT STDMETHODCALLTYPE query_interface(IDropTarget *self, REFIID iid, void **out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IDropTarget)) {
        *out = self;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

// It lives as long as the program.
static ULONG STDMETHODCALLTYPE add_ref(IDropTarget *self) {
    (void)self;
    return 1;
}

static HRESULT STDMETHODCALLTYPE drag_enter(IDropTarget *self, IDataObject *data, DWORD keys, POINTL at,
                                            DWORD *effect) {
    (void)self;
    (void)keys;
    drag.accept = !drag.own && (*effect & DROPEFFECT_COPY) &&
                  (offers(data, CF_HDROP) || offers(data, descriptor_format()));
    drag.over = false;
    // Never a move, which would have the source delete the files.
    *effect = drag.accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    POINT point = { at.x, at.y };
    if (drag.helper) IDropTargetHelper_DragEnter(drag.helper, drag.window, data, &point, *effect);
    over(at);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE drag_over(IDropTarget *self, DWORD keys, POINTL at, DWORD *effect) {
    (void)self;
    (void)keys;
    *effect = drag.accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    POINT point = { at.x, at.y };
    if (drag.helper) IDropTargetHelper_DragOver(drag.helper, &point, *effect);
    over(at);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE drag_leave(IDropTarget *self) {
    (void)self;
    if (drag.helper) IDropTargetHelper_DragLeave(drag.helper);
    if (drag.over) sona_event("leave", NULL);
    drag.over = false;
    drag.accept = false;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE drop(IDropTarget *self, IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    (void)self;
    (void)keys;
    POINT point = { at.x, at.y };
    *effect = drag.accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    if (drag.helper) IDropTargetHelper_Drop(drag.helper, data, &point, *effect);
    if (!drag.accept) return S_OK;
    char dx[16];
    snprintf(dx, sizeof dx, "%d", offset_of(at));
    char *paths[SONA_MAX_PATHS];
    size_t count = 0;
    FORMATETC wanted = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM medium;
    if (SUCCEEDED(IDataObject_GetData(data, &wanted, &medium))) {
        count = sona_hdrop_paths((HDROP)medium.hGlobal, paths);
        ReleaseStgMedium(&medium);
        if (count) sona_event_paths("drop", dx, paths, count);
    }
    if (!count) {
        sona_event("drop", dx); // the drag ends now, and the files follow
        count = save_contents(data, paths);
        if (count) sona_event_paths("promised", dx, paths, count);
    }
    for (size_t i = 0; i < count; i++) free(paths[i]);
    drag.over = false;
    drag.accept = false;
    if (!count) *effect = DROPEFFECT_NONE;
    return S_OK;
}

static IDropTargetVtbl target_vtable = {
    query_interface, add_ref, add_ref, drag_enter, drag_over, drag_leave, drop,
};
static IDropTarget target = { &target_vtable };

void sona_accept_drops(uint32_t on) {
    HWND island = sona_window_island();
    if (!island || (on != 0) == (drag.window != NULL)) return;
    if (!on) {
        RevokeDragDrop(drag.window);
        drag.window = NULL;
        return;
    }
    if (!drag.helper) {
        CoCreateInstance(&CLSID_DragDropHelper, NULL, CLSCTX_INPROC_SERVER, &IID_IDropTargetHelper,
                         (void **)&drag.helper);
    }
    if (SUCCEEDED(RegisterDragDrop(island, &target))) drag.window = island;
}

void sona_drag_file(const uint8_t *path, size_t len) {
    char *name = sona_text(path, len);
    WCHAR *wide = name ? sona_shell_path(name) : NULL;
    free(name);
    IShellItem *item = NULL;
    IDataObject *data = NULL;
    HWND island = sona_window_island();
    bool held = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    DWORD effect = DROPEFFECT_NONE;
    HRESULT result = E_FAIL;
    if (wide && island && held &&
        SUCCEEDED(SHCreateItemFromParsingName(wide, NULL, &IID_IShellItem, (void **)&item)) &&
        SUCCEEDED(IShellItem_BindToHandler(item, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&data))) {
        drag.own = true;
        sona_window_own_drag(true);
        result = SHDoDragDrop(island, data, NULL, DROPEFFECT_COPY, &effect);
        sona_window_own_drag(false);
        drag.own = false;
        // The drag took the button's release, which Blood UI still waits for: it gets one away
        // from any tile.
        ReleaseCapture();
        PostMessageW(island, WM_LBUTTONUP, 0, MAKELPARAM(-1, -1));
    }
    if (data) IDataObject_Release(data);
    if (item) IShellItem_Release(item);
    free(wide);
    sona_event("dragend", result == DRAGDROP_S_DROP && effect != DROPEFFECT_NONE ? "1" : "0");
}

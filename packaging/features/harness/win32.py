"""The Win32 calls that the Windows side of the feature test makes, declared once for the harness and
its stand-ins."""
import ctypes
from ctypes import wintypes as w

LRESULT = ctypes.c_ssize_t
WNDPROC = ctypes.WINFUNCTYPE(LRESULT, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
ENUMPROC = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
shell32 = ctypes.WinDLL("shell32", use_last_error=True)
ole32 = ctypes.WinDLL("ole32")
shlwapi = ctypes.WinDLL("shlwapi")

PER_MONITOR_AWARE_V2 = -4
GWL_EXSTYLE = -20
HWND_MESSAGE, HWND_BOTTOM = -3, 1
SWP_NOSIZE, SWP_NOMOVE, SWP_NOZORDER, SWP_NOACTIVATE = 0x1, 0x2, 0x4, 0x10
WS_POPUP, WS_VISIBLE, WS_CHILD, WS_BORDER = 0x80000000, 0x10000000, 0x40000000, 0x00800000
WS_EX_TOOLWINDOW, WS_EX_NOACTIVATE = 0x80, 0x08000000
WM_DESTROY, WM_SETFOCUS, WM_CLOSE, WM_MOUSEACTIVATE, WM_WINDOWPOSCHANGING = 2, 7, 0x10, 0x21, 0x46
WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_CONTEXTMENU, WM_KEYDOWN = 0x200, 0x201, 0x202, 0x7B, 0x100
WM_MOUSEHWHEEL = 0x20E
WM_APP, MA_NOACTIVATE, MK_LBUTTON, EM_SETSEL, MN_GETHMENU = 0x8000, 3, 1, 0xB1, 0x1E1
CF_UNICODETEXT, CF_HDROP, GMEM_MOVEABLE = 13, 15, 2
SRCCOPY, CAPTUREBLT = 0x00CC0020, 0x40000000
INPUT_MOUSE, INPUT_KEYBOARD = 0, 1
MOUSEEVENTF_MOVE, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP = 0x1, 0x2, 0x4
MOUSEEVENTF_WHEEL, MOUSEEVENTF_HWHEEL = 0x800, 0x1000
KEYEVENTF_KEYUP, KEYEVENTF_UNICODE = 0x2, 0x4
MOD_ALT, MOD_CONTROL, MOD_SHIFT = 0x1, 0x2, 0x4


class WNDCLASS(ctypes.Structure):
    _fields_ = [("style", w.UINT), ("lpfnWndProc", WNDPROC), ("cbClsExtra", ctypes.c_int),
                ("cbWndExtra", ctypes.c_int), ("hInstance", w.HINSTANCE), ("hIcon", w.HICON),
                ("hCursor", w.HANDLE), ("hbrBackground", w.HBRUSH), ("lpszMenuName", w.LPCWSTR),
                ("lpszClassName", w.LPCWSTR)]


class WINDOWPOS(ctypes.Structure):
    _fields_ = [("hwnd", w.HWND), ("hwndInsertAfter", w.HWND), ("x", ctypes.c_int), ("y", ctypes.c_int),
                ("cx", ctypes.c_int), ("cy", ctypes.c_int), ("flags", w.UINT)]


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", w.LONG), ("dy", w.LONG), ("mouseData", w.DWORD), ("dwFlags", w.DWORD),
                ("time", w.DWORD), ("dwExtraInfo", ctypes.c_size_t)]


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [("wVk", w.WORD), ("wScan", w.WORD), ("dwFlags", w.DWORD), ("time", w.DWORD),
                ("dwExtraInfo", ctypes.c_size_t)]


class INPUT(ctypes.Structure):
    class _Union(ctypes.Union):
        _fields_ = [("mi", MOUSEINPUT), ("ki", KEYBDINPUT)]

    _anonymous_ = ("u",)
    _fields_ = [("type", w.DWORD), ("u", _Union)]


class NOTIFYICONIDENTIFIER(ctypes.Structure):
    _fields_ = [("cbSize", w.DWORD), ("hWnd", w.HWND), ("uID", w.UINT), ("guidItem", ctypes.c_byte * 16)]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", w.DWORD), ("biWidth", w.LONG), ("biHeight", w.LONG), ("biPlanes", w.WORD),
                ("biBitCount", w.WORD), ("biCompression", w.DWORD), ("biSizeImage", w.DWORD),
                ("biXPelsPerMeter", w.LONG), ("biYPelsPerMeter", w.LONG), ("biClrUsed", w.DWORD),
                ("biClrImportant", w.DWORD)]


def _declare(library, name, result, *arguments):
    function = getattr(library, name)
    function.restype = result
    function.argtypes = arguments


_declare(user32, "SetProcessDpiAwarenessContext", w.BOOL, ctypes.c_ssize_t)
_declare(user32, "GetSystemMetrics", ctypes.c_int, ctypes.c_int)
_declare(user32, "GetDpiForSystem", w.UINT)
_declare(user32, "SetCursorPos", w.BOOL, ctypes.c_int, ctypes.c_int)
_declare(user32, "GetCursorPos", w.BOOL, ctypes.POINTER(w.POINT))
_declare(user32, "SendInput", w.UINT, w.UINT, ctypes.POINTER(INPUT), ctypes.c_int)
_declare(user32, "MapVirtualKeyW", w.UINT, w.UINT, w.UINT)
_declare(user32, "EnumWindows", w.BOOL, ENUMPROC, w.LPARAM)
_declare(user32, "EnumChildWindows", w.BOOL, w.HWND, ENUMPROC, w.LPARAM)
_declare(user32, "FindWindowW", w.HWND, w.LPCWSTR, w.LPCWSTR)
_declare(user32, "GetWindowTextW", ctypes.c_int, w.HWND, w.LPWSTR, ctypes.c_int)
_declare(user32, "GetClassNameW", ctypes.c_int, w.HWND, w.LPWSTR, ctypes.c_int)
_declare(user32, "IsWindowVisible", w.BOOL, w.HWND)
_declare(user32, "GetWindowLongPtrW", ctypes.c_ssize_t, w.HWND, ctypes.c_int)
_declare(user32, "IsWindow", w.BOOL, w.HWND)
_declare(user32, "GetWindowThreadProcessId", w.DWORD, w.HWND, ctypes.POINTER(w.DWORD))
_declare(user32, "GetClientRect", w.BOOL, w.HWND, ctypes.POINTER(w.RECT))
_declare(user32, "GetWindowRect", w.BOOL, w.HWND, ctypes.POINTER(w.RECT))
_declare(user32, "ClientToScreen", w.BOOL, w.HWND, ctypes.POINTER(w.POINT))
_declare(user32, "ScreenToClient", w.BOOL, w.HWND, ctypes.POINTER(w.POINT))
_declare(user32, "PostMessageW", w.BOOL, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
_declare(user32, "SendMessageW", LRESULT, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
_declare(user32, "SetForegroundWindow", w.BOOL, w.HWND)
_declare(user32, "GetForegroundWindow", w.HWND)
_declare(user32, "AllowSetForegroundWindow", w.BOOL, w.DWORD)
_declare(user32, "SetFocus", w.HWND, w.HWND)
_declare(user32, "SetCapture", w.HWND, w.HWND)
_declare(user32, "ReleaseCapture", w.BOOL)
_declare(user32, "RegisterClassW", w.ATOM, ctypes.POINTER(WNDCLASS))
_declare(user32, "CreateWindowExW", w.HWND, w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD, ctypes.c_int, ctypes.c_int,
         ctypes.c_int, ctypes.c_int, w.HWND, w.HMENU, w.HINSTANCE, w.LPVOID)
_declare(user32, "DestroyWindow", w.BOOL, w.HWND)
_declare(user32, "SetWindowPos", w.BOOL, w.HWND, w.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
         w.UINT)
_declare(user32, "DefWindowProcW", LRESULT, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
_declare(user32, "GetMessageW", w.BOOL, ctypes.POINTER(w.MSG), w.HWND, w.UINT, w.UINT)
_declare(user32, "TranslateMessage", w.BOOL, ctypes.POINTER(w.MSG))
_declare(user32, "DispatchMessageW", LRESULT, ctypes.POINTER(w.MSG))
_declare(user32, "PostQuitMessage", None, ctypes.c_int)
_declare(user32, "GetMenuItemCount", ctypes.c_int, w.HMENU)
_declare(user32, "GetMenuStringW", ctypes.c_int, w.HMENU, w.UINT, w.LPWSTR, ctypes.c_int, w.UINT)
_declare(user32, "GetMenuItemRect", w.BOOL, w.HWND, w.HMENU, w.UINT, ctypes.POINTER(w.RECT))
_declare(user32, "GetDC", w.HDC, w.HWND)
_declare(user32, "ReleaseDC", ctypes.c_int, w.HWND, w.HDC)
_declare(user32, "OpenClipboard", w.BOOL, w.HWND)
_declare(user32, "CloseClipboard", w.BOOL)
_declare(user32, "EmptyClipboard", w.BOOL)
_declare(user32, "SetClipboardData", w.HANDLE, w.UINT, w.HANDLE)
_declare(user32, "GetClipboardData", w.HANDLE, w.UINT)
_declare(user32, "RegisterClipboardFormatW", w.UINT, w.LPCWSTR)
_declare(gdi32, "CreateCompatibleDC", w.HDC, w.HDC)
_declare(gdi32, "CreateDIBSection", w.HBITMAP, w.HDC, ctypes.POINTER(BITMAPINFOHEADER), w.UINT,
         ctypes.POINTER(ctypes.c_void_p), w.HANDLE, w.DWORD)
_declare(gdi32, "SelectObject", w.HGDIOBJ, w.HDC, w.HGDIOBJ)
_declare(gdi32, "BitBlt", w.BOOL, w.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, w.HDC,
         ctypes.c_int, ctypes.c_int, w.DWORD)
_declare(gdi32, "GdiFlush", w.BOOL)
_declare(gdi32, "DeleteObject", w.BOOL, w.HGDIOBJ)
_declare(gdi32, "DeleteDC", w.BOOL, w.HDC)
_declare(gdi32, "CreateSolidBrush", w.HBRUSH, w.DWORD)
_declare(kernel32, "GetModuleHandleW", w.HMODULE, w.LPCWSTR)
_declare(kernel32, "GlobalAlloc", w.HGLOBAL, w.UINT, ctypes.c_size_t)
_declare(kernel32, "GlobalLock", ctypes.c_void_p, w.HGLOBAL)
_declare(kernel32, "GlobalUnlock", w.BOOL, w.HGLOBAL)
_declare(kernel32, "GlobalSize", ctypes.c_size_t, w.HGLOBAL)
_declare(shell32, "DragQueryFileW", w.UINT, w.HANDLE, w.UINT, w.LPWSTR, w.UINT)
_declare(shell32, "Shell_NotifyIconGetRect", ctypes.c_long, ctypes.POINTER(NOTIFYICONIDENTIFIER),
         ctypes.POINTER(w.RECT))
_declare(shell32, "SHParseDisplayName", ctypes.c_long, w.LPCWSTR, w.LPVOID, ctypes.POINTER(ctypes.c_void_p),
         w.ULONG, ctypes.POINTER(w.ULONG))
_declare(shell32, "SHBindToParent", ctypes.c_long, ctypes.c_void_p, ctypes.c_void_p,
         ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_void_p))
_declare(shlwapi, "AssocQueryStringW", ctypes.c_long, w.DWORD, ctypes.c_int, w.LPCWSTR, w.LPCWSTR, w.LPWSTR,
         ctypes.POINTER(w.DWORD))
_declare(ole32, "OleInitialize", ctypes.c_long, w.LPVOID)
_declare(ole32, "DoDragDrop", ctypes.c_long, ctypes.c_void_p, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD))
_declare(ole32, "RegisterDragDrop", ctypes.c_long, w.HWND, ctypes.c_void_p)
_declare(ole32, "ReleaseStgMedium", None, ctypes.c_void_p)


def window_text(window):
    text = ctypes.create_unicode_buffer(256)
    user32.GetWindowTextW(window, text, len(text))
    return text.value


def class_name(window):
    name = ctypes.create_unicode_buffer(256)
    user32.GetClassNameW(window, name, len(name))
    return name.value


def process_of(window):
    process = w.DWORD()
    user32.GetWindowThreadProcessId(window, ctypes.byref(process))
    return process.value


def top_windows():
    """The visible top-level windows."""
    found = []

    def visit(window, _):
        if user32.IsWindowVisible(window):
            found.append(window)
        return True

    user32.EnumWindows(ENUMPROC(visit), 0)
    return found


def children(parent):
    found = []

    def visit(window, _):
        found.append(window)
        return True

    user32.EnumChildWindows(parent, ENUMPROC(visit), 0)
    return found


def client_area(window):
    """The (left, top, width, height) of the window's content, in screen coordinates."""
    rect, origin = w.RECT(), w.POINT()
    if not user32.GetClientRect(window, ctypes.byref(rect)) or not user32.ClientToScreen(window, ctypes.byref(origin)):
        return None
    return origin.x, origin.y, rect.right, rect.bottom


_procedures = []  # a window class keeps calling its procedure, so it must not be collected


def make_window(title, on_message, rect, style=WS_POPUP | WS_VISIBLE, ex_style=0, colour=None):
    """A window of its own class. `on_message(window, message, wparam, lparam)` returns a result,
    or None to leave the message to Windows."""

    def procedure(window, message, wparam, lparam):
        result = on_message(window, message, wparam, lparam)
        if result is not None:
            return result
        if message == WM_DESTROY:
            user32.PostQuitMessage(0)
        return user32.DefWindowProcW(window, message, wparam, lparam)

    kind = WNDCLASS(lpfnWndProc=WNDPROC(procedure), hInstance=kernel32.GetModuleHandleW(None),
                    lpszClassName=f"feature-{len(_procedures)}-{title}",
                    hbrBackground=gdi32.CreateSolidBrush(colour) if colour is not None else 6)
    _procedures.append(kind.lpfnWndProc)
    user32.RegisterClassW(ctypes.byref(kind))
    left, top, width, height = rect
    return user32.CreateWindowExW(ex_style, kind.lpszClassName, title, style, left, top, width, height, None, None,
                                  kind.hInstance, None)


def run_messages():
    message = w.MSG()
    while user32.GetMessageW(ctypes.byref(message), None, 0, 0) > 0:
        user32.TranslateMessage(ctypes.byref(message))
        user32.DispatchMessageW(ctypes.byref(message))

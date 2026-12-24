"""A plain text window whose process asks Windows for Japanese text, so that the
IME's menu in the taskbar is read in Japanese as on a Japanese PC (the test
machine itself is set to English). Used only for the clips that open windows
from the あ menu."""
import ctypes
from ctypes import wintypes

k32, u32, g32 = ctypes.windll.kernel32, ctypes.windll.user32, ctypes.windll.gdi32
langs = ctypes.create_unicode_buffer('ja-JP\0', 8)
n = wintypes.ULONG(0)
k32.SetProcessPreferredUILanguages(0x8, langs, ctypes.byref(n))
k32.SetThreadPreferredUILanguages(0x8, langs, ctypes.byref(n))
k32.SetThreadUILanguage(0x0411)
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))

WNDPROC = ctypes.WINFUNCTYPE(ctypes.c_ssize_t, wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
u32.DefWindowProcW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
u32.DefWindowProcW.restype = ctypes.c_ssize_t
edit = None


def proc(h, msg, wp, lp):
    if msg == 0x0005 and edit:  # WM_SIZE
        u32.MoveWindow(edit, 0, 0, lp & 0xFFFF, (lp >> 16) & 0xFFFF, True)
    elif msg == 0x0007 and edit:  # WM_SETFOCUS
        u32.SetFocus(edit)
    elif msg == 0x0002:
        u32.PostQuitMessage(0)
    return u32.DefWindowProcW(h, msg, wp, lp)


class WNDCLASS(ctypes.Structure):
    _fields_ = [('style', wintypes.UINT), ('lpfnWndProc', WNDPROC), ('cbClsExtra', ctypes.c_int),
                ('cbWndExtra', ctypes.c_int), ('hInstance', wintypes.HINSTANCE), ('hIcon', wintypes.HICON),
                ('hCursor', wintypes.HANDLE), ('hbrBackground', wintypes.HBRUSH),
                ('lpszMenuName', wintypes.LPCWSTR), ('lpszClassName', wintypes.LPCWSTR)]


wp_ = WNDPROC(proc)
k32.GetModuleHandleW.restype = wintypes.HMODULE
u32.LoadCursorW.restype = wintypes.HANDLE
u32.LoadCursorW.argtypes = (wintypes.HINSTANCE, wintypes.LPVOID)
wc = WNDCLASS(0, wp_, 0, 0, k32.GetModuleHandleW(None), None, u32.LoadCursorW(None, 32512),
              ctypes.c_void_p(6), None, 'MioPromoHost')
u32.RegisterClassW(ctypes.byref(wc))
u32.CreateWindowExW.restype = wintypes.HWND
u32.CreateWindowExW.argtypes = (wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD,
                                ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                wintypes.HWND, wintypes.HMENU, wintypes.HINSTANCE, wintypes.LPVOID)
hw = u32.CreateWindowExW(0, 'MioPromoHost', 'メモ', 0x10CF0000, 150, 110, 1500, 560, None, None, wc.hInstance, None)
edit = u32.CreateWindowExW(0, 'EDIT', '', 0x50200004 | 0x0040, 0, 0, 100, 100, hw, None, wc.hInstance, None)
g32.CreateFontW.restype = ctypes.c_void_p
font = g32.CreateFontW(-74, 0, 0, 0, 400, 0, 0, 0, 128, 0, 0, 5, 0, 'Yu Gothic UI')
u32.SendMessageW(wintypes.HWND(edit), 0x0030, wintypes.WPARAM(font), 1)
r = wintypes.RECT(); u32.GetClientRect(hw, ctypes.byref(r))
u32.MoveWindow.argtypes = (wintypes.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.BOOL)
u32.MoveWindow(edit, 0, 0, r.right, r.bottom, True)
u32.SetFocus.argtypes = (wintypes.HWND,)
u32.SetFocus(edit)
msg = wintypes.MSG()
while u32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
    u32.TranslateMessage(ctypes.byref(msg))
    u32.DispatchMessageW(ctypes.byref(msg))

"""Small Windows helpers for the promo capture: keys, windows, screen, IME."""
import base64, ctypes, datetime, io, subprocess, time, winreg
from ctypes import wintypes

user32 = ctypes.WinDLL('user32', use_last_error=True)
imm32 = ctypes.WinDLL('imm32')
# Physical pixels everywhere: the screen may run at 200% so that the IME's own
# windows are drawn large and sharp, and the video does not have to enlarge them.
try:
    user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
except Exception:
    pass
ULONG_PTR = ctypes.c_size_t


def say(*a):
    print(datetime.datetime.now().strftime('%H:%M:%S'), *a, flush=True)


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [('wVk', wintypes.WORD), ('wScan', wintypes.WORD),
                ('dwFlags', wintypes.DWORD), ('time', wintypes.DWORD),
                ('dwExtraInfo', ULONG_PTR)]


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [('dx', wintypes.LONG), ('dy', wintypes.LONG),
                ('mouseData', wintypes.DWORD), ('dwFlags', wintypes.DWORD),
                ('time', wintypes.DWORD), ('dwExtraInfo', ULONG_PTR)]


class _U(ctypes.Union):
    _fields_ = [('ki', KEYBDINPUT), ('mi', MOUSEINPUT), ('pad', ctypes.c_byte * 32)]


class INPUT(ctypes.Structure):
    _anonymous_ = ('u',)
    _fields_ = [('type', wintypes.DWORD), ('u', _U)]


KEYUP = 0x0002
EXTENDED = 0x0001
VK = {'space': 0x20, 'enter': 0x0D, 'back': 0x08, 'esc': 0x1B, 'tab': 0x09,
      'ctrl': 0x11, 'shift': 0x10, 'alt': 0x12, 'kanji': 0x19, 'left': 0x25,
      'right': 0x27, 'up': 0x26, 'down': 0x28, 'end': 0x23, 'home': 0x24,
      'plus': 0xBB, 'minus': 0xBD, 'period': 0xBE, 'comma': 0xBC, 'del': 0x2E,
      'oem3': 0xC0, 'win': 0x5B, 'f6': 0x75, 'f10': 0x79, 'a': 0x41, 'c': 0x43, 'v': 0x56}
EXT_KEYS = {0x25, 0x26, 0x27, 0x28, 0x23, 0x24, 0x2E, 0x5B}


def _send(vk, up=False):
    i = INPUT(type=1)
    i.ki = KEYBDINPUT(wVk=vk, wScan=user32.MapVirtualKeyW(vk, 0),
                      dwFlags=(KEYUP if up else 0) | (EXTENDED if vk in EXT_KEYS else 0),
                      time=0, dwExtraInfo=0)
    user32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))


def vk_of(k):
    if k in VK:
        return VK[k]
    if len(k) == 1 and k.isalnum():
        return ord(k.upper())
    raise ValueError(k)


def tap(k, hold=0.03):
    v = vk_of(k)
    _send(v)
    time.sleep(hold)
    _send(v, True)


def combo(*keys):
    vs = [vk_of(k) for k in keys]
    for v in vs:
        _send(v)
        time.sleep(0.03)
    for v in reversed(vs):
        _send(v, True)
        time.sleep(0.03)


def type_keys(s, gap=0.25, log=None):
    """Types romaji one key at a time. '.' is the period key, ' ' Space."""
    for ch in s:
        k = {'.': 'period', ',': 'comma', ' ': 'space', '-': 'minus'}.get(ch, ch)
        t = time.monotonic()
        tap(k)
        if log is not None:
            log.append((t, k))
        time.sleep(gap)


def mouse_move(x, y):
    user32.SetCursorPos(int(x), int(y))


def mouse(flag):
    i = INPUT(type=0)
    i.mi = MOUSEINPUT(0, 0, 0, flag, 0, 0)
    user32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))


def wheel(notches):
    i = INPUT(type=0)
    i.mi = MOUSEINPUT(0, 0, ctypes.c_uint32(int(-120 * notches)).value, 0x0800, 0, 0)
    user32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))


def click(x, y):
    mouse_move(x, y)
    time.sleep(0.05)
    mouse(0x0002)
    time.sleep(0.05)
    mouse(0x0004)


def move_abs(x, y):
    sw, sh = user32.GetSystemMetrics(0), user32.GetSystemMetrics(1)
    i = INPUT(type=0)
    i.mi = MOUSEINPUT(int(x * 65535 / (sw - 1)), int(y * 65535 / (sh - 1)), 0, 0x0001 | 0x8000, 0, 0)
    user32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))


def drag(x0, y0, x1, y1, seconds=1.0, steps=60):
    move_abs(x0, y0)
    time.sleep(0.2)
    mouse(0x0002)
    time.sleep(0.2)
    for k in range(1, 6):            # past the drag threshold first
        move_abs(x0 - 3 * k, y0)
        time.sleep(0.02)
    for i in range(1, steps + 1):
        f = i / steps
        f = f * f * (3 - 2 * f)
        move_abs(x0 - 15 + (x1 - x0 + 15) * f, y0 + (y1 - y0) * f)
        time.sleep(seconds / steps)
    time.sleep(0.3)
    mouse(0x0004)


# ---- screen ----
class DEVMODEW(ctypes.Structure):
    _fields_ = [('dmDeviceName', wintypes.WCHAR * 32), ('dmSpecVersion', wintypes.WORD),
                ('dmDriverVersion', wintypes.WORD), ('dmSize', wintypes.WORD),
                ('dmDriverExtra', wintypes.WORD), ('dmFields', wintypes.DWORD),
                ('dmPositionX', wintypes.LONG), ('dmPositionY', wintypes.LONG),
                ('dmDisplayOrientation', wintypes.DWORD),
                ('dmDisplayFixedOutput', wintypes.DWORD), ('dmColor', ctypes.c_short),
                ('dmDuplex', ctypes.c_short), ('dmYResolution', ctypes.c_short),
                ('dmTTOption', ctypes.c_short), ('dmCollate', ctypes.c_short),
                ('dmFormName', wintypes.WCHAR * 32), ('dmLogPixels', wintypes.WORD),
                ('dmBitsPerPel', wintypes.DWORD), ('dmPelsWidth', wintypes.DWORD),
                ('dmPelsHeight', wintypes.DWORD), ('dmDisplayFlags', wintypes.DWORD),
                ('dmDisplayFrequency', wintypes.DWORD), ('dmICMMethod', wintypes.DWORD),
                ('dmICMIntent', wintypes.DWORD), ('dmMediaType', wintypes.DWORD),
                ('dmDitherType', wintypes.DWORD), ('dmReserved1', wintypes.DWORD),
                ('dmReserved2', wintypes.DWORD), ('dmPanningWidth', wintypes.DWORD),
                ('dmPanningHeight', wintypes.DWORD)]


def set_resolution(w, h):
    dm = DEVMODEW()
    dm.dmSize = ctypes.sizeof(DEVMODEW)
    modes = set()
    i = 0
    while user32.EnumDisplaySettingsW(None, i, ctypes.byref(dm)):
        modes.add((dm.dmPelsWidth, dm.dmPelsHeight))
        i += 1
    say('modes', sorted(modes)[-12:])
    user32.EnumDisplaySettingsW(None, -1, ctypes.byref(dm))
    dm.dmPelsWidth, dm.dmPelsHeight = w, h
    dm.dmFields = 0x00080000 | 0x00100000
    r = user32.ChangeDisplaySettingsW(ctypes.byref(dm), 0)
    say('resolution change', w, h, '->', r)
    return r


def screen_size():
    return user32.GetSystemMetrics(0), user32.GetSystemMetrics(1)


def dump(name, data, tag='BIN'):
    s = base64.b64encode(data).decode()
    print(f'{tag}-BEGIN {name} {len(data)}')
    for i in range(0, len(s), 4000):
        print(tag + ' ' + s[i:i + 4000])
    print(f'{tag}-END', flush=True)


def shot(name, box=None, full=False):
    from PIL import ImageGrab
    try:
        im = ImageGrab.grab(bbox=box, all_screens=True)
        if not full:
            im = im.convert('P', palette=1, colors=256)
        b = io.BytesIO()
        im.save(b, 'PNG', optimize=True)
        dump(name + '.png', b.getvalue())
    except Exception as e:
        say('no picture', name, e)


# ---- windows ----
EnumWindowsProc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)


def windows():
    out = []

    def cb(h, _):
        if user32.IsWindowVisible(h):
            n = user32.GetWindowTextLengthW(h)
            b = ctypes.create_unicode_buffer(n + 1)
            user32.GetWindowTextW(h, b, n + 1)
            c = ctypes.create_unicode_buffer(256)
            user32.GetClassNameW(h, c, 256)
            r = wintypes.RECT()
            user32.GetWindowRect(h, ctypes.byref(r))
            out.append((h, b.value, c.value, (r.left, r.top, r.right, r.bottom)))
        return True
    user32.EnumWindows(EnumWindowsProc(cb), 0)
    return out


def find(pred, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        for w in windows():
            if pred(w):
                return w
        time.sleep(0.3)
    return None


def place(h, x, y, w, hgt):
    user32.ShowWindow(h, 9)
    user32.SetWindowPos(h, 0, x, y, w, hgt, 0x0040)


def focus(h):
    user32.keybd_event(0x12, 0, 0, 0)
    user32.SetForegroundWindow(h)
    user32.keybd_event(0x12, 0, 2, 0)
    time.sleep(0.3)


def child_edit(h):
    found = []

    def cb(c, _):
        n = ctypes.create_unicode_buffer(256)
        user32.GetClassNameW(c, n, 256)
        if n.value in ('Edit', 'RichEditD2DPT', 'RICHEDIT50W'):
            found.append(c)
        return True
    user32.EnumChildWindows(h, EnumWindowsProc(cb), 0)
    return found[0] if found else None


WM_IME_CONTROL = 0x0283
IMC_GETOPENSTATUS = 0x0005
IMC_SETOPENSTATUS = 0x0006


def ime_open(hwnd, on=True):
    ime = imm32.ImmGetDefaultIMEWnd(hwnd)
    if not ime:
        return None
    user32.SendMessageW(ime, WM_IME_CONTROL, IMC_SETOPENSTATUS, 1 if on else 0)
    time.sleep(0.2)
    return user32.SendMessageW(ime, WM_IME_CONTROL, IMC_GETOPENSTATUS, 0)


def ime_status(hwnd):
    ime = imm32.ImmGetDefaultIMEWnd(hwnd)
    return user32.SendMessageW(ime, WM_IME_CONTROL, IMC_GETOPENSTATUS, 0) if ime else None


def keyboard_layout(hwnd):
    tid = user32.GetWindowThreadProcessId(hwnd, None)
    return hex(user32.GetKeyboardLayout(tid) & 0xFFFFFFFF)


# ---- recording ----
class Recorder:
    def __init__(self, path, box=None, fps=30):
        import imageio_ffmpeg
        exe = imageio_ffmpeg.get_ffmpeg_exe()
        args = [exe, '-hide_banner', '-loglevel', 'error', '-y', '-f', 'gdigrab',
                '-framerate', str(fps), '-draw_mouse', '1']
        if box:
            x0, y0, x1, y1 = box
            args += ['-offset_x', str(x0), '-offset_y', str(y0),
                     '-video_size', f'{x1 - x0}x{y1 - y0}']
        args += ['-i', 'desktop', '-c:v', 'libx264', '-preset', 'veryfast',
                 '-crf', '14', '-pix_fmt', 'yuv444p', '-g', '60', str(path)]
        self.path = path
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE)
        self.t0 = time.monotonic()
        time.sleep(1.0)

    def stop(self):
        time.sleep(0.6)
        try:
            self.p.communicate(b'q', timeout=30)
        except Exception:
            self.p.kill()
        return self.path


def tips():
    out = []
    base = r'SOFTWARE\Microsoft\CTF\TIP'
    try:
        k = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, base)
    except OSError:
        return out
    for i in range(winreg.QueryInfoKey(k)[0]):
        clsid = winreg.EnumKey(k, i)
        try:
            lp = winreg.OpenKey(k, clsid + r'\LanguageProfile\0x00000411')
        except OSError:
            continue
        for j in range(winreg.QueryInfoKey(lp)[0]):
            prof = winreg.EnumKey(lp, j)
            with winreg.OpenKey(lp, prof) as p:
                try:
                    desc = winreg.QueryValueEx(p, 'Description')[0]
                except OSError:
                    desc = ''
            out.append((clsid, prof, desc))
    return out


def install_tip(clsid, prof):
    inp = ctypes.WinDLL('input')
    s = f'0x0411:{clsid}{prof}'
    a = inp.InstallLayoutOrTip(ctypes.c_wchar_p(s), 0)
    b = inp.SetDefaultLayoutOrTip(ctypes.c_wchar_p(s), 0)
    say('InstallLayoutOrTip', s, a, 'SetDefault', b)


# ---- display scale (per monitor, applies at once like the Settings slider) ----
DPI_STEPS = [100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500]


class _Hdr(ctypes.Structure):
    _fields_ = [('type', ctypes.c_int), ('size', ctypes.c_uint32),
                ('lo', wintypes.DWORD), ('hi', wintypes.LONG), ('id', ctypes.c_uint32)]


class _DpiGet(ctypes.Structure):
    _fields_ = [('h', _Hdr), ('mn', ctypes.c_int32), ('cur', ctypes.c_int32), ('mx', ctypes.c_int32)]


class _DpiSet(ctypes.Structure):
    _fields_ = [('h', _Hdr), ('rel', ctypes.c_int32)]


def _source():
    np_, nm = ctypes.c_uint32(), ctypes.c_uint32()
    user32.GetDisplayConfigBufferSizes(2, ctypes.byref(np_), ctypes.byref(nm))
    paths = (ctypes.c_ubyte * (72 * max(1, np_.value)))()
    modes = (ctypes.c_ubyte * (64 * max(1, nm.value)))()
    r = user32.QueryDisplayConfig(2, ctypes.byref(np_), paths, ctypes.byref(nm), modes, None)
    raw = bytes(paths[:12])
    lo, hi, sid = (int.from_bytes(raw[0:4], 'little'), int.from_bytes(raw[4:8], 'little', signed=True),
                   int.from_bytes(raw[8:12], 'little'))
    return r, lo, hi, sid


def get_scale():
    r, lo, hi, sid = _source()
    g = _DpiGet(); g.h = _Hdr(-3, ctypes.sizeof(_DpiGet), lo, hi, sid)
    rr = user32.DisplayConfigGetDeviceInfo(ctypes.byref(g))
    rec = abs(g.mn)
    return dict(query=r, get=rr, min=g.mn, cur=g.cur, max=g.mx,
                now=DPI_STEPS[rec + g.cur] if 0 <= rec + g.cur < len(DPI_STEPS) else None,
                top=DPI_STEPS[rec + g.mx] if 0 <= rec + g.mx < len(DPI_STEPS) else None)


def set_scale(percent):
    info = get_scale()
    rec = abs(info['min'])
    want = DPI_STEPS.index(percent) - rec
    want = max(info['min'], min(info['max'], want))
    r, lo, hi, sid = _source()
    st = _DpiSet(); st.h = _Hdr(-4, ctypes.sizeof(_DpiSet), lo, hi, sid); st.rel = want
    rr = user32.DisplayConfigSetDeviceInfo(ctypes.byref(st))
    time.sleep(2)
    after = get_scale()
    say('scale', percent, 'set ->', rr, after)
    return after


def dpi_aware_exe(path):
    """Mark an exe (ffmpeg for gdigrab) as DPI aware, so it captures real pixels."""
    k = winreg.CreateKey(winreg.HKEY_CURRENT_USER,
                         r'Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers')
    winreg.SetValueEx(k, str(path), 0, winreg.REG_SZ, '~ HIGHDPIAWARE')

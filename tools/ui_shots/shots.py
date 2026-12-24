"""Photographs every window of mio on a test machine.

  shots.py WORKDIR LOOK PART     LOOK: light-100 dark-100 light-150 ...
PART: windows (one after the other, with made-up data), settings (every page
and what its buttons open), desk (copy shelf, menus, candidates, update window)
"""
import ctypes, datetime, hashlib, json, os, pathlib, subprocess, sys, threading, time, winreg
from ctypes import wintypes
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winput import *  # noqa

W = pathlib.Path(sys.argv[1]).resolve()
THEME, PERCENT = sys.argv[2].split('-')
PART = sys.argv[3]
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')
PROFILE = pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow/Mozc'
TOOL = str(DIR / 'mozc_tool.exe')
S = int(PERCENT) / 100
MIO_TIP = '0411:{10A67BC8-22FA-4A59-90DC-2546652C56BF}{186F700C-71CF-43FE-A00E-AACB1D9E6D3D}'


def run(*a, timeout=600):
    return subprocess.run(a, capture_output=True, timeout=timeout)


def ps(cmd):
    r = run('powershell', '-NoProfile', '-Command', cmd)
    return (r.stdout + r.stderr).decode('mbcs', 'replace').strip()


# ---- the machine: Japanese, theme, scale, nothing else on the screen ----
def prepare():
    key = r'Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key) as k:
        for n in ('AppsUseLightTheme', 'SystemUsesLightTheme'):
            winreg.SetValueEx(k, n, 0, winreg.REG_DWORD, 0 if THEME == 'dark' else 1)
    ps('Set-Culture ja-JP; Set-WinUILanguageOverride ja-JP')
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Control Panel\Desktop') as k:
        winreg.SetValueEx(k, 'PreferredUILanguages', 0, winreg.REG_MULTI_SZ, ['ja-JP'])
    os.environ['LANG'] = 'ja_JP'
    set_resolution(1920, 1080)
    set_scale(int(PERCENT))
    user32.SystemParametersInfoW(20, 0, '', 3)
    rgb = (wintypes.DWORD * 1)(0x707070 if THEME == 'dark' else 0xD8D8D8)
    user32.SetSysColors(1, (ctypes.c_int * 1)(1), rgb)
    for h, title, cls, _ in windows():
        if cls not in ('Shell_TrayWnd', 'Progman', 'WorkerW') and title:
            user32.ShowWindow(h, 6)
    time.sleep(1)


class BLOB(ctypes.Structure):
    _fields_ = [('n', wintypes.DWORD), ('p', ctypes.c_void_p)]


def seal(text):
    raw = text.encode()
    buf = ctypes.create_string_buffer(raw, len(raw))
    a, b = BLOB(len(raw), ctypes.addressof(buf)), BLOB()
    ctypes.windll.crypt32.CryptProtectData(ctypes.byref(a), None, None, None, None, 1, ctypes.byref(b))
    return b'SKYH1' + ctypes.string_at(b.p, b.n)


def month(m, k, now):
    s = f'month\t{m}\nchars\t{int(84213 * k)}\nkeys\t{int(19640 * k)}\npicks\t{int(1284 * k)}\nnotified\t1\n'
    for a, v in (('chrome.exe', 38400 if now else 30100), ('Discord.exe', 21900 if now else 30200),
                 ('Code.exe', 12700), ('notepad.exe', 6100), ('WINWORD.EXE', 3400)):
        s += f'app\t{a}\t{int(v * k)}\n'
    for a, v in (('今日', 212), ('確認', 187), ('デザイン', 164), ('明日', 139), ('動画', 121), ('変換', 98),
                 ('水脈' if now else '課題', 84), ('リリース', 73), ('授業', 66), ('更新', 58), ('北海道', 41),
                 ('プレゼンテーション資料', 22)):
        s += f'word\t{a}\t{int(v * k) + 1}\n'
    for a, v in (('とりあえず', 46), ('いい感じ', 31), ('そういえば', 19), ('ありがとうございます', 15), ('ちょっと待って', 9)):
        s += f'phrase\t{a}\t{int(v * k) + 3}\n'
    return s


def made_up_data():
    d = datetime.date.today().replace(day=1)
    p1 = (d - datetime.timedelta(days=1)).replace(day=1)
    p2 = (p1 - datetime.timedelta(days=1)).replace(day=1)
    f = lambda x: x.strftime('%Y-%m')
    (PROFILE / 'monthly_recap.dat').write_bytes(seal(month(f(d), 0.71, True)))
    (PROFILE / 'monthly_recap_prev.dat').write_bytes(seal(month(f(p1), 1.0, True)))
    (PROFILE / 'monthly_recap_archive.dat').write_bytes(seal(month(f(p1), 1.0, True) + '===\n' + month(f(p2), 0.62, False)))
    n, s = int(time.time() * 1000), ''
    for ago, k, a, t in (
            (9000, 't', 'chrome.exe', '水脈　意味'), (8800, 't', 'chrome.exe', '舟の通る道'),
            (4300, 't', 'notepad.exe', '買うもの\\n牛乳\\n卵\\n単三電池'),
            (1500, 't', 'Discord.exe', '今日の夜、新しい版を出すよ'), (1480, 'd', 'Discord.exe', '明日の夜'),
            (1470, 't', 'Discord.exe', 'ありがとう！'), (620, 't', 'chrome.exe', '＊＊＊＊＊＊＊＊'),
            (300, 't', 'Code.exe', '設定画面の余白をそろえる'), (130, 't', 'notepad.exe', '明日の会議は'),
            (120, 't', 'notepad.exe', '2時からです。'), (110, 'd', 'notepad.exe', '2時からです。'),
            (100, 't', 'notepad.exe', '3時からです。'),
            (80, 't', 'notepad.exe', '場所はいつもの部屋です。資料は前日までに送ります。もし都合が悪ければ、今日中に連絡してください。よろしくお願いします。')):
        s += f'{n - ago * 1000}\t{n - ago * 1000 + 1500}\t{k}\t{a}\t{t}\n'
    (PROFILE / 'typing_history.dat').write_bytes(seal(s))


def install():
    r = run('msiexec', '/i', str(W / 'app.msi'), '/qn', '/norestart')
    say('install exit', r.returncode, ps(f"(Get-Item '{DIR}\\mozc_server.exe').VersionInfo.FileVersion"))
    t = [x for x in tips() if x[2] == 'mio']
    if t:
        install_tip(t[0][0], t[0][1])
    PROFILE.mkdir(parents=True, exist_ok=True)
    (PROFILE / 'welcome_shown.txt').write_text('1')
    for exe in ('mozc_server.exe', 'mozc_renderer.exe'):
        subprocess.Popen([str(DIR / exe)])
    time.sleep(10)
    run('taskkill', '/f', '/im', 'mozc_server.exe'); run('taskkill', '/f', '/im', 'mozc_renderer.exe')


def config(extra):
    c = PROFILE / 'config1.db'
    c.write_bytes((c.read_bytes() if c.exists() else b'') + extra)


# ---- one window ----
def frame(h):
    r = wintypes.RECT()
    ctypes.windll.dwmapi.DwmGetWindowAttribute(wintypes.HWND(h), 9, ctypes.byref(r), ctypes.sizeof(r))
    return (max(0, r.left), max(0, r.top), min(1920, r.right), min(1080, r.bottom))


def picture(name, h=None, box=None):
    mouse_move(1918, 700)
    time.sleep(0.25)
    shot(f'{THEME}-{PERCENT}-{name}', box or (frame(h) if h else None), full=True)


SKIP = ('Shell_TrayWnd', 'Progman', 'WorkerW')
def new_window(before, timeout=15):
    return find(lambda w: w[0] not in before and w[2] not in SKIP and w[3][2] - w[3][0] > 80
                and w[3][3] - w[3][1] > 40 and w[2] != 'ConsoleWindowClass', timeout)


def now():
    return {x[0] for x in windows()}


def close_tools():
    run('taskkill', '/f', '/im', 'mozc_tool.exe')
    time.sleep(0.4)


def tool(name, *args, wait=2.0, keep=False):
    before = now()
    subprocess.Popen([TOOL, *args])
    w = new_window(before, 60)
    if not w:
        say('NO WINDOW', name, args)
        return None
    time.sleep(wait)
    picture(name, w[0])
    say('window', name, repr(w[1]), w[2], frame(w[0]))
    if not keep:
        close_tools()
    return w


def uia(h):
    from pywinauto import Desktop
    return Desktop(backend='uia').window(handle=h).wrapper_object()


def part_windows():
    made_up_data()
    w = tool('welcome', '--mode=welcome', keep=True)
    if w:
        for i in range(2, 6):
            b = [c for c in uia(w[0]).descendants(control_type='Button') if c.window_text() in ('次へ',)]
            if not b or not user32.IsWindow(w[0]):
                break
            b[0].invoke(); time.sleep(3.2)
            picture(f'welcome-{i}', w[0])
    close_tools()
    tool('recap', '--mode=monthly_recap')
    tool('recap-toast', '--mode=monthly_recap_toast')
    tool('history-off', '--mode=typing_history')
    config(bytes([0xB0, 0x44, 0x01]))
    run('taskkill', '/f', '/im', 'mozc_server.exe')
    w = tool('history', '--mode=typing_history', keep=True)
    if w:
        for b in uia(w[0]).descendants(control_type='Button'):
            if 'アプリ' in b.window_text():
                before = now(); b.click_input(); time.sleep(1.2)
                picture('history-apps', w[0]); n = new_window(before, 2)
                if n: picture('history-apps-window', n[0])
                break
    close_tools()
    tool('about', '--mode=about_dialog')
    tool('word-register', '--mode=word_register_dialog')
    tool('word-register-quick', '--mode=word_register_dialog', '--quick')
    tool('dictionary', '--mode=dictionary_tool', wait=3)
    tool('cost', '--mode=dictionary_cost_inspector')
    tool('admin', '--mode=administration_dialog')
    tool('error', '--mode=error_message_dialog', '--error_type=server_fatal', wait=3.5)
    tool('plain-toggle', '--mode=plain_mode_toggle')


def part_settings():
    made_up_data()
    w = tool('settings-00', '--mode=config_dialog', wait=4, keep=True)
    if not w:
        return
    h = w[0]
    top = uia(h)
    pages = []
    for c in top.descendants():
        try:
            if '.nav.' in c.element_info.automation_id or c.element_info.automation_id.endswith('.nav'):
                if c.element_info.control_type != 'Group' and c.window_text():
                    pages.append(c)
        except Exception:
            pass
    if not pages:
        boxes = top.descendants(control_type='CheckBox')
        names = [c.window_text() for c in boxes]
        pages = boxes[names.index('入力'):] if '入力' in names else []
    say('pages', [p.window_text() for p in pages])
    seen = set()
    for i, p in enumerate(pages):
        p.click_input(); time.sleep(0.7)
        picture(f'settings-{i + 1:02d}', h)
        r = top.rectangle()
        for k in range(1, 9):       # the rest of a long page
            mouse_move((r.left + r.right) // 2 + 60, (r.top + r.bottom) // 2)
            old = hashlib.md5(_grab(h)).digest()
            wheel(4); time.sleep(0.5)
            if hashlib.md5(_grab(h)).digest() == old:
                break
            picture(f'settings-{i + 1:02d}-{k}', h)
        right = r.right
        out = [e.window_text() or e.element_info.automation_id.split('.')[-1] for e in top.descendants()
               if e.is_visible() and e.rectangle().right > right + 2]
        say('page', p.window_text(), 'out of the window:', out[:5])
        for b in top.descendants(control_type='Button'):
            t = b.window_text()
            if (not b.is_visible() or (i, t) in seen or '既定' in t or '更新' in t
                    or not t.endswith(('…', '...', 'を開く', 'を編集', 'を消す'))):
                continue
            seen.add((i, t))
            before = now()
            try:
                b.invoke()
            except Exception as e:
                say('press', t, e); continue
            n = new_window(before, 4)
            say('button', p.window_text(), t, '->', n and (n[1], n[2]))
            if n:
                time.sleep(1.2)
                picture(f'settings-{i + 1:02d}-opens-{len(seen)}', n[0])
                user32.PostMessageW(n[0], 0x0010, 0, 0)
                time.sleep(0.8)
    close_tools()


def _grab(h):
    from PIL import ImageGrab
    return ImageGrab.grab(bbox=frame(h)).tobytes()


def set_clip(text):
    subprocess.run(['powershell', '-NoProfile', '-Command', f"Set-Clipboard -Value '{text}'"])


def right_click(x, y):
    mouse_move(x, y); time.sleep(0.15); mouse(0x0008); time.sleep(0.05); mouse(0x0010)


def part_desk():
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=copy_shelf'])
    time.sleep(4)
    before = now()
    f = W / '見積もり.txt'; f.write_text('x')
    for c in ('Set-Clipboard -Value "お世話になっております。{宛名} 様"', 'Set-Clipboard -Value "060-0000 札幌市中央区"',
              f"Set-Clipboard -Path '{f}'",
              'Add-Type -AssemblyName System.Windows.Forms,System.Drawing; $b=New-Object Drawing.Bitmap 320,180; '
              '[Drawing.Graphics]::FromImage($b).Clear([Drawing.Color]::SteelBlue); [Windows.Forms.Clipboard]::SetImage($b)',
              'Set-Clipboard -Value "会議は3時からです。資料は共有フォルダにあります。"'):
        run('powershell', '-STA', '-NoProfile', '-Command', c); time.sleep(1.0)
    p = find(lambda w: w[2] == 'SakiyomiCopyShelfPanel', 8)
    say('shelf', p)
    if p:
        h = p[0]
        x0, y0, x1, y1 = p[3]
        near = lambda: (max(0, x0 - int(260 * S)), max(0, y0 - int(120 * S)), min(1920, x1 + 60), min(1080, y1 + int(140 * S)))
        picture('shelf', box=near())
        row = lambda i: (x0 + int(180 * S), y0 + int((36 + 6 + 28 + 6 + 26 + 56 * i) * S))
        for i, n in enumerate(('text', 'image', 'file')):
            mouse_move(*row(i)); time.sleep(0.6)
            shot(f'{THEME}-{PERCENT}-shelf-over-{n}', near(), full=True)
            right_click(*row(i)); time.sleep(0.8)
            shot(f'{THEME}-{PERCENT}-shelf-menu-{n}', near(), full=True)
            tap('esc'); time.sleep(0.4)
        right_click(x0 + int(90 * S), y0 + int(16 * S)); time.sleep(0.8)
        shot(f'{THEME}-{PERCENT}-shelf-menu', near(), full=True)
        tap('esc'); time.sleep(0.4)
        click(*row(0)); time.sleep(0.6)
        shot(f'{THEME}-{PERCENT}-shelf-click', near(), full=True)
        tap('esc'); time.sleep(0.4)
        click(x0 + int(120 * S), y0 + int(52 * S)); time.sleep(0.5)
        shot(f'{THEME}-{PERCENT}-shelf-search', near(), full=True)
        tap('esc'); time.sleep(0.4)
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
    time.sleep(6)
    # ---- the menu of 「あ」 and the candidates ----
    say(ps("$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
           f"$l[0].InputMethodTips.Add('{MIO_TIP}'); Set-WinUserLanguageList $l -Force; "
           f"Set-WinDefaultInputMethodOverride -InputTip '{MIO_TIP}'")[-200:])
    time.sleep(2)
    before = now()
    subprocess.Popen(['notepad.exe'])
    w = find(lambda w: w[2] == 'Notepad' and w[0] not in before, 20)
    if w:
        place(w[0], 100, 80, int(700 * S), int(330 * S)); focus(w[0])
        edit = child_edit(w[0])
        user32.PostMessageW(w[0], 0x0050, 0, user32.LoadKeyboardLayoutW('00000411', 1))
        time.sleep(1)
        click(300, 80 + int(160 * S)); time.sleep(0.3)
        say('ime', ime_open(edit, True)); time.sleep(0.8)
        area = (60, 40, 60 + int(800 * S), min(1080, 40 + int(460 * S)))
        type_keys('kaigi', 0.12); time.sleep(1.2)
        shot(f'{THEME}-{PERCENT}-live', area, full=True)
        tap('space'); time.sleep(0.5); tap('space'); time.sleep(0.4); tap('space'); time.sleep(1.0)
        shot(f'{THEME}-{PERCENT}-candidates', area, full=True)
        tap('enter'); time.sleep(0.5)
        shot(f'{THEME}-{PERCENT}-taskbar', (1100, 1080 - int(60 * S), 1920, 1080), full=True)
        try:
            from pywinauto import Desktop
            tray = Desktop(backend='uia').window(class_name='Shell_TrayWnd').wrapper_object()
            items = [(c.window_text(), c.rectangle()) for c in tray.descendants(control_type='Button')]
            say('tray', [(t, (r.left, r.top, r.right, r.bottom)) for t, r in items])
            for t, r in items:
                if 'mio' in t or '入力' in t or 'IME' in t or 'Input' in t or 'モード' in t:
                    right_click((r.left + r.right) // 2, (r.top + r.bottom) // 2); time.sleep(1.2)
                    shot(f'{THEME}-{PERCENT}-tray-menu', (1920 - int(620 * S), 1080 - int(640 * S), 1920, 1080), full=True)
                    tap('esc'); time.sleep(0.5)
                    tool('plain-notice', '--mode=plain_mode_toggle', wait=1.2, keep=True); time.sleep(3)
                    right_click((r.left + r.right) // 2, (r.top + r.bottom) // 2); time.sleep(1.2)
                    shot(f'{THEME}-{PERCENT}-tray-menu-plain', (1920 - int(620 * S), 1080 - int(640 * S), 1920, 1080), full=True)
                    tap('esc'); time.sleep(0.5); close_tools()
                    break
        except Exception as e:
            say('tray?', repr(e))
        run('taskkill', '/f', '/im', 'notepad.exe')
    update_windows()


# ---- the update window, answered by this machine instead of GitHub ----
def update_windows():
    import http.server, ssl
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import rsa
    from cryptography.x509.oid import NameOID
    hosts = pathlib.Path(r'C:\Windows\System32\drivers\etc\hosts')
    msi = W / 'app.msi'
    state = {'mode': 'found'}
    tag = 'build-20991231-0000-abc1234'
    path = f'/suzu-works/mio-ime/releases/download/{tag}/mio.msi'
    sha = hashlib.sha256(msi.read_bytes()).hexdigest()

    class H(http.server.BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'

        def log_message(self, *a):
            pass

        def do_GET(self):
            m = state['mode']
            if m == 'slow-check':
                time.sleep(6)
            if self.path.endswith('.msi'):
                size = msi.stat().st_size
                self.send_response(200); self.send_header('Content-Length', str(size)); self.end_headers()
                try:
                    with msi.open('rb') as f:
                        while b := f.read(1 << 20):
                            self.wfile.write(b)
                            if m == 'slow': time.sleep(0.12)
                except OSError:
                    pass
                return
            if m == 'broken':
                self.send_response(500); self.send_header('Content-Length', '0'); self.end_headers(); return
            t = 'build-20200101-0000-abc1234' if m == 'latest' else tag
            body = json.dumps({'html_url': f'https://github.com/suzu-works/mio-ime/releases/tag/{t}', 'tag_name': t,
                               'assets': [{'name': 'mio.msi', 'size': msi.stat().st_size, 'digest': 'sha256:' + sha,
                                           'browser_download_url': 'https://github.com' + path}], 'body': 'x'}).encode()
            self.send_response(200); self.send_header('Content-Length', str(len(body))); self.end_headers()
            self.wfile.write(body)

    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'ui shots')])
    t = datetime.datetime.now(datetime.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key())
            .serial_number(x509.random_serial_number()).not_valid_before(t - datetime.timedelta(days=1))
            .not_valid_after(t + datetime.timedelta(days=2))
            .add_extension(x509.SubjectAlternativeName([x509.DNSName('api.github.com'), x509.DNSName('github.com')]), False)
            .add_extension(x509.BasicConstraints(True, None), True).sign(key, hashes.SHA256()))
    pem = W / 's.pem'
    pem.write_bytes(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.TraditionalOpenSSL,
                                      serialization.NoEncryption()) + cert.public_bytes(serialization.Encoding.PEM))
    (W / 's.cer').write_bytes(cert.public_bytes(serialization.Encoding.DER))
    run('certutil', '-addstore', '-f', 'Root', str(W / 's.cer'))
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(pem)
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 443), H)
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    with hosts.open('a') as f:
        f.write('\n127.0.0.1 api.github.com\n127.0.0.1 github.com\n')
    run('ipconfig', '/flushdns')

    def window():
        return find(lambda w: w[1] == 'mio の更新' or 'mio の更新' in w[1], 20)

    def press(h, *labels):
        for b in uia(h).descendants(control_type='Button'):
            if b.window_text() in labels:
                b.invoke(); return True
        say('no button', labels, [b.window_text() for b in uia(h).descendants(control_type='Button')])

    def ask(mode, name, wait):
        run('taskkill', '/f', '/fi', 'WINDOWTITLE eq mio の更新'); close_tools(); time.sleep(1.5)
        state['mode'] = mode
        subprocess.Popen([TOOL, '--mode=update_check'])
        w = window()
        if not w:
            say('no update window'); return None
        time.sleep(wait); picture('update-' + name, w[0])
        say('update', name, [c.window_text() for c in uia(w[0]).descendants() if c.window_text()])
        return w[0]

    ask('slow-check', 'checking', 1.0)
    ask('latest', 'latest', 4)
    ask('broken', 'failed', 8)
    h = ask('found', 'found', 4)
    if h:
        state['mode'] = 'slow'
        press(h, 'ダウンロードして更新', 'ダウンロードして入れる', 'ダウンロード', '更新をダウンロード')
        time.sleep(5); picture('update-downloading', h)
        end = time.time() + 60
        while time.time() < end and not any('インストール' in b.window_text() for b in uia(h).descendants(control_type='Button')):
            time.sleep(1)
        time.sleep(0.5); picture('update-ready', h)


# ---- the settings with the keyboard only, and what they change while typing ----
def focused():
    from pywinauto.uia_defines import IUIA
    for _ in range(3):
        try:
            return IUIA().iuia.GetFocusedElement().CurrentName or ''
        except Exception:
            time.sleep(0.2)
    return '?'


def go(name, most=60, keys=('tab',)):
    """Tab until |name| has the focus."""
    seen = []
    for _ in range(most):
        now_at = focused()
        if now_at == name:
            return True
        seen.append(now_at)
        combo(*keys); time.sleep(0.12)
    say('KEYS never came to', name, seen)
    return False


def typed(keys, name, end='enter'):
    """What Notepad holds after |keys|."""
    before = now()
    subprocess.Popen(['notepad.exe'])
    w = find(lambda w: w[2] == 'Notepad' and w[0] not in before, 20)
    if not w:
        say('no notepad'); return ''
    place(w[0], 100, 80, 700, 330); focus(w[0])
    edit = child_edit(w[0])
    user32.PostMessageW(w[0], 0x0050, 0, user32.LoadKeyboardLayoutW('00000411', 1))
    time.sleep(1); click(300, 240); time.sleep(0.3)
    ime_open(edit, True); time.sleep(1)
    type_keys(keys, 0.12); time.sleep(1.8)
    shot(f'{THEME}-{PERCENT}-keys-{name}', (60, 40, 860, 500), full=True)
    if end:
        tap(end); time.sleep(0.6)
    n = user32.SendMessageW(edit, 0x000E, 0, 0)
    b = ctypes.create_unicode_buffer(n + 1)
    user32.SendMessageW(edit, 0x000D, n + 1, b)
    run('taskkill', '/f', '/im', 'notepad.exe'); time.sleep(0.5)
    say('typed', name, repr(b.value))
    return b.value


def part_keys():
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
    time.sleep(6)
    say(ps("$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
           f"$l[0].InputMethodTips.Add('{MIO_TIP}'); Set-WinUserLanguageList $l -Force; "
           f"Set-WinDefaultInputMethodOverride -InputTip '{MIO_TIP}'")[-200:])
    time.sleep(2)
    typed('a,', 'warm')
    results = {'comma before': typed('a,', 'comma-before'), 'live before': typed('kaigi', 'live-before')}
    w = tool('keys-settings', '--mode=config_dialog', wait=4, keep=True)
    if not w:
        return
    focus(w[0]); time.sleep(0.5)
    say('first focus', focused())
    order = []
    for _ in range(14):
        order.append(focused()); tap('tab'); time.sleep(0.12)
    say('order', order)

    def page(name):
        for back in range(80):
            if focused() == name:
                return True
            if focused() in PAGES:
                break
            combo('shift', 'tab'); time.sleep(0.1)
        for k in ('up',) * 12 + ('down',) * 12:
            if focused() == name:
                return True
            tap(k); time.sleep(0.15)
        say('KEYS no page', name, focused())
        return False
    PAGES = ('入力の補助', '自分の情報', 'コピー棚', '月末まとめ', 'モジレコ', 'キーと文字', '変換', '見た目',
             '辞書', '学習と履歴', 'mio について')
    if page('キーと文字') and go('句読点'):
        tap('down'); time.sleep(0.4)
        picture('keys-comma', w[0])
    if page('変換') and go('入力しながら自動で変換する（ライブ変換）', 30):
        tap('space'); time.sleep(0.5)
        picture('keys-live', w[0])
    c = PROFILE / 'config1.db'
    was = c.read_bytes() if c.exists() else b''
    if go('適用', 90):
        tap('enter'); time.sleep(1.5)
    say('saved', (c.read_bytes() if c.exists() else b'') != was)
    close_tools()
    results['comma after'] = typed('a,', 'comma-after')
    results['live after'] = typed('kaigi', 'live-after')
    say('RESULTS', results)
    # a word added with the keyboard: in the list, and in the small window
    def paste(text):
        set_clip(text); time.sleep(0.3); combo('ctrl', 'v'); time.sleep(0.3)
    db = PROFILE / 'user_dictionary.db'
    w = tool('keys-add', '--mode=dictionary_tool', wait=2.5, keep=True)
    if w:
        focus(w[0]); time.sleep(0.4)
        if True:   # an empty dictionary opens with its first row being written
            paste('みおてすと'); tap('tab'); time.sleep(0.4)
            paste('試験用の語'); tap('enter'); time.sleep(0.4)
            picture('keys-added', w[0])
        combo('alt', 'f4'); time.sleep(1.5)
        say('window gone', not user32.IsWindowVisible(w[0]))
        say('in the dictionary', db.exists() and '試験用の語'.encode() in db.read_bytes())
    close_tools()
    w = tool('keys-word', '--mode=word_register_dialog', '--quick=true', wait=2, keep=True)
    if w:
        focus(w[0]); time.sleep(0.4)
        if go('単語', 8):
            paste('札幌本店')
        if go('よみ（ひらがな）', 8):
            paste('みおのいえ')
        picture('keys-word-filled', w[0])
        tap('enter'); time.sleep(1.2)
        say('registered', db.exists() and '札幌本店'.encode() in db.read_bytes(), 'closed', not user32.IsWindowVisible(w[0]))
    close_tools()
    results['added word'] = typed('miotesuto ', 'word-1')
    results['registered word'] = typed('mionoie ', 'word-2')
    say('RESULTS', results)
    # the other windows
    for name, *a in (('dictionary', '--mode=dictionary_tool'), ('word', '--mode=word_register_dialog'),
                     ('history', '--mode=typing_history'), ('recap', '--mode=monthly_recap'),
                     ('welcome', '--mode=welcome')):
        w = tool('keys-' + name, *a, wait=2.5, keep=True)
        if not w:
            continue
        focus(w[0]); time.sleep(0.4)
        order = []
        for _ in range(16):
            order.append(focused()); tap('tab'); time.sleep(0.12)
        say('order', name, order)
        picture('keys-focus-' + name, w[0])
        tap('esc'); time.sleep(0.8)
        say('esc closes', name, not user32.IsWindowVisible(w[0]))
        close_tools()


def part_open():
    """How long each window takes to show: the first time after the install, and again."""
    psutil = __import__('psutil')
    made_up_data()
    for i, mode in enumerate(('config_dialog', 'config_dialog', 'config_dialog', 'welcome', 'monthly_recap',
                              'typing_history', 'dictionary_tool', 'config_dialog', 'config_dialog')):
        old = {p.pid: _cpu(p) or 0 for p in psutil.process_iter()}
        before, t = now(), time.time()
        q = subprocess.Popen([TOOL, '--mode=' + mode])
        w = None
        while not w and time.time() - t < 60:
            w = next((x for x in windows() if x[0] not in before and x[2].startswith('Qt') and x[3][2] - x[3][0] > 80), None)
            time.sleep(0.05)
        took = time.time() - t
        used = []
        for p in psutil.process_iter():
            c = _cpu(p)
            if c is not None and c - old.get(p.pid, 0) > 0.2:
                used.append((round(c - old.get(p.pid, 0), 1), p.name()))
        say('OPEN', i, mode, 'shown' if w else 'NEVER', round(took, 2), 's | cpu', sorted(used, reverse=True)[:6])
        time.sleep(1.5)
        run('taskkill', '/f', '/pid', str(q.pid))
        time.sleep(1)


STATE = r"""
import ctypes, sys
from ctypes import wintypes
u = ctypes.windll.user32
s = ctypes.c_int(-1)
r = ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(s))
f = u.GetForegroundWindow()
rc = (ctypes.c_long * 4)()
ok = u.GetWindowRect(f, rc)
pid = wintypes.DWORD(); u.GetWindowThreadProcessId(f, ctypes.byref(pid))
sh = wintypes.DWORD(); u.GetWindowThreadProcessId(u.GetShellWindow(), ctypes.byref(sh))
k = ctypes.windll.kernel32
o = [bool(k.OpenProcess(x, 0, sh.value)) for x in (0x1000, 0x400, 0x410)]
open(sys.argv[1], 'w').write(f'hr {r & 0xffffffff:x} state {s.value} foreground {f} pid {pid.value} rect {ok} {list(rc)} shell pid {sh.value} open {o}')
"""



def start_limited(cmd, limits):
    """Starts a program inside a job with these UI limits (None: no job)."""
    k = ctypes.windll.kernel32
    k.OpenProcess.restype = k.CreateJobObjectW.restype = ctypes.c_void_p
    out = open(W / 'child.txt', 'w+b')
    q = subprocess.Popen(cmd, creationflags=4, stdout=out, stderr=subprocess.STDOUT)  # suspended
    if limits is not None:
        job = k.CreateJobObjectW(None, None)
        v = wintypes.DWORD(limits)
        a = k.SetInformationJobObject(ctypes.c_void_p(job), 4, ctypes.byref(v), 4)
        b = k.AssignProcessToJobObject(ctypes.c_void_p(job), ctypes.c_void_p(int(q._handle)))
        if not (a and b):
            say('job failed', a, b, ctypes.GetLastError())
    ctypes.windll.ntdll.NtResumeProcess(ctypes.c_void_p(int(q._handle)))
    return q


def integrity(pid=None):
    a, k = ctypes.windll.advapi32, ctypes.windll.kernel32
    k.OpenProcess.restype = ctypes.c_void_p
    h = ctypes.c_void_p(k.OpenProcess(0x1000, 0, pid or os.getpid()))
    t = ctypes.c_void_p()
    if not a.OpenProcessToken(h, 8, ctypes.byref(t)):
        return 'no token'
    buf, n = ctypes.create_string_buffer(200), wintypes.DWORD()
    a.GetTokenInformation(t, 25, buf, 200, ctypes.byref(n))
    sid = ctypes.cast(buf, ctypes.POINTER(ctypes.c_void_p))[0]
    a.GetSidSubAuthority.restype = ctypes.POINTER(wintypes.DWORD)
    return hex(a.GetSidSubAuthority(ctypes.c_void_p(sid), 0)[0])


def start_ordinary(cmd):
    """Starts a program as an ordinary user would: medium integrity. (On the
    test machine everything runs elevated.)"""
    a, k = ctypes.windll.advapi32, ctypes.windll.kernel32
    k.GetCurrentProcess.restype = ctypes.c_void_p
    t, u = ctypes.c_void_p(), ctypes.c_void_p()
    ok = [a.OpenProcessToken(ctypes.c_void_p(k.GetCurrentProcess()), 0xF01FF, ctypes.byref(t))]
    ok.append(a.DuplicateTokenEx(t, 0x02000000, None, 2, 1, ctypes.byref(u)))
    sid = ctypes.c_void_p()
    ok.append(a.ConvertStringSidToSidW('S-1-16-8192', ctypes.byref(sid)))

    class LABEL(ctypes.Structure):
        _fields_ = [('sid', ctypes.c_void_p), ('attr', wintypes.DWORD)]
    lab = LABEL(sid.value, 0x20)
    ok.append(a.SetTokenInformation(u, 25, ctypes.byref(lab), ctypes.sizeof(lab) + a.GetLengthSid(sid)))

    class SI(ctypes.Structure):
        _fields_ = [('cb', wintypes.DWORD), ('r', wintypes.LPWSTR), ('desktop', wintypes.LPWSTR), ('title', wintypes.LPWSTR)] + \
            [(f'd{i}', wintypes.DWORD) for i in range(8)] + [('w', wintypes.WORD), ('c', wintypes.WORD)] + \
            [(f'p{i}', ctypes.c_void_p) for i in range(4)]

    class PI(ctypes.Structure):
        _fields_ = [('p', ctypes.c_void_p), ('t', ctypes.c_void_p), ('pid', wintypes.DWORD), ('tid', wintypes.DWORD)]
    si, pi = SI(), PI()
    si.cb = ctypes.sizeof(si)
    ok.append(a.CreateProcessWithTokenW(u, 0, None, ctypes.create_unicode_buffer(cmd), 0, None, None,
                                        ctypes.byref(si), ctypes.byref(pi)))
    say('ordinary start', cmd, ok, k.GetLastError(), 'pid', pi.pid, 'integrity', pi.pid and integrity(pi.pid), 'mine', integrity())
    return pi.pid


def tool_state(pid):
    import psutil
    out = []
    ENUM = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def each(h, _):
        p = wintypes.DWORD()
        user32.GetWindowThreadProcessId(wintypes.HWND(h), ctypes.byref(p))
        if p.value == pid:
            t = ctypes.create_unicode_buffer(80); user32.GetWindowTextW(wintypes.HWND(h), t, 80)
            c = ctypes.create_unicode_buffer(80); user32.GetClassNameW(wintypes.HWND(h), c, 80)
            out.append((t.value, c.value, bool(user32.IsWindowVisible(wintypes.HWND(h)))))
        return True
    user32.EnumWindows(ENUM(each), 0)
    return out


def clip():
    r = ps('Get-Clipboard -Raw')
    return r.strip()


def part_records():
    """モジレコ worked with the real mouse."""
    made_up_data()
    config(bytes([0xB0, 0x44, 0x01]))
    run('taskkill', '/f', '/im', 'mozc_server.exe')

    def items(h):
        return {c.window_text(): c.rectangle() for c in uia(h).descendants()
                if c.element_info.control_type not in ('Window', 'Button', 'Text', 'Edit', 'ComboBox')}

    def undo(h):
        b = [c for c in uia(h).descendants(control_type='Button') if c.window_text() == '元に戻す']
        return b[0] if b else None
    w = tool('records', '--mode=typing_history', keep=True)
    h = w[0]; focus(h)
    a, b, c = '設定画面の余白をそろえる', '明日の会議は', '3時からです。'
    say('RECORDS tree', [(x.element_info.control_type, ascii(x.window_text())[:40]) for x in uia(h).descendants()][:60])
    say('RECORDS lines', len(items(h)), a in items(h), b in items(h), c in items(h))
    good = lambda ok, what: say('RECORDS', 'good' if ok else 'WRONG', what)
    mark, kill = S * 25, S * 94

    def at(name, off):
        r = items(h)[name]
        return int(r.right - off), int(r.top + 14 * S)
    ps("Set-Clipboard 'none'")
    mouse_move(*at(a, 300)); x, y = at(a, mark); mouse_move(x, y); click(x, y); time.sleep(0.5)
    good(a in items(h) and clip().encode('ascii', 'replace') != b'none', 'a quick click on the mark copies and keeps the line')
    x, y = at(b, mark); mouse_move(x, y); time.sleep(1); picture('records-over', h); click(x, y); time.sleep(0.5)
    good(b in items(h), 'a click on the mark after a second keeps the line')
    ps("Set-Clipboard 'none'"); time.sleep(3)
    x, y = at(c, kill); mouse_move(x, y); click(x, y); time.sleep(0.5)
    good(c in items(h), 'a quick click where delete comes keeps the line')
    time.sleep(3)
    x, y = at(a, kill); mouse_move(x - 60, y); mouse_move(x, y); time.sleep(0.8); click(x, y); time.sleep(0.6)
    picture('records-deleted', h)
    good(a not in items(h) and undo(h) is not None, 'delete takes the line away and offers to undo')
    u = undo(h)
    if u:
        r = u.rectangle(); click((r.left + r.right) // 2, (r.top + r.bottom) // 2); time.sleep(0.6)
    good(a in items(h), 'undo brings it back')
    mouse_move(x - 60, y - 60); x, y = at(a, kill); mouse_move(x, y); time.sleep(0.8); click(x, y); time.sleep(7)
    good(a not in items(h) and undo(h) is None, 'after seven seconds it is gone')
    x, y = at(c, kill); mouse_move(x, y); time.sleep(0.8); click(x, y); time.sleep(0.4)
    tap('esc'); time.sleep(1.5)
    w = tool('records-again', '--mode=typing_history', keep=True); h = w[0]
    good(a not in items(h) and c not in items(h) and b in items(h), 'opened again: only the two deleted lines are missing')
    close_tools()


def part_state():
    """mio's own answer about full-screen programs, in several situations."""
    here = pathlib.Path(__file__).parent / 'probe'
    exe = pathlib.Path(r'C:\Users\Public\probe.exe')
    r = run('g++', '-std=c++20', '-static', '-mwindows', f'-I{here}', '-o', str(exe), str(here / 'probe.cc'), '-lshell32', '-luser32')
    say('compiled', r.returncode, r.stderr[-300:])

    def ask(what, want):
        time.sleep(1.5)
        for who, start in (('ordinary', start_ordinary), ('elevated', lambda c: subprocess.Popen(c))):
            out = pathlib.Path(r'C:\Users\Public') / f'probe-{time.time_ns()}.txt'
            start(f'"{exe}" {out}'); time.sleep(1.5)
            t = out.read_text(errors='replace') if out.exists() else 'no answer'
            say('PROBE', 'good' if f'full screen: {want}' in t else 'WRONG', what, '|', who, '|', t)
        q = start_limited([str(exe), str(exe) + '.txt'], 0xff); time.sleep(1.5); q.kill()
        t = pathlib.Path(str(exe) + '.txt'); say('PROBE in the job |', what, '|', t.read_text(errors='replace') if t.exists() else 'no answer')
        shot('state-' + what.replace(' ', '-'))

    ask('desktop', 'no')
    subprocess.Popen(['notepad.exe']); time.sleep(3)
    w = find(lambda w: w[2] == 'Notepad', 20); place(w[0], 100, 80, 700, 330); focus(w[0])
    ask('small window', 'no')
    user32.ShowWindow(w[0], 3); focus(w[0])
    ask('maximized window', 'no')
    user32.ShowWindow(w[0], 9)
    before = now()
    subprocess.Popen([r'C:\Program Files\Google\Chrome\Application\chrome.exe', '--no-first-run', '--no-default-browser-check',
                      r'--user-data-dir=C:\Users\Public\cr', '--start-fullscreen', 'data:text/html,<body style=background:black>'])
    time.sleep(8)
    ask('full-screen browser', 'YES')


def part_first():
    """The tour that the IME opens by itself after the install."""
    psutil = __import__('psutil')
    mark = PROFILE / 'welcome_shown.txt'
    made_up_data()
    mark.unlink(missing_ok=True)
    # A finished month whose notice is still to come.
    last = (datetime.date.today().replace(day=1) - datetime.timedelta(days=1)).strftime('%Y-%m')
    for f in ('monthly_recap.dat', 'monthly_recap_prev.dat', 'monthly_recap_archive.dat'):
        (PROFILE / f).unlink(missing_ok=True)
    (PROFILE / 'monthly_recap.dat').write_bytes(seal(month(last, 1.0, True).replace('notified\t1', 'notified\t0')))
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
    time.sleep(6)
    ps("$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
       f"$l[0].InputMethodTips.Add('{MIO_TIP}'); Set-WinUserLanguageList $l -Force; "
       f"Set-WinDefaultInputMethodOverride -InputTip '{MIO_TIP}'")
    time.sleep(2)

    def look(what):
        for p in psutil.process_iter():
            if p.name() == 'mozc_tool.exe':
                try:
                    say('REAL', what, p.cmdline()[1:], 'parent', p.parent() and p.parent().name(), 'marked', mark.exists(),
                        ascii(tool_state(p.pid)))
                except Exception as e:
                    say('REAL', what, p.pid, repr(e)[:80])
        say('REAL', what, 'marker', mark.exists(), 'foreground', user32.GetForegroundWindow())
        shot('first-' + what)
    start_ordinary('notepad.exe'); time.sleep(3)
    w = find(lambda w: w[2] == 'Notepad', 20)
    place(w[0], 100, 80, 700, 330); focus(w[0])
    edit = child_edit(w[0])
    user32.PostMessageW(w[0], 0x0050, 0, user32.LoadKeyboardLayoutW('00000411', 1))
    time.sleep(1); click(300, 240); time.sleep(0.3)
    ime_open(edit, True); time.sleep(1)
    front = user32.GetForegroundWindow()
    type_keys('kyou', 0.2); time.sleep(5)
    pid = wintypes.DWORD(); user32.GetWindowThreadProcessId(wintypes.HWND(front), ctypes.byref(pid))
    say('REAL notepad integrity', integrity(pid.value))
    say('REAL still typing in notepad', user32.GetForegroundWindow() == front)
    look('after-first-keys')
    type_keys('ha', 0.2); time.sleep(4)
    look('after-more-keys')
    tap('enter'); time.sleep(1)
    # The next start of the server says nothing any more.
    run('taskkill', '/f', '/im', 'mozc_tool.exe'); run('taskkill', '/f', '/im', 'mozc_server.exe'); time.sleep(2)
    type_keys('ame', 0.2); time.sleep(5); type_keys('da', 0.2); time.sleep(4)
    look('after-restart')


def _cpu(p):
    try:
        return sum(p.cpu_times()[:2])
    except Exception:
        return None


prepare()
install()
say('ui', ps('(Get-UICulture).Name; (Get-Culture).Name; [Globalization.CultureInfo]::InstalledUICulture.Name'))
say('look', THEME, PERCENT, get_scale(), screen_size())
try:
    {'windows': part_windows, 'settings': part_settings, 'desk': part_desk, 'keys': part_keys, 'open': part_open, 'first': part_first, 'state': part_state, 'records': part_records}[PART]()
except Exception:
    import traceback
    traceback.print_exc()
    shot('failed-' + PART)
say('END')
os._exit(0)

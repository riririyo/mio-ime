"""Records the released mio (or Microsoft IME, for the comparison) on a test
machine: Notepad, the copy shelf, モジレコ, 月末まとめ, settings.

  capture.py WORKDIR            IME from the PROMO_IME variable: mio | msime
Every clip is the whole 1920x1080 screen; key times go into a json beside it.
"""
import ctypes, json, os, pathlib, subprocess, sys, time, winreg
from ctypes import wintypes
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winput import *  # noqa

W = pathlib.Path(sys.argv[1]).resolve()
IME = os.environ.get('PROMO_IME', 'mio')
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')
PROFILE = pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow/Mozc'
MIO_TIP = '0411:{10A67BC8-22FA-4A59-90DC-2546652C56BF}{186F700C-71CF-43FE-A00E-AACB1D9E6D3D}'
MS_TIP = '0411:{03B5835F-F03C-411B-9CE2-AA23E1171E36}{A76C93D9-5523-4E90-AAFA-4DB112F9AC76}'
meta = {'ime': IME, 'clips': {}}
SCALE = 175  # screen scale: the IME's windows drawn large and sharp
S = SCALE / 100


def run(*a, timeout=600):
    return subprocess.run(a, capture_output=True, timeout=timeout)


def ps(cmd):
    r = run('powershell', '-NoProfile', '-Command', cmd)
    return (r.stdout + r.stderr).decode('mbcs', 'replace').strip()


def clean_desktop():
    # grayscale font smoothing: ClearType's colored edges show when the video zooms in
    user32.SystemParametersInfoW(0x004B, 1, None, 3)        # SPI_SETFONTSMOOTHING on
    user32.SystemParametersInfoW(0x200B, 0, ctypes.c_void_p(1), 3)  # SPI_SETFONTSMOOTHINGTYPE standard
    user32.SystemParametersInfoW(20, 0, '', 3)
    colors = (ctypes.c_int * 1)(1)
    rgb = (wintypes.DWORD * 1)(0xEF | (0xF4 << 8) | (0xF6 << 16))
    user32.SetSysColors(1, colors, rgb)
    for h, title, cls, _ in windows():
        if cls not in ('Shell_TrayWnd', 'Progman', 'WorkerW') and title:
            user32.ShowWindow(h, 6)
    # desktop icons out of sight
    for top in ('Progman', 'WorkerW'):
        h = user32.FindWindowW(top, None)
        while h:
            dv = user32.FindWindowExW(h, None, 'SHELLDLL_DefView', None)
            if dv:
                lv = user32.FindWindowExW(dv, None, 'SysListView32', None)
                if lv:
                    user32.ShowWindow(lv, 0)
            h = user32.FindWindowExW(None, h, top, None)


def notepad_style():
    k = winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Notepad')
    winreg.SetValueEx(k, 'lfFaceName', 0, winreg.REG_SZ, 'Yu Gothic UI')
    winreg.SetValueEx(k, 'iPointSize', 0, winreg.REG_DWORD, 320)
    winreg.SetValueEx(k, 'StatusBar', 0, winreg.REG_DWORD, 0)
    winreg.SetValueEx(k, 'fWrap', 0, winreg.REG_DWORD, 1)
    winreg.SetValueEx(k, 'lfWeight', 0, winreg.REG_DWORD, 400)


def languages():
    first, second = (MS_TIP, MIO_TIP) if IME == 'msime' else (MIO_TIP, MS_TIP)
    say('languages', ps(
        "$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
        f"$l[0].InputMethodTips.Add('{first}'); $l[0].InputMethodTips.Add('{second}'); "
        "$l.Add('en-US'); Set-WinUserLanguageList $l -Force; "
        f"Set-WinDefaultInputMethodOverride -InputTip '{first}'")[-300:])


def install():
    r = run('msiexec', '/i', str(W / 'mio.msi'), '/qn', '/norestart')
    say('install exit', r.returncode)
    t = [x for x in tips() if x[2] == 'mio']
    if t:
        install_tip(t[0][0], t[0][1])
    PROFILE.mkdir(parents=True, exist_ok=True)
    for exe in ('mozc_server.exe', 'mozc_renderer.exe'):
        subprocess.Popen([str(DIR / exe)])
    time.sleep(12)
    run('taskkill', '/f', '/im', 'mozc_server.exe')
    run('taskkill', '/f', '/im', 'mozc_renderer.exe')
    # モジレコ on (field 1094), as a user would switch it on in the settings.
    cfg = PROFILE / 'config1.db'
    old = cfg.read_bytes() if cfg.exists() else b''
    cfg.write_bytes(old + bytes([0xB0, 0x44, 0x01]))
    # はじめに would open on the first use; it is filmed on its own.
    (PROFILE / 'welcome_shown.txt').write_text('1')
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
    time.sleep(6)
    say('mio version', ps(f"(Get-Item '{DIR / 'mozc_server.exe'}').VersionInfo | "
                          "Select-Object FileVersion, ProductVersion | Format-List | Out-String"))


def notepad(x=150, y=110, w=1500, h=560, text=None):
    before = {x_[0] for x_ in windows()}
    subprocess.Popen(['notepad.exe'])
    win = find(lambda w_: w_[2] == 'Notepad' and w_[0] not in before, 20)
    hw = win[0]
    place(hw, x, y, w, h)
    focus(hw)
    edit = child_edit(hw)
    if text is not None:
        user32.SendMessageW(edit, 0x000C, 0, ctypes.c_wchar_p(text))
    hkl = user32.LoadKeyboardLayoutW('00000411', 1)
    user32.PostMessageW(hw, 0x0050, 0, hkl)
    time.sleep(0.8)
    r = wintypes.RECT(); user32.GetWindowRect(edit, ctypes.byref(r))
    click(r.left + 600, r.bottom - 60)
    time.sleep(0.4)
    combo('ctrl', 'end')
    mouse_move(1915, 560)
    ime_open(edit, True)
    time.sleep(0.5)
    say('notepad', hex(hw), 'layout', keyboard_layout(hw), 'ime', ime_status(edit))
    wr = wintypes.RECT(); user32.GetWindowRect(hw, ctypes.byref(wr))
    return hw, edit, (wr.left, wr.top, wr.right, wr.bottom), (r.left, r.top, r.right, r.bottom)


def close(hw=None):
    run('taskkill', '/f', '/im', 'notepad.exe')
    time.sleep(0.8)


class Clip:
    def __init__(self, name):
        self.name, self.events = name, []
        self.rec = Recorder(W / f'{name}.mp4')

    def ev(self, what):
        self.events.append((round(time.monotonic() - self.rec.t0, 3), what))

    def keys(self, s, gap=0.25):
        for ch in s:
            k = {'.': 'period', ',': 'comma', ' ': 'space', '-': 'minus'}.get(ch, ch)
            self.ev('key ' + k)
            tap(k)
            time.sleep(gap)

    def key(self, k, wait=0.0):
        self.ev('key ' + k); tap(k); time.sleep(wait)

    def done(self, **extra):
        self.rec.stop()
        meta['clips'][self.name] = dict(events=self.events, **extra)
        p = W / f'{self.name}.mp4'
        say('clip', self.name, p.stat().st_size if p.exists() else 'missing')


def big_font(points):
    k = winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Notepad')
    winreg.SetValueEx(k, 'iPointSize', 0, winreg.REG_DWORD, points * 10)


def scene_auto():
    big_font(48)
    hw, edit, wr, er = notepad()
    tap('enter')
    c = Clip(f'{IME}-auto')
    time.sleep(0.8)
    c.keys('kyouhaame', 0.125)
    time.sleep(1.4)
    if IME == 'msime':
        c.key('space', 1.2)
    c.key('enter', 1.2)
    c.done(window=wr, edit=er)
    close(hw)
    big_font(32)


def scene_typo():
    for key, text in (('typo', 'saiyop'), ('typo2', 'irannnabaai')):
        big_font(48)
        hw, edit, wr, er = notepad()
        tap('enter')
        c = Clip(f'{IME}-{key}')
        time.sleep(0.8)
        c.keys(text)
        time.sleep(1.4)
        c.key('space', 1.6)
        c.key('enter', 1.2)
        c.done(window=wr, edit=er, text=text)
        close(hw)
        big_font(32)


TYPO_TRIES = ['ekmaedemattrune', 'eikmaedematgerune', 'arigatougozaimsu', 'yorosikuonegaisimsu',
              'otukaresamdesita', 'siryouwokakuninsimsu', 'mitumoriwookurimsu', 'asitanokaigu',
              'kyounokaighiha', 'irannnabaai', 'saiyop', 'sennjituhaarigatougozaimasita',
              'yoteiwokakuninnsitekdasai', 'mousiwakegozaimasenn', 'syouti itasimasita']


def scene_typoprobe():
    for i, text in enumerate(TYPO_TRIES):
        big_font(40)
        hw, edit, wr, er = notepad()
        tap('enter')
        c = Clip(f'{IME}-t{i:02d}')
        time.sleep(0.6)
        c.keys(text.replace(' ', ''), 0.15)
        time.sleep(1.4)
        shot(f'{IME}-t{i:02d}-typed', wr, full=True)
        c.key('space', 1.4)
        shot(f'{IME}-t{i:02d}-space', wr, full=True)
        c.key('enter', 0.8)
        c.done(window=wr, edit=er, text=text)
        close(hw)
    big_font(32)


def scene_context():
    hw, edit, wr, er = notepad()
    tap('enter')
    c = Clip(f'{IME}-context-fresh')
    time.sleep(0.8)
    c.keys('kinou')
    time.sleep(2.5)
    shot(f'{IME}-context-fresh')
    c.key('space', 1.2)
    c.key('space', 1.6)
    shot(f'{IME}-context-fresh-space2')
    c.key('enter', 1.0)
    c.done(window=wr, edit=er)
    close(hw)
    hw, edit, wr, er = notepad()
    tap('enter')
    c = Clip(f'{IME}-context-after')
    time.sleep(0.8)
    c.keys('opusyonnwominaosita.', 0.2)
    time.sleep(1.0)
    if IME == 'msime':
        c.key('space', 1.0)
    c.key('enter', 0.5)
    c.key('enter', 0.8)
    c.keys('kinou')
    time.sleep(2.5)
    shot(f'{IME}-context-after')
    c.key('space', 1.2)
    c.key('space', 1.6)
    shot(f'{IME}-context-after-space2')
    c.key('enter', 1.0)
    c.done(window=wr, edit=er)
    close(hw)


SENTENCES = {'s1': ('mitumoriwoasitaokurimasu.', 0.25), 's1f': ('mitumoriwoasitaokurimasu.', 0.125),
             's2f': ('kaiginosiryouwokakuninnsimasu.', 0.125),
             's4f': ('raisyuunoyoteiwoosietekudasai.', 0.125)}


def scene_sentences():
    for key, (text, gap) in SENTENCES.items():
        hw, edit, wr, er = notepad()
        tap('enter')
        c = Clip(f'{IME}-{key}')
        time.sleep(0.8)
        c.keys(text, gap)
        time.sleep(1.6)
        if IME == 'msime':
            c.key('space', 1.4)
        c.key('enter', 1.0)
        c.done(window=wr, edit=er, text=text)
        close(hw)


def scene_warm():
    """First use of the IME after install is slow; not filmed."""
    hw, edit, wr, er = notepad()
    type_keys('tesutodesu', 0.2)
    time.sleep(2.0)
    tap('enter')
    time.sleep(1.0)
    close(hw)


def scene_long():
    hw, edit, wr, er = notepad()
    tap('enter')
    c = Clip(f'{IME}-long')
    time.sleep(0.8)
    c.keys('kaiginosiryouwomiyasukusimasita.', 0.28)
    time.sleep(1.6)
    if IME == 'msime':
        c.key('space', 1.2)
    c.key('enter', 1.2)
    c.done(window=wr, edit=er)
    close(hw)


def scene_memo():
    """Ordinary typing, a long stretch, so that 月末まとめ has something real to count.
    Each sentence typed at a steady pace, a pause for the conversion, then Enter.
    Every fourth: the first half, Space, Enter (the gray text may finish it)."""
    lines = (pathlib.Path(__file__).resolve().parent / 'corpus.txt').read_text().split()
    minutes = float(os.environ.get('PROMO_MEMO_MINUTES', '3'))
    end = time.monotonic() + minutes * 60
    n = 0
    while time.monotonic() < end:
        hw, edit, wr, er = notepad()
        for line in lines:
            if time.monotonic() > end:
                break
            if n % 4 == 3:
                type_keys(line[:max(8, len(line) // 2)], 0.1)
                time.sleep(1.2)
                tap('space'); time.sleep(1.0)
                if n % 40 == 39:
                    shot(f'memo-gray-{n}')
            else:
                type_keys(line, 0.1)
                time.sleep(1.3)
            tap('enter'); time.sleep(0.4)
            tap('enter'); time.sleep(0.2)
            n += 1
            if n % 40 == 0:
                say('memo', n, 'lines')
                shot(f'memo-{n}')
        close(hw)
    say('memo done', n, 'lines')


def chrome_note(title='ノート'):
    page = W / 'note2.html'
    page.write_text('<!doctype html><meta charset=utf-8><title>' + title + '</title>'
                    '<style>html,body{margin:0;height:100%;background:#fff}'
                    'textarea{box-sizing:border-box;width:100%;height:100%;border:0;outline:0;'
                    'padding:12px 14px;font:30px "Yu Gothic UI",sans-serif;color:#1d2125;resize:none}</style>'
                    '<textarea autofocus></textarea>', encoding='utf-8')
    chrome = r'C:\Program Files\Google\Chrome\Application\chrome.exe'
    before = {x_[0] for x_ in windows()}
    subprocess.Popen([chrome, f'--app={page.as_uri()}', '--no-first-run', '--no-default-browser-check',
                      '--disable-features=Translate', f'--user-data-dir={W / "chrome3"}',
                      '--window-position=150,110', '--window-size=1500,560'])
    cw = find(lambda w_: w_[0] not in before and title in w_[1], 30)
    time.sleep(2.0)
    if cw:
        focus(cw[0])
        click(800, 400)
        time.sleep(0.4)
        hkl = user32.LoadKeyboardLayoutW('00000411', 1)
        user32.PostMessageW(cw[0], 0x0050, 0, hkl)
        time.sleep(0.6)
        mouse_move(1915, 560)
    return cw


def scene_month():
    """A month of ordinary typing, as fast as a quick typist, in two applications:
    chat-like lines, plans, errands, study and work. Most pieces are typed whole and
    committed with Enter after the live conversion; some are typed in part and
    converted with Space at once, so the gray text from earlier typing can finish
    them (Enter takes it); after some commits the first word of the next-word list
    is taken with Ctrl+1. These are the two things that 減らせたキー入力 counts."""
    rows = (pathlib.Path(__file__).resolve().parent / 'month.txt').read_text(encoding='utf-8').splitlines()
    minutes = float(os.environ.get('PROMO_MEMO_MINUTES', '3'))
    end = time.monotonic() + minutes * 60
    n = k = 0
    stats = {'whole': 0, 'part': 0, 'next': 0}
    while time.monotonic() < end and n < len(rows):
        use_chrome = (n // 60) % 3 == 2
        if use_chrome:
            cw = chrome_note()
            hw = None
        else:
            hw, edit, wr, er = notepad()
            cw = None
        for _ in range(60):
            if time.monotonic() > end or n >= len(rows):
                break
            for pc in rows[n].split(' | '):
                full, _, part = pc.partition('\t')
                k += 1
                if part and k % 4 == 0:
                    type_keys(part, 0.05)
                    time.sleep(0.12)
                    tap('space'); time.sleep(0.85)
                    tap('enter'); time.sleep(0.35)
                    stats['part'] += 1
                else:
                    type_keys(full, 0.05)
                    time.sleep(0.9)
                    tap('enter'); time.sleep(0.3)
                    stats['whole'] += 1
                if k % 7 == 0:
                    time.sleep(0.9)
                    combo('ctrl', '1'); time.sleep(0.45)
                    stats['next'] += 1
            tap('enter'); time.sleep(0.2)
            n += 1
            if n % 100 == 0:
                say('month', n, 'lines', stats)
                shot(f'month-{n}')
        if hw:
            close(hw)
        if cw:
            run('taskkill', '/f', '/im', 'chrome.exe')
            time.sleep(1)
    say('month done', n, 'lines', stats)


def scene_history():
    hw, edit, wr, er = notepad()
    tap('enter')
    c = Clip(f'{IME}-history-typing')
    time.sleep(0.8)
    c.keys('asitanokaigihagozenndesu.')
    time.sleep(1.0)
    c.key('enter', 0.8)
    for _ in range(5):
        c.key('back', 0.2)
    time.sleep(0.4)
    c.keys('gogokaradesu.')
    time.sleep(0.8)
    c.key('enter', 1.0)
    c.done(window=wr, edit=er)
    close(hw)
    time.sleep(3)
    before = {x_[0] for x_ in windows()}
    subprocess.Popen([str(DIR / 'mozc_tool.exe'), '--mode=typing_history'])
    w = find(lambda w_: w_[0] not in before and w_[1], 20)
    time.sleep(3)
    if w:
        shot(f'{IME}-history-window', w[3], full=True)
        x0, y0, x1, y1 = w[3]
        # over the scroll bar, so that no row lights up under the pointer
        mouse_move(x1 - 62, y0 + (y1 - y0) * 0.65)
        c = Clip(f'{IME}-history-window')
        time.sleep(1.0)
        for _ in range(80):
            c.ev('wheel'); wheel(0.1); time.sleep(0.04)
        time.sleep(1.0)
        c.done(window=w[3])
        shot(f'{IME}-history-window-bottom', w[3], full=True)
        user32.PostMessageW(w[0], 0x0010, 0, 0)
        time.sleep(1)


def line_range(edit, line):
    start = user32.SendMessageW(edit, 0x00BB, line, 0)
    length = user32.SendMessageW(edit, 0x00C1, start, 0)
    return start, start + length


def scene_shelf():
    text = '見積もりを送ります。\r\n会議は3時からです。\r\n資料は共有フォルダにあります。'
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=copy_shelf'])
    time.sleep(3)
    say('shelf host', user32.FindWindowW('SakiyomiCopyShelfHost', None))
    hw, edit, wr, er = notepad(80, 90, 1250, 440, text)
    page = W / 'note.html'
    page.write_text('<!doctype html><meta charset=utf-8><title>メモ</title>'
                    '<style>html,body{margin:0;height:100%;background:#fff}'
                    'textarea{box-sizing:border-box;width:100%;height:100%;border:0;outline:0;'
                    'padding:12px 14px;font:36px "Yu Gothic UI",sans-serif;color:#1d2125;resize:none}</style>'
                    '<textarea autofocus></textarea>', encoding='utf-8')
    chrome = r'C:\Program Files\Google\Chrome\Application\chrome.exe'
    before = {x_[0] for x_ in windows()}
    subprocess.Popen([chrome, f'--app={page.as_uri()}', '--no-first-run', '--no-default-browser-check',
                      '--disable-features=Translate', f'--user-data-dir={W / "chrome"}',
                      '--window-position=46,330', '--window-size=572,220'])
    cw = find(lambda w_: w_[0] not in before and 'メモ' in w_[1], 30)
    say('chrome note', cw)
    time.sleep(2)
    if cw:
        place(cw[0], 80, 580, 1100, 390)
        time.sleep(0.5)
        cw = find(lambda w_: w_[0] == cw[0], 5) or cw
    wr2 = cw[3] if cw else (80, 580, 1180, 970)
    focus(hw)
    c = Clip(f'{IME}-shelf')
    time.sleep(0.8)
    for line in range(3):
        a, b = line_range(edit, line)
        user32.SendMessageW(edit, 0x00B1, a, b)
        time.sleep(0.5)
        c.ev('copy'); combo('ctrl', 'c')
        time.sleep(1.6)
    time.sleep(1.0)
    shot(f'{IME}-shelf-after-copy')
    wins = windows()
    say('windows', [(t, cl, r) for _, t, cl, r in wins][:40])
    shelf = [w_ for w_ in wins if w_[2].startswith('Qt') or 'Sakiyomi' in w_[2] or 'コピー' in w_[1]]
    say('shelf windows', shelf)
    if shelf:
        panel = [w_ for w_ in shelf if w_[2] == 'SakiyomiCopyShelfPanel'] or shelf
        x0, y0, x1, y1 = panel[0][3]
        c.ev('drag')
        drag(x0 + int(38 * S), y0 + int(101 * S), 420, wr2[1] + 200, 1.4)
        time.sleep(1.5)
        shot(f'{IME}-shelf-after-drag')
    c.done(window=wr, window2=wr2, wins=[(t, cl, r) for _, t, cl, r in wins])
    close(hw)
    run('taskkill', '/f', '/im', 'chrome.exe')
    # the shelf would stay on screen over the windows filmed next
    for _, title, cls, _r in windows():
        if cls.startswith('SakiyomiCopyShelf'):
            user32.PostMessageW(user32.FindWindowW(cls, None), 0x0010, 0, 0)
    time.sleep(1)
    ps("Get-CimInstance Win32_Process -Filter \"name='mozc_broker.exe'\" | "
       "Where-Object { $_.CommandLine -like '*copy_shelf*' } | "
       "ForEach-Object { Stop-Process -Id $_.ProcessId -Force }")
    time.sleep(1)
    say('after shelf', [(t, cl) for _, t, cl, _r in windows() if 'Shelf' in cl])


def scene_windows():
    for mode in ('config_dialog', 'welcome'):
        before = {x_[0] for x_ in windows()}
        subprocess.Popen([str(DIR / 'mozc_tool.exe'), f'--mode={mode}'])
        w = find(lambda w_: w_[0] not in before and w_[1] and w_[2] != 'Notepad', 20)
        time.sleep(3)
        say('window', mode, w)
        if w:
            shot(f'{IME}-{mode}', w[3], full=True)
            if mode == 'config_dialog':
                # the list of switches, scrolled slowly as a person would
                x0, y0, x1, y1 = w[3]
                mouse_move(x0 + (x1 - x0) * 0.6, y0 + (y1 - y0) * 0.5)
                c = Clip(f'{IME}-settings-scroll')
                time.sleep(1.0)
                # small steps, like a touchpad, so the list glides
                for _ in range(100):
                    c.ev('wheel'); wheel(0.1); time.sleep(0.045)
                time.sleep(1.0)
                c.done(window=w[3])
                shot(f'{IME}-{mode}-scrolled', w[3], full=True)
            user32.PostMessageW(w[0], 0x0010, 0, 0)
            time.sleep(1)


def scene_recap():
    for mode in ('monthly_recap',):
        before = {x_[0] for x_ in windows()}
        subprocess.Popen([str(DIR / 'mozc_tool.exe'), f'--mode={mode}'])
        w = find(lambda w_: w_[0] not in before and w_[1] and w_[2] != 'Notepad', 20)
        time.sleep(3)
        if w:
            shot(f'{IME}-{mode}', w[3], full=True)
            c = Clip(f'{IME}-recap-window')
            time.sleep(2)
            c.done(window=w[3])
            user32.PostMessageW(w[0], 0x0010, 0, 0)
            time.sleep(1)


# ---- the stories: a text lost and brought back from モジレコ; a report and an older copy ----
def changed_cluster(a, b, x_from):
    """Center of what changed between two grabs of one band, left of x_from excluded."""
    import numpy as np
    d = np.abs(np.asarray(a, dtype=int) - np.asarray(b, dtype=int)).sum(axis=2) > 60
    d[:, :x_from] = False
    ys, xs = np.nonzero(d)
    if not len(xs):
        return None
    left = xs.min()
    m = xs < left + 70            # the first word (コピー is left of 消す)
    return int(xs[m].mean()), int(ys[m].mean())


def copy_mark(base, now, width):
    """Where コピー is in the row: a gray mark drawn on the row, or the accent-colored
    word that shows under the pointer. Returns (x, y) in the band, or None."""
    import numpy as np
    def first_cluster(m):
        ys, xs = np.nonzero(m)
        if not len(xs):
            return None
        left = xs.min(); k = xs < left + 60
        return int(xs[k].mean()), int(ys[k].mean())
    lo, hi = int(width * 0.78), width - 30
    for img in (now, base):
        acc = (img[:, :, 2] > 170) & (img[:, :, 0] < 120) & (img[:, :, 1] < 170)
        acc[:, :lo] = False; acc[:, hi:] = False
        if acc.sum() > 20:
            return first_cluster(acc)
    bg = np.median(base.reshape(-1, 3), axis=0)
    gray = np.abs(base - bg).sum(axis=2) > 90
    gray[:, :lo] = False; gray[:, hi:] = False
    return first_cluster(gray) if gray.sum() > 15 else None


def scene_lost():
    """A reply is typed, then wiped out by mistake (Ctrl+A, Delete); モジレコ, opened
    from the あ menu, still has it: コピー, and Ctrl+V puts it back."""
    from PIL import ImageGrab
    import numpy as np
    hw, edit, wr, er = notepad(150, 110, 1500, 560)
    c = Clip(f'{IME}-lost')
    time.sleep(0.8)
    c.keys('raisyuunomokuyouhagogokaraaiteimasu.', 0.14)
    time.sleep(1.2)
    c.key('enter', 1.2)
    c.ev('select'); combo('ctrl', 'a'); time.sleep(0.7)
    c.ev('delete'); tap('del'); time.sleep(1.6)
    proc_, hh = host_window()
    ix, iy = tray_indicator()
    before = {x_[0] for x_ in windows()}
    c.ev('move'); glide(ix, iy, 1.0)
    time.sleep(0.35)
    c.ev('right-click'); right_click()
    item, mrect, names = menu_item(('モジレコ', 'Typing history'))
    time.sleep(0.6)
    win = None
    pick = None
    if item:
        c.ev('move-item'); glide((item[0] + item[2]) // 2, (item[1] + item[3]) // 2, 0.6)
        time.sleep(0.35)
        c.ev('click'); left_click()
        win = find(lambda w_: w_[0] not in before and w_[1] and w_[2] not in ('Notepad', '#32768', 'MioPromoHost'), 20)
        c.ev('opened')
        time.sleep(1.6)
    if win:
        x0, y0, x1, y1 = win[3]
        im = np.asarray(ImageGrab.grab(bbox=win[3], all_screens=True).convert('RGB')).astype(int)
        # the last line of text in the list is the reply just typed
        dark = (im.sum(axis=2) < 250)[:, int(130 * S / 1.75 * 1.75 * 0 + 140):int((x1 - x0) * 0.6)]
        rows = [y for y in range(int(250 * S / 1.75), int((y1 - y0) * 0.86)) if dark[y].sum() > 2]
        say('lost rows', rows[:2], rows[-2:] if rows else None)
        if rows:
            last = [rows[-1]]
            for y in reversed(rows[:-1]):
                if last[-1] - y > 3:
                    break
                last.append(y)
            ry = (last[0] + last[-1]) // 2
            tx = x0 + int(320 * S / 1.75)
            base = im[ry - 22: ry + 22]
            c.ev('hover'); glide(tx, y0 + ry, 0.7)
            time.sleep(0.7)
            band = (x0, y0 + ry - 22, x1, y0 + ry + 22)
            now = np.asarray(ImageGrab.grab(bbox=band, all_screens=True).convert('RGB')).astype(int)
            pick = copy_mark(base, now, x1 - x0)
            say('lost pick', pick)
            if pick:
                px, py = x0 + pick[0], band[1] + pick[1]
            else:
                px, py = x0 + 1096, y0 + ry
            c.ev('move-copy'); glide(px, py, 0.6)
            time.sleep(0.35)
            c.ev('copy'); left_click()
            time.sleep(1.6)
            shot(f'{IME}-lost-copied', win[3], full=True)
        user32.PostMessageW(win[0], 0x0010, 0, 0)
        c.ev('closed')
        time.sleep(0.6)
    proc_.kill()
    time.sleep(0.6)
    focus(hw)
    time.sleep(0.4)
    click(er[0] + 300, er[1] + 60)
    time.sleep(0.3)
    mouse_move(1915, 560)
    time.sleep(0.6)
    c.ev('paste'); combo('ctrl', 'v')
    time.sleep(2.5)
    c.done(window=wr, edit=er, menu=mrect, item=item, names=names, opened=win[3] if win else None)
    shot(f'{IME}-lost-after', wr, full=True)
    close(hw)


def scene_report():
    """Three lines copied for a report; the first of them, now the oldest on the shelf,
    is dragged into the report."""
    text = '売上は12%増えました。\r\n新しい店は6月に開きます。\r\n回答は320件でした。'
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=copy_shelf'])
    time.sleep(3)
    hw, edit, wr, er = notepad(80, 90, 1250, 440, text)
    page = W / 'report.html'
    page.write_text('<!doctype html><meta charset=utf-8><title>報告書</title>'
                    '<style>html,body{margin:0;height:100%;background:#fff}'
                    'textarea{box-sizing:border-box;width:100%;height:100%;border:0;outline:0;'
                    'padding:12px 14px;font:36px "Yu Gothic UI",sans-serif;color:#1d2125;resize:none}</style>'
                    '<textarea autofocus>4月のまとめ\n</textarea>', encoding='utf-8')
    chrome = r'C:\Program Files\Google\Chrome\Application\chrome.exe'
    before = {x_[0] for x_ in windows()}
    subprocess.Popen([chrome, f'--app={page.as_uri()}', '--no-first-run', '--no-default-browser-check',
                      '--disable-features=Translate', f'--user-data-dir={W / "chrome2"}',
                      '--window-position=46,330', '--window-size=572,220'])
    cw = find(lambda w_: w_[0] not in before and '報告書' in w_[1], 30)
    time.sleep(2)
    if cw:
        place(cw[0], 80, 580, 1100, 390)
        time.sleep(0.5)
        cw = find(lambda w_: w_[0] == cw[0], 5) or cw
    wr2 = cw[3] if cw else (80, 580, 1180, 970)
    focus(hw)
    c = Clip(f'{IME}-report')
    time.sleep(0.8)
    for line in range(3):
        a, b = line_range(edit, line)
        user32.SendMessageW(edit, 0x00B1, a, b)
        time.sleep(0.5)
        c.ev('copy'); combo('ctrl', 'c')
        time.sleep(1.6)
    time.sleep(1.0)
    wins = windows()
    panel = [w_ for w_ in wins if w_[2] == 'SakiyomiCopyShelfPanel']
    if panel:
        x0, y0, x1, y1 = panel[0][3]
        # the newest card is on top; the third one down is the first line copied
        shot(f'{IME}-report-shelf', panel[0][3], full=True)
        c.ev('drag')
        drag(x0 + int(38 * S), y0 + int(101 * S) + int(112 * S), 420, wr2[1] + 200, 1.6)
        time.sleep(1.5)
        shot(f'{IME}-report-after-drag')
    c.done(window=wr, window2=wr2, panel=panel[0][3] if panel else None)
    close(hw)
    run('taskkill', '/f', '/im', 'chrome.exe')
    for _, title, cls, _r in windows():
        if cls.startswith('SakiyomiCopyShelf'):
            user32.PostMessageW(user32.FindWindowW(cls, None), 0x0010, 0, 0)
    time.sleep(1)


# ---- opening the windows the way a user does: the あ in the taskbar, right click ----
def glide(x1, y1, seconds=0.7, steps=40):
    pt = wintypes.POINT(); user32.GetCursorPos(ctypes.byref(pt))
    x0, y0 = pt.x, pt.y
    for i in range(1, steps + 1):
        u = i / steps
        e = u * u * (3 - 2 * u)
        move_abs(x0 + (x1 - x0) * e, y0 + (y1 - y0) * e)
        time.sleep(seconds / steps)


def right_click():
    mouse(0x0008); time.sleep(0.06); mouse(0x0010)


def left_click():
    mouse(0x0002); time.sleep(0.06); mouse(0x0004)


def tray_indicator():
    """Where the input indicator (あ / A) sits in the taskbar."""
    found = None
    try:
        from pywinauto import Desktop
        tb = Desktop(backend='uia').window(class_name='Shell_TrayWnd')
        rows = []
        for e in tb.descendants():
            try:
                r = e.rectangle()
                info = (e.window_text(), e.element_info.class_name, e.element_info.automation_id,
                        (r.left, r.top, r.right, r.bottom))
            except Exception:
                continue
            rows.append(info)
            name = (info[0] or '') + ' ' + (info[2] or '')
            if found is None and any(k in name for k in ('入力', 'Input', 'IME', 'ひらがな', '日本語')):
                found = info[3]
        say('taskbar uia', rows[:120])
    except Exception as e:
        say('uia failed', repr(e))
    say('indicator', found)
    if found and found[2] - found[0] < 200:
        return (found[0] + found[2]) // 2, (found[1] + found[3]) // 2
    return 1519, 1039


_u = ctypes.WinDLL('user32')
_u.SendMessageW.restype = ctypes.c_void_p
_u.SendMessageW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
_u.GetMenuItemCount.argtypes = (ctypes.c_void_p,)
_u.GetMenuStringW.argtypes = (ctypes.c_void_p, wintypes.UINT, wintypes.LPWSTR, ctypes.c_int, wintypes.UINT)
_u.GetMenuItemRect.argtypes = (wintypes.HWND, ctypes.c_void_p, wintypes.UINT, ctypes.POINTER(wintypes.RECT))


def menu_item(label, timeout=5):
    """Finds the open context menu and the screen rectangle of its item."""
    end = time.time() + timeout
    while time.time() < end:
        for h, t, cls, r in windows():
            if cls == '#32768':
                hm = _u.SendMessageW(h, 0x01E1, 0, 0)  # MN_GETHMENU
                n = _u.GetMenuItemCount(hm)
                names = []
                for i in range(max(0, n)):
                    b = ctypes.create_unicode_buffer(128)
                    _u.GetMenuStringW(hm, i, b, 128, 0x0400)
                    names.append(b.value)
                    if any(l_ in b.value for l_ in label):
                        rc = wintypes.RECT()
                        _u.GetMenuItemRect(None, hm, i, ctypes.byref(rc))
                        say('menu', names, 'item', i, (rc.left, rc.top, rc.right, rc.bottom), 'menu', r)
                        return (rc.left, rc.top, rc.right, rc.bottom), r, names
                say('menu items', names, r)
        time.sleep(0.2)
    return None, None, None


def host_window():
    """The Japanese-reading text window (host.py) in place of Notepad."""
    before = {x_[0] for x_ in windows()}
    p = subprocess.Popen([sys.executable, str(pathlib.Path(__file__).with_name('host.py'))])
    win = find(lambda w_: w_[2] == 'MioPromoHost' and w_[0] not in before, 20)
    hw = win[0]
    focus(hw)
    edit = child_edit(hw)
    hkl = user32.LoadKeyboardLayoutW('00000411', 1)
    user32.PostMessageW(hw, 0x0050, 0, hkl)
    time.sleep(0.8)
    r = wintypes.RECT(); user32.GetWindowRect(edit, ctypes.byref(r))
    click(r.left + 600, r.bottom - 60)
    time.sleep(0.4)
    mouse_move(1915, 560)
    ime_open(edit, True)
    time.sleep(0.6)
    say('host', hex(hw), 'layout', keyboard_layout(hw), 'ime', ime_status(edit))
    return p, hw


def open_from_menu(clip_name, labels, after):
    proc_, hw = host_window()
    r_ = wintypes.RECT(); user32.GetWindowRect(hw, ctypes.byref(r_))
    wr = (r_.left, r_.top, r_.right, r_.bottom)
    ix, iy = tray_indicator()
    shot(f'{IME}-tray-before', full=True)
    before = {x_[0] for x_ in windows()}
    c = Clip(clip_name)
    time.sleep(1.0)
    c.ev('move'); glide(ix, iy, 1.0)
    time.sleep(0.35)
    c.ev('right-click'); right_click()
    item, mrect, names = menu_item(labels)
    time.sleep(0.6)
    shot(f'{IME}-{clip_name}-menu', full=True)
    win = None
    if item:
        c.ev('move-item'); glide((item[0] + item[2]) // 2, (item[1] + item[3]) // 2, 0.6)
        time.sleep(0.35)
        c.ev('click'); left_click()
        win = find(lambda w_: w_[0] not in before and w_[1] and w_[2] not in ('Notepad', '#32768'), 20)
        c.ev('opened')
        time.sleep(1.5)
        if win:
            after(c, win)
    c.done(window=wr, menu=mrect, item=item, names=names, opened=win[3] if win else None)
    if win:
        shot(f'{IME}-{clip_name}-window', win[3], full=True)
        user32.PostMessageW(win[0], 0x0010, 0, 0)
    time.sleep(1)
    if not item:
        tap('esc')
    proc_.kill()
    time.sleep(0.8)


def after_history(c, win):
    x0, y0, x1, y1 = win[3]
    glide(x1 - 62, y0 + (y1 - y0) * 0.65, 0.5)
    time.sleep(0.4)
    for _ in range(80):
        c.ev('wheel'); wheel(0.1); time.sleep(0.04)
    time.sleep(1.2)


def after_settings(c, win):
    x0, y0, x1, y1 = win[3]
    glide(x0 + (x1 - x0) * 0.6, y0 + (y1 - y0) * 0.5, 0.5)
    time.sleep(0.4)
    for _ in range(100):
        c.ev('wheel'); wheel(0.1); time.sleep(0.045)
    time.sleep(1.0)


def scene_menus():
    open_from_menu(f'{IME}-menu-history', ('モジレコ', 'Typing history'), after_history)
    open_from_menu(f'{IME}-menu-settings', ('の設定', 'Settings'), after_settings)
    open_from_menu(f'{IME}-menu-shelf', ('コピー棚', 'Copy shelf'), after_still)


def after_still(c, win):
    time.sleep(3.0)


def scene_menu_recap():
    # after the long typing, so the window has this month's numbers
    open_from_menu(f'{IME}-menu-recap', ('月末まとめ', 'Monthly recap'), after_still)


def scene_toast():
    """The small window mio shows when a month ends, then 見る. Started here by hand
    (the converter starts it the same way at the end of the month)."""
    proc_, hw = host_window()
    r_ = wintypes.RECT(); user32.GetWindowRect(hw, ctypes.byref(r_))
    wr = (r_.left, r_.top, r_.right, r_.bottom)
    time.sleep(0.6)
    before = {x_[0] for x_ in windows()}
    c = Clip(f'{IME}-toast')
    time.sleep(0.8)
    c.ev('toast'); subprocess.Popen([str(DIR / 'mozc_tool.exe'), '--mode=monthly_recap_toast'])
    t = find(lambda w_: w_[0] not in before and w_[2] != 'Notepad' and w_[3][2] - w_[3][0] < 900, 20)
    say('toast', t)
    time.sleep(1.6)
    shot(f'{IME}-toast-shown', full=True)
    win = None
    if t:
        x0, y0, x1, y1 = t[3]
        # 見る is the left one of the two buttons at the bottom right; found from the picture
        bx, by = button_left_of_pair(t[3])
        before2 = {x_[0] for x_ in windows()}
        c.ev('move'); glide(bx, by, 0.9)
        time.sleep(0.35)
        c.ev('click'); left_click()
        win = find(lambda w_: w_[0] not in before2 and w_[1] and w_[2] not in ('Notepad',)
                   and w_[3][2] - w_[3][0] > 500, 20)
        c.ev('opened')
        time.sleep(3.5)
    c.done(window=wr, toast=t[3] if t else None, opened=win[3] if win else None)
    if win:
        shot(f'{IME}-toast-window', win[3], full=True)
        user32.PostMessageW(win[0], 0x0010, 0, 0)
    time.sleep(1)
    proc_.kill()
    time.sleep(0.8)


def button_left_of_pair(box):
    from PIL import ImageGrab
    x0, y0, x1, y1 = box
    im = ImageGrab.grab(bbox=box, all_screens=True).convert('RGB')
    w, h = im.size
    # the 見る button is filled with the accent blue
    xs, ys = [], []
    for y in range(h // 2, h):
        for x in range(0, w, 2):
            r, g, b = im.getpixel((x, y))
            if b > 180 and r < 90 and g < 140:
                xs.append(x); ys.append(y)
    if xs:
        return x0 + (min(xs) + max(xs)) // 2, y0 + (min(ys) + max(ys)) // 2
    return x0 + w - int(150 * S), y0 + h - int(30 * S)


def main():
    set_resolution(1920, 1080)
    time.sleep(2)
    notepad_style()
    if IME != 'msime':
        install()
    languages()
    clean_desktop()
    import imageio_ffmpeg
    dpi_aware_exe(imageio_ffmpeg.get_ffmpeg_exe())
    say('scale', set_scale(SCALE), screen_size())
    time.sleep(3)
    shot('desktop')
    if IME == 'recap':
        steps = [scene_warm, scene_memo, scene_recap]
    elif IME == 'typoprobe':
        steps = [scene_warm, scene_typoprobe]
    elif IME == 'menus':
        steps = [scene_warm, scene_auto, scene_sentences, scene_history, scene_menus]
    elif IME == 'ui':
        steps = [scene_warm, scene_sentences, scene_history, scene_shelf, scene_menus, scene_windows]
    elif IME == 'uimonth':
        steps = [scene_warm, scene_month, scene_toast, scene_menu_recap, scene_recap]
    elif IME == 'uistory':
        steps = [scene_warm, scene_lost, scene_report]
    elif IME == 'uimenus':
        steps = [scene_warm, scene_sentences, scene_history, scene_menus]
    elif IME == 'uirecap':
        steps = [scene_warm, scene_memo, scene_toast, scene_menu_recap, scene_recap]
    elif IME == 'msime':
        steps = [scene_warm, scene_sentences]
    else:
        steps = [scene_warm, scene_auto, scene_typo, scene_sentences,
                 scene_history, scene_shelf, scene_windows]
    for s in steps:
        try:
            s()
        except Exception as e:
            say('FAILED', s.__name__, repr(e))
            shot('failed-' + s.__name__)
    dump(f'{IME}-meta.json', json.dumps(meta, ensure_ascii=False).encode())
    for p in sorted(W.glob(f'{IME}-*.mp4')):
        dump(p.name, p.read_bytes(), 'VID')


if __name__ == '__main__':
    main()

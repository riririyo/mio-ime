"""live.py WORKDIR: a seat at a test machine with mio installed.

Takes rounds from the branch wip/try-in (cmd.json: {"n": 12, "ops": [...]}),
does them with real key and mouse events, and puts the text, the times and a
picture of the screen on wip/try-out. The ops are listed in do()."""
import ctypes, io, json, os, pathlib, random, re, subprocess, sys, time, winreg
from ctypes import wintypes
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winput import *  # noqa
from winput import _send
from PIL import Image, ImageGrab

W = pathlib.Path(sys.argv[1]).resolve()
HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')
RUN = os.environ.get('GITHUB_RUN_ID', 'x')
OUT = REPO / 'out'
SIZE = (1366, 768)
HKL = None
AGAIN = len(sys.argv) > 2
random.seed(7)


def run(*a, timeout=600, **k): return subprocess.run(a, capture_output=True, timeout=timeout, **k)
def ps(c):
    r = run('powershell', '-NoProfile', '-Command', c)
    return (r.stdout + r.stderr).decode('mbcs', 'replace').strip()
def git(*a, cwd=REPO):
    r = run('git', *a, cwd=str(cwd))
    return r.returncode, r.stdout.decode('utf-8', 'replace'), r.stderr.decode('utf-8', 'replace')


# ---- the machine ----
def prepare():
    global HKL
    key = r'Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key) as k:
        for n in ('AppsUseLightTheme', 'SystemUsesLightTheme'):
            winreg.SetValueEx(k, n, 0, winreg.REG_DWORD, 1)
    ps('Set-Culture ja-JP; Set-WinUILanguageOverride ja-JP; Set-TimeZone -Id "Tokyo Standard Time"')
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Control Panel\Desktop') as k:
        winreg.SetValueEx(k, 'PreferredUILanguages', 0, winreg.REG_MULTI_SZ, ['ja-JP'])
    set_resolution(*SIZE)
    for h, title, cls, _ in windows():
        if cls not in ('Shell_TrayWnd', 'Progman', 'WorkerW') and title: user32.ShowWindow(h, 6)
    before = {(t[0], t[1]) for t in tips()}
    r = run('msiexec', '/i', str(W / 'app.msi'), '/qn', '/norestart')
    new = [t for t in tips() if (t[0], t[1]) not in before]
    say('install', r.returncode, new, ps(f"(Get-Item '{DIR}\\mozc_server.exe').VersionInfo.FileVersion"))
    clsid, prof, _ = new[0]
    install_tip(clsid, prof)
    tip = f'0411:{clsid}{prof}'
    say(ps("$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
           f"$l[0].InputMethodTips.Add('{tip}'); Set-WinUserLanguageList $l -Force; "
           f"Set-WinDefaultInputMethodOverride -InputTip '{tip}'")[-300:])
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
    HKL = user32.LoadKeyboardLayoutW('00000411', 1)
    time.sleep(8)


# ---- keys, at the pace of a hand ----
PACE = 0.13
stat = dict(keys=0, busy=0.0)
NAMED = {'enter': 0x0D, 'bs': 0x08, 'esc': 0x1B, 'tab': 0x09, 'space': 0x20, 'left': 0x25, 'up': 0x26,
         'right': 0x27, 'down': 0x28, 'end': 0x23, 'home': 0x24, 'del': 0x2E, 'zen': 0xF3, 'win': 0x5B,
         'henkan': 0x1C, 'muhenkan': 0x1D, 'caps': 0xF0, 'pgdn': 0x22, 'pgup': 0x21, 'apps': 0x5D, 'printscreen': 0x2C}
for _i in range(1, 13): NAMED[f'f{_i}'] = 0x6F + _i
MODS = {'c': 0x11, 's': 0x10, 'a': 0x12, 'w': 0x5B}


def press(vk, mods=()):
    for m in mods: _send(m); time.sleep(0.03)
    _send(vk); time.sleep(random.uniform(0.02, 0.05)); _send(vk, True)
    for m in reversed(mods): time.sleep(0.02); _send(m, True)
    stat['keys'] += 1


def gap(k=1.0):
    time.sleep(max(0.03, random.lognormvariate(0, 0.35) * PACE * k))


def keys(s):
    """Text and {names}: {enter} {bs*4} {c-a} {s-left*3} {w500} (a rest in ms)."""
    for tok in re.findall(r'\{[^}]+\}|.', s, re.S):
        if tok[0] == '{' and len(tok) > 1:
            name, _, times = tok[1:-1].partition('*')
            if re.fullmatch(r'w\d+', name): time.sleep(int(name[1:]) / 1000); continue
            mods = []
            while len(name) > 2 and name[1] == '-' and name[0] in MODS: mods.append(MODS[name[0]]); name = name[2:]
            vk = NAMED.get(name) or vk_of(name)
            for _ in range(int(times or 1)): press(vk, mods); gap(1.1)
            continue
        if tok == ' ': vk, sh = 0x20, False
        elif tok.isalnum() and tok.isascii(): vk, sh = ord(tok.upper()), tok.isupper()
        else:
            v = user32.VkKeyScanExW(ctypes.c_wchar(tok), ctypes.c_void_p(HKL))
            vk, sh = v & 0xFF, bool(v & 0x100)
        press(vk, [0x10] if sh else [])
        gap(1.5 if tok in '.,' else 1.0)


# ---- what is on the screen ----
def front(): return user32.GetForegroundWindow()


def text():
    """The text where the caret is, what is still being typed included."""
    h = front(); e = child_edit(h)
    # the practice pages say in the window title what stands in the box
    n = user32.GetWindowTextLengthW(h); b = ctypes.create_unicode_buffer(n + 1); user32.GetWindowTextW(h, b, n + 1)
    if '\u2063' in b.value: return b.value.split('\u2063')[1].replace('\u23ce', '\n')
    if e:
        n = user32.SendMessageW(e, 0x000E, 0, 0); b = ctypes.create_unicode_buffer(n + 2)
        user32.SendMessageW(e, 0x000D, n + 1, b); return b.value.replace('\r\n', '\n').replace('\r', '\n')
    try:
        from pywinauto.uia_defines import IUIA
        f = IUIA().iuia.GetFocusedElement(); d = IUIA().UIA_dll
        try: return f.GetCurrentPattern(10002).QueryInterface(d.IUIAutomationValuePattern).CurrentValue or ''
        except Exception: pass
        return f.GetCurrentPattern(10014).QueryInterface(d.IUIAutomationTextPattern).DocumentRange.GetText(-1)
    except Exception as x:
        global uia_error
        uia_error = repr(x)[:200]
        return ''


uia_error = None


def added(a, b):
    if len(a) >= 140 and len(b) >= 140 and a[:12] != b[:12]:   # the title holds the last 150 letters only
        k = max(range(150), key=lambda k: next((i for i, (x, y) in enumerate(zip(a[k:], b)) if x != y), len(a[k:])))
        a = a[k:]
    i = 0
    while i < min(len(a), len(b)) and a[i] == b[i]: i += 1
    j = 0
    while j < min(len(a), len(b)) - i and a[-1 - j] == b[-1 - j]: j += 1
    return b[i:len(b) - j]


def picture(path, box=None, scale=1):
    im = ImageGrab.grab(bbox=box, all_screens=True).convert('RGB')
    if scale != 1: im = im.resize((int(im.width * scale), int(im.height * scale)), Image.LANCZOS)
    im.quantize(128, method=Image.Quantize.FASTOCTREE, dither=0).save(path, optimize=True)


def openapp(what):
    before = {w[0] for w in windows()}
    edge = r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'
    flags = ['--no-first-run', '--no-default-browser-check', '--disable-sync', '--disable-features=Translate,msEdgeSidebarV2,msUndersideButton,msCopilotUI', '--hide-crash-restore-bubble', f'--user-data-dir={W / "edge"}', '--new-window']
    if what.endswith('.html'): subprocess.Popen([edge, *flags, (HERE / what).as_uri()])
    elif what == 'edge': subprocess.Popen([edge, *flags, 'about:blank'])
    elif what == 'notepad': subprocess.Popen(['notepad.exe'])
    elif what == 'explorer':
        d = pathlib.Path(os.environ['USERPROFILE']) / 'Documents'; d.mkdir(exist_ok=True); subprocess.Popen(['explorer.exe', str(d)])
    else: raise ValueError(what)
    if what == 'edge' or what.endswith('.html'): time.sleep(4)
    w = find(lambda w: w[0] not in before and w[1] and ('Edge' in w[1] or 'Notepad' in w[1] or what == 'explorer') and w[3][2] - w[3][0] > 200 and w[2] != 'ConsoleWindowClass', 25)
    if w: place(w[0], 60, 30, 1000, 660); focus(w[0]); tap('esc'); time.sleep(1.5)
    return w and w[1]


class Stop(Exception): pass


def do(op, log, d):
    """t: keys. c: keys, then Space, look, and Enter if it reads as wanted (else stop and ask).
    blind: Enter without looking. open/click/drag/move/wheel/wait/shot/film/front/pace."""
    global PACE
    r = dict(op); log.append(r); t0 = time.monotonic()
    if 'pace' in op: PACE = op['pace']
    elif 't' in op:
        a = text(); keys(op['t']); time.sleep(op.get('look', 0.25)); r['added'] = added(a, text())
    elif 'c' in op:
        # sp: how often Space is pressed before looking; no Enter when it reads wrong
        a = text(); blindapp = child_edit(front()) is not None
        keys(op['c']); r['typed'] = b = added(a, text())
        for _ in range(op.get('sp', 0)):
            t1 = time.monotonic(); press(0x20)
            while added(a, text()) == b and time.monotonic() - t1 < 0.9: time.sleep(0.01)
            r['ms'] = round((time.monotonic() - t1) * 1000); b = added(a, text())
        if not op.get('blind'): time.sleep(op.get('look') or random.uniform(0.3, 0.6))
        r['now'] = added(a, text()); ok = r['now'] in op['want']
        if not ok and not blindapp and not op.get('blind'):
            # it looks wrong: the eyes stay on it for a moment, and it may put itself right
            t1 = time.monotonic(); r['first'] = r['now']
            while not ok and time.monotonic() - t1 < op.get('stare', 1.0):
                time.sleep(0.04); r['now'] = added(a, text()); ok = r['now'] in op['want']
            r['fixed'] = round((time.monotonic() - t1) * 1000) if ok else None
        if op.get('blind') or blindapp or ok:
            press(0x0D); time.sleep(0.12); r['done'] = added(a, text()); ok = r['done'].rstrip('\n') in op['want']; gap()
        r['ok'] = ok
        if not ok: r['s'] = round(time.monotonic() - t0, 2); stat['busy'] += time.monotonic() - t0; raise Stop
    elif 'open' in op: r['title'] = openapp(op['open']); return
    elif 'front' in op:
        w = find(lambda w: op['front'] in w[1], 5); r['found'] = bool(w)
        if w: focus(w[0]); time.sleep(0.4)
        return
    elif 'click' in op:
        x, y = op['click']; b = op.get('b', 'left')
        mouse_move(x - 30, y - 12); time.sleep(0.15); move_abs(x, y); time.sleep(0.2)
        dn, up = (0x0008, 0x0010) if b == 'right' else (0x0002, 0x0004)
        for _ in range(2 if b == 'double' else 1): mouse(dn); time.sleep(0.06); mouse(up); time.sleep(0.08)
        time.sleep(op.get('look', 0.7))
    elif 'drag' in op: drag(*op['drag']); time.sleep(0.5)
    elif 'move' in op: move_abs(*op['move']); time.sleep(op.get('look', 0.6))
    elif 'wheel' in op: wheel(op['wheel']); time.sleep(0.5)
    elif 'shelf' in op: subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=copy_shelf']); time.sleep(4); return
    elif 'tool' in op: subprocess.Popen([str(DIR / 'mozc_tool.exe'), '--mode=' + op['tool']]); time.sleep(3); return
    elif 'who' in op:
        q = ctypes.c_int(); ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(q))
        r['state'] = q.value; r['marker'] = (pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow/Mozc/welcome_shown.txt').exists()
        r['procs'] = ps("Get-CimInstance Win32_Process | ? { $_.Name -match 'moz|llama' } | % { $_.Name + ' ' + (($_.CommandLine -split '\"')[-1]) + ' ' + [int]($_.WorkingSetSize/1MB) + 'MB' }"); return
    elif 'hid' in op:
        o = []
        def cb(h, _):
            pid = wintypes.DWORD(); user32.GetWindowThreadProcessId(h, ctypes.byref(pid)); o.append((h, pid.value)); return True
        user32.EnumWindows(EnumWindowsProc(cb), 0)
        ids = {int(x.split()[0]): x for x in ps("Get-Process mozc_tool -EA 0 | % { '' + $_.Id + ' cpu' + $_.CPU + ' ' + $_.Responding }").splitlines() if x.strip()}
        r['ids'] = list(ids.values()); r['wins'] = []
        for h, pid in o:
            if pid not in ids: continue
            t = ctypes.create_unicode_buffer(200); user32.GetWindowTextW(h, t, 200); c = ctypes.create_unicode_buffer(100); user32.GetClassNameW(h, c, 100)
            b = wintypes.RECT(); user32.GetWindowRect(h, ctypes.byref(b))
            r['wins'].append([pid, t.value, c.value, bool(user32.IsWindowVisible(h)), [b.left, b.top, b.right, b.bottom]])
        return
    elif 'ls' in op:
        r['ls'] = ps("Get-ChildItem -Recurse $env:USERPROFILE\\AppData\\LocalLow | ? { $_.Name -match 'welcome|config1|recap|history' } | % { $_.FullName }"); return
    elif 'kill' in op: run('taskkill', '/f', '/im', 'mozc_tool.exe'); return
    elif 'wait' in op: time.sleep(op['wait']); return
    elif 'shot' in op: picture(d / f"{op['shot']}.png", op.get('box')); return
    elif 'film' in op:
        # keys with a picture after each: how it looks while typing
        box = op.get('box') or [60, 30, 1060, 330]; ims = []
        for tok in re.findall(r'\{[^}]+\}|.', op['film']):
            keys(tok); time.sleep(0.05); ims.append(ImageGrab.grab(bbox=box).convert('RGB'))
        ims = ims[-(op.get('last', 12)):]; w, h = ims[0].size
        s = Image.new('RGB', (w, h * len(ims)))
        for i, im in enumerate(ims): s.paste(im, (0, i * h))
        s.quantize(64, method=Image.Quantize.FASTOCTREE, dither=0).save(d / f"film-{len(log)}.png", optimize=True)
    r['s'] = round(time.monotonic() - t0, 2)
    if any(k in op for k in ('t', 'c', 'film', 'click', 'drag', 'wheel')): stat['busy'] += time.monotonic() - t0


# ---- rounds ----
def send(n, msg):
    git('add', '-A', cwd=OUT); git('commit', '-q', '-m', msg, cwd=OUT)
    for _ in range(3):
        c, _, e = git('push', '-q', 'origin', 'HEAD:refs/heads/wip/try-out', cwd=OUT)
        if c == 0: return
        time.sleep(1)
    say('push failed', re.sub(r'https://\S+', 'URL', e)[-300:])


def main():
    global HKL
    if AGAIN:
        HKL = user32.LoadKeyboardLayoutW('00000411', 1); st = json.loads((W / 'state.json').read_text()); stat.update(st['stat'])
        d = OUT / f'r{RUN}'; return rounds(d, st['done'])
    prepare()
    git('config', 'user.name', 'mio test machine'); git('config', 'user.email', 'noreply@anthropic.com')
    c, _, _ = git('fetch', '-q', '--depth', '1', 'origin', 'wip/try-out')
    if c == 0: git('worktree', 'add', '-q', '--detach', str(OUT), 'FETCH_HEAD')
    else:
        git('worktree', 'add', '-q', '--detach', str(OUT)); git('checkout', '-q', '--orphan', 'tryout', cwd=OUT)
        git('rm', '-rfq', '--cached', '.', cwd=OUT)
        for p in OUT.iterdir():
            if p.name != '.git': run('cmd', '/c', 'rmdir' if p.is_dir() else 'del', *(['/s', '/q'] if p.is_dir() else ['/q']), str(p))
    d = OUT / f'r{RUN}'; d.mkdir(parents=True, exist_ok=True)
    picture(d / '000.png')
    (d / '000.json').write_text(json.dumps(dict(n=0, ready=True)), 'utf-8'); send(0, 'ready')
    say('ready'); rounds(d, 0)


def rounds(d, done):
    idle = time.time()
    while time.time() - idle < 45 * 60:
        c, _, _ = git('fetch', '-q', '--depth', '1', 'origin', 'wip/try-in')
        o = git('show', 'FETCH_HEAD:cmd.json')[1] if c == 0 else ''
        try: cmd = json.loads(o)
        except ValueError: cmd = {}
        if str(cmd.get('run')) != RUN or cmd.get('n', 0) <= done: time.sleep(0.7); continue
        done, idle = cmd['n'], time.time(); log = []; left = 0; err = None
        for i, op in enumerate(cmd['ops']):
            if op.get('reload'):
                git('fetch', '-q', '--depth', '1', 'origin', 'wip/try-hour'); git('checkout', '-q', 'FETCH_HEAD', '--', 'tools')
                (W / 'state.json').write_text(json.dumps(dict(done=done, stat=stat))); send(done, 'reload')
                sys.exit(subprocess.call([sys.executable, '-u', str(HERE / 'live.py'), str(W), 'again']))
            if op.get('quit'): send(done, 'end'); say('END', stat); return
            try: do(op, log, d)
            except Stop: left = len(cmd['ops']) - i - 1; break
            except Exception as x: err = repr(x); left = len(cmd['ops']) - i - 1; break
        try: t = text()
        except Exception as x: t = repr(x)
        picture(d / f'{done:03}.png')
        res = dict(n=done, log=log, left=left, err=err, text=t[-700:], keys=stat['keys'], busy=round(stat['busy']), uia=uia_error)
        (d / f'{done:03}.json').write_text(json.dumps(res, ensure_ascii=False), 'utf-8')
        say(done, 'keys', stat['keys'], 'busy', round(stat['busy']), 'left', left, err); send(done, f'round {done}')


import traceback
try: main()
except BaseException: traceback.print_exc()
os._exit(0)

"""pair.py WORKDIR MODE GROUPS: types cases.json (written for this test) and the public
AJIMEE-Bench (azooKey, CC BY-SA 3.0, fetched when it runs) into Notepad with w/x.msi.
MODE enter|enter2|space1|space2|fast|ms"""
import ctypes, glob, json, os, pathlib, random, re, statistics, subprocess, sys, time
from ctypes import wintypes
for _d in (1, 0): sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[_d]))
from winput import *  # noqa
from winput import _send
from keys import romaji
from norm import norm
HERE = pathlib.Path(__file__).resolve().parent
W = pathlib.Path(sys.argv[1]).resolve(); SIDE, MODE = 'a', sys.argv[2]
LOW = pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow'
MS_TIP = '0411:{03B5835F-F03C-411B-9CE2-AA23E1171E36}{A76C93D9-5523-4E90-AAFA-4DB112F9AC76}'
GAP = 0.06
edit = hw = None
rows = []
CASES = [c for c in json.loads((HERE / 'cases.json').read_text('utf-8')) if not c.get('skip')]
for i, x in enumerate(json.loads((W / 'aj.json').read_text('utf-8'))):
    k = romaji(x['input'])
    if not x['context_text'] and not re.search(r'[^a-z\-,./0-9]', k):
        CASES.append(dict(g='bench', id=f'bench{i:03}', want=x['expected_output'], keys=k, ctx=None, orig=None))


ALL = CASES
if len(sys.argv) > 3: CASES = [c for c in CASES if c['g'].split('-')[0] in sys.argv[3].split(',')]


def run(*a, timeout=600): return subprocess.run(a, capture_output=True, timeout=timeout)
def ps(c):
    r = run('powershell', '-NoProfile', '-Command', c); return (r.stdout + r.stderr).decode('mbcs', 'replace').strip()
def text():
    n = user32.SendMessageW(edit, 0x000E, 0, 0); b = ctypes.create_unicode_buffer(n + 2)
    user32.SendMessageW(edit, 0x000D, n + 1, b); return b.value


def install():
    before = {(t[0], t[1]) for t in tips()}
    r = run('msiexec', '/i', str(W / 'x.msi'), '/qn', '/norestart')
    new = [t for t in tips() if (t[0], t[1]) not in before]
    say('install', r.returncode, new)
    clsid, prof, _ = new[0]
    install_tip(clsid, prof)
    tip = f'0411:{clsid}{prof}'
    say(ps("$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
           f"$l[0].InputMethodTips.Add('{tip}'); $l[0].InputMethodTips.Add('{MS_TIP}'); "
           f"$l.Add('en-US'); Set-WinUserLanguageList $l -Force; Set-WinDefaultInputMethodOverride -InputTip '{tip}'")[-300:])
    broker = [p for b in (r'C:\Program Files', r'C:\Program Files (x86)') for p in glob.glob(b + r'\*\*_broker.exe')]
    say('broker', broker)
    d = pathlib.Path(broker[0]).parent
    say(ps(f"Get-ChildItem '{d}\\*.exe' | % {{ $_.Name + ' ' + $_.VersionInfo.FileVersion }}"))
    if SIDE == 'a':
        (LOW / 'Mozc').mkdir(parents=True, exist_ok=True); (LOW / 'Mozc/welcome_shown.txt').write_text('1')
    subprocess.Popen([broker[0], '--mode=prelaunch_processes']); time.sleep(12)
    return d, broker[0]


def notepad():
    global edit, hw
    before = {x[0] for x in windows()}
    subprocess.Popen(['notepad.exe'])
    hw = find(lambda w: w[2] == 'Notepad' and w[0] not in before, 20)[0]
    place(hw, 100, 80, 900, 300); focus(hw); edit = child_edit(hw)
    user32.PostMessageW(hw, 0x0050, 0, user32.LoadKeyboardLayoutW('00000411', 1)); time.sleep(0.8)
    r = wintypes.RECT(); user32.GetWindowRect(edit, ctypes.byref(r)); click(r.left + 100, r.top + 60); time.sleep(0.4)
    say('ime open', ime_open(edit, True), keyboard_layout(hw)); time.sleep(0.5)


NAMES = {'-': 'minus', '.': 'period', ',': 'comma'}
def letters(s):
    for ch in s:
        if ch == '/': tap_code(0xBF)
        elif ch.isupper(): combo('shift', ch.lower())
        else: tap(NAMES.get(ch, ch), 0.01)
        time.sleep(GAP)
def tap_code(v): _send(v); time.sleep(0.01); _send(v, True)
def clear(): user32.SendMessageW(edit, 0x000C, 0, ctypes.c_wchar_p('')); time.sleep(0.05)
def leave(): tap('esc'); time.sleep(0.03); tap('esc'); time.sleep(0.03); tap('esc'); time.sleep(0.03)


def convert(keys, mode, wait=0.9, after=0.5):
    letters(keys); time.sleep(wait)
    shown = text()
    for _ in range({'enter': 0, 'space1': 1, 'space2': 2}[mode]):
        tap('space'); time.sleep(after)
    tap('enter'); time.sleep(0.2)
    return shown


def settled(before):
    end = time.time() + 1.5
    while len(text()) <= len(before) and time.time() < end: time.sleep(0.03)
    time.sleep(0.15); return text()
# enter2: Enter after the AI had time; fast*: Space or Enter right after the last key
SPEED = {'enter2': ('enter', 2.4), 'fast': ('space1', 0.05, 0.05), 'fastenter': ('enter', 0.05)}
def case(c, mode, tag=''):
    clear(); base = ''
    if c['ctx']:
        convert(c['ctx'], 'enter' if SIDE == 'a' else 'space1'); base = settled('')
    shown = convert(c['keys'], *SPEED.get(mode, (mode,)))
    full = settled(base)
    got = full[len(base):].replace('\r\n', ''); enters = 1
    left = 0
    leave()
    ok = norm(got) in {norm(w) for w in c['want']}
    rows.append(dict(id=c['id'], g=c['g'], tag=tag, want=c['want'], keys=c['keys'], base=base, got=got, ok=ok))
    public = c['g'] == 'bench'
    say('OK ' if ok else 'NG ', c['id'], *([] if public else [c['keys'], '|', got, '' if ok else '(want %s)' % c['want'][0]]), *(['shown', shown[len(base):]] if os.environ.get('REP') else []))


CONV = None
def direct(c):
    # the same sentence asked of the server itself, with times
    global CONV
    if CONV is None: CONV = Conv()
    v = CONV
    if c['ctx']: v.type(c['ctx']); v.pump(0.9); live = v.pre; v.key(special=5); v.reset()
    for settle in (0, 0.9):
        v.key('a')
        if not v.pre: v.id = None; v.id = v.ask(v.cp.Input.CREATE_SESSION).id; v.key(special=2)
        v.reset(); big = 0
        for ch in c['keys']: v.key(ch); big = max(big, v.ms); v.pump(GAP)
        v.pump(settle); shown = v.pre; ch = [round((t - time.perf_counter()) * 1000) for t, _ in v.changes][-2:]
        ms = []
        for _ in range(2 if settle else 1): v.key(special=4); ms.append(round(v.ms))
        say('DIRECT', c['id'], settle, 'key max', round(big), 'shown', shown, 'space', ms, v.pre); v.reset()
    say('CPU', ps("Get-Counter '\\Processor(_Total)\\% Processor Time' | % { $_.CounterSamples[0].CookedValue }; Get-Process | sort CPU -desc | select -first 6 | % { $_.Name + ':' + [int]$_.CPU + ':' + $_.HandleCount }").split())


def procs(d): return ps(f"Get-Process | ? {{ $_.Path -like '{d}*' }} | % {{ $_.Name + ':' + [int]($_.WorkingSet64/1MB) + 'MB:own' + [int]($_.PrivateMemorySize64/1MB) + 'MB:cpu' + [math]::Round($_.CPU,1) + 's' }}").split()


def cold(d, broker):
    how = 'space1' if SIDE == 'a' else 'space2'
    s = [c for c in CASES if c['g'].startswith('slip')]
    for c in s[:45]: case(c, how, 'warm-ref')
    for n in range(15):
        ps(f"Get-Process | ? {{ $_.Path -like '{d}*' }} | Stop-Process -Force"); time.sleep(1)
        lead = 6 if n % 2 else 1
        subprocess.Popen([broker, '--mode=prelaunch_processes']); time.sleep(lead)
        for k in range(3): case(s[n * 3 + k], how, f'cold{lead}-{k + 1}')
        say(procs(d))


# ---- talking to the converter itself: the whole list and the times ----
k32 = ctypes.WinDLL('kernel32', use_last_error=True); k32.CreateFileW.restype = wintypes.HANDLE
class Conv:
    def __init__(self):
        sys.path.insert(0, str(W / 'pb'))
        from protocol import commands_pb2 as cp
        self.cp = cp
        al = [x for x in os.listdir('\\\\.\\pipe\\') if 'moz' in x.lower() or 'session' in x.lower()]; say('pipes', al)
        p = [x for x in al if x.endswith('.session')]
        say('pipes', p); self.pipe = '\\\\.\\pipe\\' + p[0]; self.id = None
        o = self.ask(cp.Input.CREATE_SESSION); self.id = o.id
        self.key(special=2)
    def raw(self, data):
        for _ in range(300):
            h = k32.CreateFileW(self.pipe, 0xC0000000, 0, None, 3, 0, None)
            if h not in (None, wintypes.HANDLE(-1).value): break
            time.sleep(0.003)
        else: raise OSError(ctypes.get_last_error())
        h = wintypes.HANDLE(h); m = wintypes.DWORD(2); k32.SetNamedPipeHandleState(h, ctypes.byref(m), None, None)
        n = wintypes.DWORD(); k32.WriteFile(h, data, len(data), ctypes.byref(n), None)
        out, buf = b'', ctypes.create_string_buffer(1 << 20)
        while True:
            r = k32.ReadFile(h, buf, 1 << 20, ctypes.byref(n), None); e = ctypes.get_last_error()
            out += buf.raw[:n.value]
            if r or e != 234: break
        k32.CloseHandle(h); return out
    def ask(self, type_, key=None, cmd=None):
        i = self.cp.Input(); i.type = type_
        if self.id is not None: i.id = self.id
        if type_ == self.cp.Input.CREATE_SESSION:
            i.capability.text_deletion = 1; i.application_info.process_id = os.getpid(); i.application_info.thread_id = 1
        if key: i.key.CopyFrom(key)
        if cmd: i.command.CopyFrom(cmd)
        v = os.environ.get('SETTLE', '')
        if 'app' in v: i.context.application_exe_name = 'notepad.exe'
        if 'text' in v: i.context.preceding_text = self.field; i.context.following_text = ''
        t = time.perf_counter(); o = self.cp.Output(); o.ParseFromString(self.raw(i.SerializeToString()))
        self.ms = (time.perf_counter() - t) * 1000
        if type_ != self.cp.Input.CREATE_SESSION: self.take(o)
        return o
    due = None; pre = ''; words = []; result = ''; changes = (); field = ''
    def take(self, o):
        p = ''.join(s.value for s in o.preedit.segment)
        if p != self.pre: self.changes = (*self.changes, (time.perf_counter(), p))
        self.pre = p
        if o.HasField('result'): self.result = o.result.value
        if o.HasField('all_candidate_words'): self.words = [w.value for w in o.all_candidate_words.candidates]; self.words_at = time.perf_counter()
        self.due = None
        if o.HasField('callback') and o.callback.HasField('session_command'):
            self.due = (time.perf_counter() + o.callback.delay_millisec / 1000, o.callback.session_command)
    def key(self, code=None, special=None):
        k = self.cp.KeyEvent()
        if code: k.key_code = ord(code)
        if special: k.special_key = special
        return self.ask(self.cp.Input.SEND_KEY, key=k)
    def pump(self, seconds):
        end = time.perf_counter() + seconds
        while True:
            now = time.perf_counter()
            if self.due and self.due[0] <= now:
                c = self.due[1]; self.due = None; self.ask(self.cp.Input.SEND_COMMAND, cmd=c); continue
            if now >= end: return
            time.sleep(max(0.0005, min(end, self.due[0] if self.due else end) - now))
    def type(self, s):
        for ch in s: self.key(ch); self.pump(GAP)
    def reset(self):
        for _ in range(5):
            if self.pre or self.words: self.words = []; self.key(special=10)
        self.due = None; self.pre = ''; self.words = []; self.result = ''; self.changes = ()


def listing():
    c = Conv(); PR = 7
    for warm in ('tesutodesu', 'ohayougozaimasu', 'kyouhaiitennki'):
        c.type(warm); c.pump(2); c.key(special=4); c.pump(1); c.reset()
    for x in CASES:
        r = dict(id=x['id'], g=x['g'], want=x['want'], keys=x['keys'])
        if x['ctx']:
            c.type(x['ctx']); c.pump(0.9)
            if SIDE == 'b': c.key(special=4); c.pump(0.5)
            c.key(special=5); r['base'] = c.result; c.reset()
        key_ms = []
        for _ in range(3):      # a session that no longer answers is opened again
            c.key('a')
            if c.pre: break
            say('new session'); c.id = None; c.id = c.ask(c.cp.Input.CREATE_SESSION).id; c.key(special=2)
        c.reset()
        for ch in x['keys']: c.key(ch); key_ms.append(c.ms); c.pump(GAP)
        r['key_ms'] = round(statistics.median(key_ms), 1); r['key_max'] = round(max(key_ms), 1)
        last = time.perf_counter(); c.pump(0.9)
        r['live'] = c.pre; r['live_ms'] = [round((t - last) * 1000) for t, _ in c.changes][-1:]
        r['steps'] = []
        for n in range(8):
            c.changes = (); t = time.perf_counter(); c.key(special=4); ms = c.ms; first = c.pre; w0 = list(c.words)
            c.pump(1.2 if n < 2 else 0.05)
            st = dict(ms=round(ms, 1), first=first, last=c.pre)
            if n < 2: st.update(words0=w0[:12], words=c.words[:12], settle=[round((a - t) * 1000) for a, _ in c.changes][-1:], words_ms=round((getattr(c, 'words_at', t) - t) * 1000))
            r['steps'].append(st)
        c.reset()
        W_ = {norm(w) for w in x['want']}
        seq = [r['live']] + [s['last'] for s in r['steps']]
        r['rank'] = next((i for i, s in enumerate(seq) if norm(s) in W_), None)
        rows.append(r); say(r['id'], 'rank', r['rank'], [seq[0], *seq[1:4]], 'ms', r['steps'][0]['ms'], r['steps'][1]['ms'], r['steps'][0].get('words_ms'))


def main():
    for h, title, cls, _ in windows():
        if cls not in ('Shell_TrayWnd', 'Progman', 'WorkerW') and title: user32.ShowWindow(h, 6)
    if MODE in ('r2pics', 'r4pics', 'r4probe'):
        set_resolution(1920, 1080); time.sleep(2); set_scale(200); time.sleep(5)
        say('screen', screen_size(), get_scale())
    if MODE in ('r4gray', 'r4shelf', 'r4time'):
        set_resolution(1920, 1080); time.sleep(5); say('screen', screen_size(), get_scale())
    d, broker = install(); time.sleep(3); notepad()
    global BROKER
    BROKER = broker
    first = [c for c in ALL if c['id'] in ('normal001', 'normal002', 'normal003')]
    for f in pathlib.Path(d).rglob('*.data'): say('data', os.path.getsize(f), __import__('hashlib').sha256(open(f, 'rb').read()).hexdigest()[:16])
    if MODE != 'cold':
        for c in first: case(c, 'enter' if SIDE == 'a' else 'space1', 'after-install')
    for k in ('tesutodesu', 'ohayougozaimasu', 'kyouhaiitennkidesu'):
        clear(); convert(k, 'enter' if SIDE == 'a' else 'space1', 2, 1.5); say('warm', text())
    say(procs(d))
    hogs = []
    if os.environ.get('LOAD', '').strip():
        # a machine that is busy with something else
        hogs = [subprocess.Popen([sys.executable, '-c', 'while True: pass']) for _ in range(int(os.environ['LOAD']))]
        say('load', len(hogs), 'of', os.cpu_count()); time.sleep(3)
    if MODE == 'probe':
        for k in ('sorehairannnabaai', 'denhsa', 'kyouhaamegahururasii'):
            clear(); letters(k); time.sleep(0.9); say('typed', text()); shot(f'{k}-0')
            for n in (1, 2, 3): tap('space'); time.sleep(1.0); say('space', n, text()); shot(f'{k}-{n}')
            tap('enter'); time.sleep(0.4); say('enter', text()); leave()
        listing_small()
    elif MODE == 'cold': cold(d, broker)
    elif MODE == 'ms': quick()
    elif MODE == 'next': next_word()
    elif MODE == 'fix': fix_check()
    elif MODE == 'drag': drag_check()
    elif MODE.startswith('r4'): exec(compile((HERE / 'r4.py').read_text('utf-8'), 'r4.py', 'exec'), globals())
    elif MODE.startswith('r2'): exec(compile((HERE / 'r2.py').read_text('utf-8'), 'r2.py', 'exec'), globals())
    elif MODE == 'gray': gray_check()
    elif MODE == 'last': space_check(); gray_seen()
    elif MODE == 'long': long_use()
    else:
        for i in range(int(os.environ.get('REP') or 1)):
            for c in CASES:
                case(c, MODE, f'round{i}' if i else '')
                if c['g'] == 'ctx' and not rows[-1]['ok'] and os.environ.get('SETTLE') == 'again':
                    direct(c)
                    for m in ('fast', 'enter', 'fast'): case(c, m, 'again-' + m)
                    direct(c)
    for h in hogs: h.kill()
    say(procs(d)); time.sleep(32); clear(); convert('tesutodesu', 'enter')
    for n in ('app_conversion_memory.tsv', 'typo_learned.tsv'):
        for f in LOW.rglob(n):
            for l in f.read_text('utf-8', 'replace').splitlines(): say('FILE', n[:4], l)
    g = {}
    for r in rows:
        a = g.setdefault((r.get('tag', ''), r['g']), [0, 0]); a[1] += 1; a[0] += bool(r.get('ok', r.get('rank') is not None))
    for k, (a, b) in g.items(): say('TOTAL', SIDE, MODE, *k, f'{a}/{b}')


def next_word():
    # Ctrl+1 on the "next word" list after a commit: is the list there, does the word go in, is it counted
    def lists(): return [(w[2], w[1][:20], w[3]) for w in windows() if w[2] not in ('Shell_TrayWnd', 'Progman', 'WorkerW', 'Notepad')]
    c = Conv(); cp = c.cp
    say('NEXT config', str(c.ask(cp.Input.GET_CONFIG).config).replace('\n', ' ')[:3000] if hasattr(cp.Input, 'GET_CONFIG') else '')
    for app, pre in (('', None), ('notepad.exe', ''), ('notepad.exe', 'x')):
        for k in ('asitanokaiginosiryouwo', 'ryokounoyotei'):
            os.environ['SETTLE'] = ('app' if app else '') + (' text' if pre is not None else ''); c.field = pre or ''
            c.type(k); c.pump(0.9); o = c.key(special=5)
            say('NEXT direct', repr(app), repr(pre), k, '|', o.result.value, '| list', [x.value for x in o.candidate_window.candidate], 'callback', str(o.callback).replace('\n', ' ')[:200])
            c.pump(0.5); c.reset()
    os.environ['SETTLE'] = ''
    cfg = str(c.ask(cp.Input.GET_CONFIG).config).split('\n'); say('NEXT rwy', [x for x in cfg if 'run_with' in x or 'suggest' in x or 'incog' in x or 'history' in x])
    say('NEXT files', ps("Get-ChildItem -Recurse $env:LOCALAPPDATA/../LocalLow -Filter *.tsv | % { $_.FullName + ' ' + $_.Length }").split('\n'))
    def probe(tag, keys):
        c.type(keys); c.pump(0.9); o = c.key(special=5); say('NEXT', tag, keys, str(o).replace('\n', ' ')[:900]); c.reset()
    probe('plain', 'asitanokaiginosiryouwo')
    for k in ('mazidayo.yunohananoyado', 'osewaninatteorimasu.'): probe('dot', k)
    i = cp.Input(); i.type = cp.Input.SET_REQUEST; i.request.zero_query_suggestion = True
    o = cp.Output(); o.ParseFromString(c.raw(i.SerializeToString())); say('NEXT set_request', str(o)[:300])
    probe('set', 'asitanokaiginosiryouwo'); probe('set', 'osewaninatteorimasu.')
    c.id = None; c.id = c.ask(cp.Input.CREATE_SESSION).id; c.key(special=2); c.reset()
    probe('new', 'asitanokaiginosiryouwo'); probe('new', 'ryokounoyotei'); probe('new', 'osewaninatteorimasu.')
    c.type('asitanokaigi'); c.pump(0.9); c.key(special=4); c.key(special=4); o = c.key(special=5); say('NEXT space', str(o).replace('\n', ' ')[:900]); c.reset()
    P = ['asitanokaiginosiryouwo', 'sakka-nosiai', 'ryokounoyotei', 'resutorannwo']
    for how in ('enter',):
        for n, k in enumerate(P):
            clear(); convert(k, how); w0 = lists(); time.sleep(0.9); base = text(); w = lists()
            combo('ctrl', '1'); time.sleep(0.5); got = text()
            say('NEXT', how, k, '|', base, '|', got[len(base):] if got.startswith(base) else repr(got), '| windows', w0, w); leave()
    # without the esc of leave() and the emptied field: just typing on
    clear()
    for k in P + P:
        convert(k, 'enter'); time.sleep(0.9); base = text(); w = lists(); combo('ctrl', '1'); time.sleep(0.5)
        say('NEXT on', k, '|', base[-14:], '|', text()[len(base):], '| windows', w)


def edge(name='edge'):
    # a page with one big box in the browser
    p = W / 'box.html'; p.write_text('<meta charset=utf-8><title>box</title><style>textarea{width:95%;height:300px;font-size:26px}</style><textarea autofocus oninput="document.title=\'box \'+this.value"></textarea>', 'utf-8')
    exe = [x for x in (r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe', r'C:\Program Files\Microsoft\Edge\Application\msedge.exe') if os.path.exists(x)][0]
    subprocess.Popen([exe, '--no-first-run', '--no-default-browser-check', '--disable-features=msEdgeSidebarV2', '--user-data-dir=' + str(W / name), '--app=' + p.as_uri()])
    h = find(lambda w: w[2] == 'Chrome_WidgetWin_1' and 'box' in w[1], 40)[0]; time.sleep(4)
    place(h, 60, 60, 900, 420); focus(h); time.sleep(1); click(300, 220); time.sleep(1)
    user32.PostMessageW(h, 0x0050, 0, user32.LoadKeyboardLayoutW('00000411', 1)); time.sleep(1)
    return h


def gray_here(tag, box=(60, 60, 960, 480)):
    for k in ('kyouha', 'asitanokaigino', 'arigatou'):
        letters(k); time.sleep(1.2); tap('space'); time.sleep(0.8); tap('space'); time.sleep(1.2)
        shot(f'{tag}-{k}', box); leave(); leave()
        combo('ctrl', 'a'); time.sleep(0.1); tap('back'); time.sleep(0.3)


def gray_check():
    # the gray word after Space: in the old edit control with each kind of attribute, then in the browser
    global edit, hw
    gray_here('note-as-is')
    for attr in range(0, 8):
        ps(f"New-Item -Force HKCU:\\Software\\MioTry | Out-Null; Set-ItemProperty HKCU:\\Software\\MioTry attr {attr}")
        ps('Stop-Process -Name notepad -Force'); time.sleep(1); notepad(); gray_here(f'note-attr{attr}')
    ps("Remove-Item HKCU:\\Software\\MioTry -Recurse"); ps('Stop-Process -Name notepad -Force'); time.sleep(1)
    try: h = edge()
    except BaseException: traceback.print_exc(); shot('edge-none', full=True); return
    title = lambda: [w[1] for w in windows() if w[0] == h]
    for code in (0, 0x19, 0xF4, 0xF3, 0x16):
        if code: tap_code(code); time.sleep(0.5)
        letters('tesuto'); time.sleep(0.8); t = title(); say('EDGE', hex(code), t); shot(f'edge-first-{code}', full=True)
        tap('enter'); time.sleep(0.3); combo('ctrl', 'a'); time.sleep(0.1); tap('back'); time.sleep(0.3)
        if t and any('ぁ' <= ch <= 'ヺ' for ch in t[0]): break
    gray_here('edge', (60, 60, 960, 480))


def grab(box):
    from PIL import ImageGrab
    return ImageGrab.grab(bbox=box, all_screens=True).convert('RGB')
def layer(): return [w[3] for w in windows() if w[2] == 'MioGrayTextWindow']
def darkest(im, dark=False):
    # the color of the strokes: the pixels farthest from what is behind
    p = sorted(im.getdata(), key=sum, reverse=dark); return p[:3]
def candidates(): return [w[3] for w in windows() if w[2] == 'MozcCandidateWindow']


def space_check():
    # Space on what is shown converted; slow and fast; the ways back; words with a slip; short English
    def step(tag, keys, *rest, wait=1.2):
        clear(); letters(keys); time.sleep(wait); out = [text()]
        for k in rest: (combo(*k) if isinstance(k, tuple) else tap(k)); time.sleep(0.5); out.append(text() + (' [list]' if candidates() else ''))
        say('SPACE', tag, '|', ' | '.join(out))
        return out
    for k in ('asitanokaigi', 'kyouhaiitennkidesune', 'raigetunoryokouhaginnzannonnsenngaiikana', 'watasinonamaehatanakadesu', 'kisyagakisyadekisyasita'):
        step('slow', k, 'space', 'space'); shot('space-' + k[:12]); leave()
        step('slow-enter', k, 'space', 'enter'); leave()
        step('fast', k, 'space', 'enter', wait=0.05); leave()
    step('esc', 'asitanokaigi', 'space', 'esc', 'enter'); leave()
    step('f6', 'asitanokaigi', 'space', 'f6', 'enter'); leave()
    step('f6-live', 'asitanokaigi', 'f6', 'enter'); leave()
    step('shift-enter', 'asitanokaigi', 'space', ('shift', 'enter')); leave()
    step('typo', 'irannnabaaide', 'space', 'space', 'space', 'enter'); leave()
    step('typo-fast', 'irannnabaaide', 'space', 'enter', wait=0.05); leave()
    for k in ('ssdnoyouryou', 'chromedehiraku', 'onedriveniireteoku', 'zoomnourlwookurimasu', 'usbwosasu', 'htmlnotagu', 'ntthasugoi', 'cpunosiyouritu', 'pdfwotenpu', 'mazidayo.yunohananoyadottetokoro'):
        # what is on the screen before Space, after one and after two
        clear(); letters(k); time.sleep(1.2); tag = 'en-' + k[:8]; shot(f'{tag}-0', (100, 80, 1000, 420)); out = [text()]
        for n, key in enumerate(('space', 'space', 'enter'), 1):
            tap(key); time.sleep(0.7); out.append(text() + (' [list]' if candidates() else ''))
            if key == 'space': shot(f'{tag}-{n}', (100, 80, 1000, 420))
        say('SPACE english', k, '|', ' | '.join(out)); leave()


def gray_seen(name='edge'):
    # the gray word: its color in the applications that do not draw it, when it comes and when it goes
    def look(tag, box, dark=False, keys=('kyouha', 'asitanokaigino', 'arigatou')):
        for k in keys:
            letters(k); time.sleep(1.2); tap('space'); time.sleep(1.5)
            r = layer(); shot(f'{tag}-{k}', box)
            say('GRAY', tag, k, 'layer', r, 'strokes', [darkest(grab(x), dark) for x in r])
            if r:
                x = r[0]
                # accept it: how long the layer stays
                t = time.perf_counter(); tap('enter' if k != 'asitanokaigino' else 'n', 0.005); gone = seen = None; frames = []
                while time.perf_counter() - t < 0.6:
                    if gone is None and not layer(): gone = round((time.perf_counter() - t) * 1000)
                    frames.append((round((time.perf_counter() - t) * 1000), darkest(grab(x), dark)[0]))
                say('GRAY', tag, k, 'gone after', gone, 'ms', frames[::max(1, len(frames) // 12)])
                shot(f'{tag}-{k}-after', box)
            leave(); combo('ctrl', 'a'); time.sleep(0.1); tap('back'); time.sleep(0.4); say('GRAY', tag, 'left', layer())
    look('note', (60, 60, 1010, 420))
    ps('Stop-Process -Name notepad -Force'); time.sleep(1)
    for style, dark in (('light', False), ('dark', True), ('narrow', False)):
        css = {'light': 'textarea{width:95%;height:300px;font-size:26px}', 'dark': 'body{background:#111}textarea{width:95%;height:300px;font-size:18px;background:#1e1e1e;color:#eee}',
               'narrow': 'textarea{width:150px;height:300px;font-size:26px}'}[style]
        p = W / f'box{style}.html'
        p.write_text(f'<meta charset=utf-8><title>box</title><style>{css}</style><textarea autofocus oninput="document.title=\'box \'+this.value"></textarea>', 'utf-8')
        exe = [x for x in (r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe', r'C:\Program Files\Microsoft\Edge\Application\msedge.exe') if os.path.exists(x)][0]
        subprocess.Popen([exe, '--no-first-run', '--no-default-browser-check', '--disable-features=msEdgeSidebarV2', '--user-data-dir=' + str(W / name), '--app=' + p.as_uri()])
        try: h = find(lambda w: w[2] == 'Chrome_WidgetWin_1' and 'box' in w[1], 40)[0]
        except BaseException: traceback.print_exc(); shot('edge-none', full=True); return
        time.sleep(4); place(h, 60, 60, 900, 420); focus(h); time.sleep(1); click(130, 220); time.sleep(1)
        user32.PostMessageW(h, 0x0050, 0, user32.LoadKeyboardLayoutW('00000411', 1)); time.sleep(1)
        title = lambda: [w[1] for w in windows() if w[0] == h]
        for code in (0, 0x19, 0xF4, 0xF3, 0x16):
            if code: tap_code(code); time.sleep(0.5)
            letters('tesuto'); time.sleep(0.8); t = title(); say('EDGE', style, hex(code), t)
            tap('enter'); time.sleep(0.3); combo('ctrl', 'a'); time.sleep(0.1); tap('back'); time.sleep(0.3)
            if t and any('ぁ' <= ch <= 'ヺ' for ch in t[0]): break
        look(style, (60, 60, 960, 480), dark)
        # moving the window takes the layer along, another window in front takes it away
        letters('kyouha'); time.sleep(1.2); tap('space'); time.sleep(1.2); a = layer()
        user32.SetWindowPos(h, 0, 200, 160, 0, 0, 0x0001 | 0x0004 | 0x0010); time.sleep(0.8); say('GRAY', style, 'moved', a, layer()); shot(f'{style}-moved', full=True)
        for w in windows():
            if w[2] == 'Shell_TrayWnd': user32.SetForegroundWindow(w[0])
        time.sleep(0.6); say('GRAY', style, 'other window', layer())
        user32.PostMessageW(h, 0x0010, 0, 0); time.sleep(2)


def drag_check():
    # a picture card of the copy shelf, dragged into a page in the browser and into a folder
    before = {x[0] for x in windows()}
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(5)
    say('DRAG clipboard', ps("Add-Type -A System.Windows.Forms,System.Drawing; $b = New-Object Drawing.Bitmap 240,160; $g = [Drawing.Graphics]::FromImage($b); $g.Clear([Drawing.Color]::Red); [Threading.Thread]::CurrentThread.GetApartmentState(); [Windows.Forms.Clipboard]::SetImage($b)"))
    time.sleep(3)
    panel = lambda: [w for w in windows() if w[2] == 'SakiyomiCopyShelfPanel']
    def show():
        if not panel(): subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(2)
        p = panel(); say('DRAG panel', p); return p[0][3] if p else None
    page = W / 'drop.html'
    page.write_text("<meta charset=utf-8><title>drop</title><body style='margin:0;height:100vh;background:#eef;font-size:22px'><div id=o>drop here</div><script>"
                    "addEventListener('dragenter',e=>e.preventDefault());addEventListener('dragover',e=>{e.preventDefault();o.textContent='over '+[...e.dataTransfer.types]});"
                    "addEventListener('drop',async e=>{e.preventDefault();const f=[...e.dataTransfer.files];let t='drop types='+[...e.dataTransfer.types]+' files='+f.map(x=>x.name+':'+x.size+':'+x.type);"
                    "document.title=t;o.textContent=t;await new Promise(r=>setTimeout(r,3000));for(const x of f){try{t+=' read='+(await x.arrayBuffer()).byteLength}catch(err){t+=' read=ERROR'}}document.title=t;o.textContent=t})</script>", 'utf-8')
    exe = [x for x in (r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe', r'C:\Program Files\Microsoft\Edge\Application\msedge.exe') if os.path.exists(x)][0]
    subprocess.Popen([exe, '--no-first-run', '--no-default-browser-check', '--disable-features=msEdgeSidebarV2', '--user-data-dir=' + str(W / 'drag'), '--app=' + page.as_uri()])
    h = find(lambda w: w[2] == 'Chrome_WidgetWin_1' and 'drop' in w[1], 40)[0]; time.sleep(4)
    place(h, 40, 60, 520, 420); focus(h); time.sleep(1)
    title = lambda x: [w[1] for w in windows() if w[0] == x]
    folder = W / 'dropdir'; folder.mkdir(exist_ok=True)
    def attempt(tag, x1, y1, done):
        for up in (35, 50):
            r = show()
            if r is None: return False
            x0, y0 = (r[0] + r[2]) // 2, r[3] - up  # the card is at the bottom; higher up moves the shelf
            shot(f'drag-{tag}-{up}-before', full=True)
            drag(x0, y0, x1, y1, seconds=1.5); time.sleep(5)
            say('DRAG', tag, 'from', (x0, y0), 'result', done())
            shot(f'drag-{tag}-{up}-after', full=True)
            tap('esc'); time.sleep(0.5)
            if done()[0]: return True
        return False
    attempt('edge', 250, 300, lambda: (any('files=' in t and ':' in t for t in title(h)), title(h)))
    user32.ShowWindow(h, 6)
    subprocess.Popen(['explorer.exe', str(folder)]); time.sleep(5)
    e = find(lambda w: w[2] == 'CabinetWClass', 20)
    if e:
        place(e[0], 40, 60, 520, 420); focus(e[0]); time.sleep(1)
        attempt('explorer', 300, 330, lambda: (any(folder.iterdir()), [(f.name, f.stat().st_size) for f in folder.iterdir()]))
    say('DRAG temp files', [(str(f), f.stat().st_size) for f in LOW.rglob('copy_shelf_drag/*')])


def fix_check():
    c = Conv(); cp = c.cp
    def on(): 
        i = cp.Input(); i.type = cp.Input.SET_REQUEST; i.request.zero_query_suggestion = True
        o = cp.Output(); o.ParseFromString(c.raw(i.SerializeToString()))
    SKIP = ('Shell_TrayWnd', 'Progman', 'WorkerW', 'Notepad', '#32770', 'DummyDWMListenerWindow', 'EdgeUiInputTopWndClass', 'PseudoConsoleWindow', 'CASCADIA_HOSTING_WINDOW_CLASS')
    def lists(): return [(w[2], w[1][:20], w[3]) for w in windows() if w[2] not in SKIP]
    # the chosen word
    clear(); letters('mazidayo.yunohananoyadottetokorogakininatteru'); time.sleep(1.5); say('FIX live', text())
    for k in ('space', 'space', 'right', 'right', 'space', 'space', 'up'): tap(k); time.sleep(0.5)
    say('FIX chosen', text()); shot('fix-chosen')
    tap('enter'); time.sleep(0.5); say('FIX entered', text())
    for k in ('yunohananoyadohaku-ponnmoarurasii', 'yunohananoyadoniikitai', 'asitahayunohananoyadonitomaru', 'yunohanagasuki'):
        clear(); letters(k); time.sleep(0.5); a = text(); time.sleep(1.8); b = ''; shot('word-' + k[:14], (100, 80, 1000, 380)); tap('enter'); time.sleep(0.3); say('FIX word', k, '|', a, '|', b, '|', text()); leave()
    on()
    for n, k in enumerate(('osewaninatteorimasu.', 'asitahayasumidesu.', 'mazidayo.')):
        clear(); letters(k); time.sleep(1.2); tap('enter'); time.sleep(0.9); say('FIX dot', text(), lists()); shot(f'fix-dot{n}', (100, 80, 1000, 420))
        tap('left'); time.sleep(0.2)
    # the list and the keys that go to the application
    for key in (None, ('left',), ('home',), ('ctrl', 'c'), ('back',), ('del',), ('ctrl',), ('shift',)):
        on(); clear(); letters('asitanokaiginosiryouwo'); time.sleep(1.2); tap('enter'); time.sleep(0.9); a = lists()
        if key: (combo(*key) if len(key) > 1 else tap(key[0]))
        time.sleep(0.7); b = lists()
        if key is None: shot('fix-list')
        base = text(); combo('ctrl', '1'); time.sleep(0.5); say('FIX key', key, '| before', a, '| after', b, '| ctrl+1', repr(base), repr(text()), lists())
        tap('left'); time.sleep(0.2)


def quick():
    # Space right after the last key: how long until the server has answered, and with what
    c = Conv()
    for k in ('tesutodesu', 'ohayougozaimasu', 'kyouhaiitennki'):
        c.type(k); c.pump(2); c.key(special=4); c.pump(1); c.reset()
    T = {}
    for x in CASES:
        c.key('a')
        if not c.pre: say('new session'); c.id = None; c.id = c.ask(c.cp.Input.CREATE_SESSION).id; c.key(special=2)
        c.reset(); big = 0
        for ch in x['keys']: c.key(ch); big = max(big, c.ms); c.pump(GAP)
        c.key(special=4); ms = c.ms; got = c.pre
        c.reset(); ok = norm(got) in {norm(w) for w in x['want']}
        rows.append(dict(id=x['id'], g=x['g'], ms=ms, key_max=big, ok=ok)); T.setdefault(x['g'].split('-')[0], []).append(ms)
        say(x['id'], round(ms), 'OK' if ok else 'NG')
    for g, v in T.items():
        v.sort(); say('MS', g, len(v), 'median', round(v[len(v) // 2]), '90%', round(v[len(v) * 9 // 10]), 'max', round(v[-1]))


def long_use():
    # the same sentences round after round: does the answer or its time change
    c = Conv(); say('pids', ps("Get-Process | ? { $_.Name -like 'moz*' -or $_.Name -like 'llama*' } | % { $_.Name + ':' + $_.Id }").split())
    n = 0
    for i in range(int(os.environ.get('REP') or 1)):
        T, B = [], []
        for x in CASES:
            if 'doc' not in os.environ.get('SETTLE', ''): c.field = ''
            if x['ctx']: c.type(x['ctx']); c.pump(0.9); c.key(special=5); c.field += c.result; c.reset(); n += 1
            c.key('a')
            if not c.pre: say('new session'); c.id = None; c.id = c.ask(c.cp.Input.CREATE_SESSION).id; c.key(special=2)
            c.reset()
            for ch in x['keys']: c.key(ch); c.pump(GAP)
            if os.environ.get('SETTLE') == '1': c.pump(0.9)
            shown = c.pre; ms = 0
            for _ in range(2 if os.environ.get('SETTLE') == '1' else 1): c.key(special=4); ms += c.ms
            got = c.pre; c.key(special=5); e = c.ms; c.field = (c.field + c.result + '。')[-200:]; c.reset(); n += 1; T.append(ms)
            ok = norm(got) in {norm(w) for w in x['want']}
            rows.append(dict(id=x['id'], g=x['g'], tag=f'round{i}', ms=ms, ok=ok))
            if not ok: B.append(x['id'][-3:])
            say('L', i, n, x['id'], round(ms), round(e), 'OK' if ok else 'NG', got, '' if ok else 'shown ' + shown)
        T.sort(); say('ROUND', i, 'commits', n, 'median', round(T[len(T) // 2]), '90%', round(T[len(T) * 9 // 10]), 'max', round(T[-1]), 'NG', *B)
    say('pids', ps("Get-Process | ? { $_.Name -like 'moz*' -or $_.Name -like 'llama*' } | % { $_.Name + ':' + $_.Id }").split())


def listing_small():
    global CASES
    keep = CASES; CASES = [c for c in keep if c['id'][-3:] in ('001', '002')]; listing(); CASES = keep


import traceback
try: main()
except BaseException: traceback.print_exc(); say('FAILED')
finally: (W / f'out-{MODE}.json').write_text(json.dumps(rows, ensure_ascii=False), encoding='utf-8')
ps("Get-Process | ? { $_.Path -like 'C:\\Program Files*' -and $_.Name -like 'moz*' } | Stop-Process -Force; Stop-Process -Name notepad -Force")

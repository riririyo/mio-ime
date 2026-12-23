"""Types on the real Windows into Notepad, key by key, and reads what came out.

  real.py WORKDIR IME      IME: new | old | msime | swap
new/old install WORKDIR/new.msi or old.msi. swap installs old, uses it in an
open Notepad, installs new over it, and goes on typing in that same Notepad
without a restart (what a user who does not restart has), then in a new one.
Every line of the log is one case. Nothing is published.
"""
import ctypes, json, os, pathlib, random, subprocess, sys, time, winreg
from ctypes import wintypes
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winput import *  # noqa
from winput import _send

HERE = pathlib.Path(__file__).resolve().parent
W = pathlib.Path(sys.argv[1]).resolve()
IME, _, PART = sys.argv[2].partition('-')   # new-slip: only that part
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')
PROFILE = pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow/Mozc'
MIO_TIP = '0411:{10A67BC8-22FA-4A59-90DC-2546652C56BF}{186F700C-71CF-43FE-A00E-AACB1D9E6D3D}'
MS_TIP = '0411:{03B5835F-F03C-411B-9CE2-AA23E1171E36}{A76C93D9-5523-4E90-AAFA-4DB112F9AC76}'
GAP = 0.06
edit = hw = None
results = []

KANA = {}
def _table():
    rows = {'': 'あいうえお', 'k': 'かきくけこ', 's': 'さしすせそ', 't': 'たちつてと',
            'n': 'なにぬねの', 'h': 'はひふへほ', 'm': 'まみむめも', 'r': 'らりるれろ',
            'g': 'がぎぐげご', 'z': 'ざじずぜぞ', 'd': 'だぢづでど', 'b': 'ばびぶべぼ',
            'p': 'ぱぴぷぺぽ'}
    for c, k in rows.items():
        for v, ch in zip('aiueo', k):
            KANA[ch] = c + v
    KANA.update({'や': 'ya', 'ゆ': 'yu', 'よ': 'yo', 'わ': 'wa', 'を': 'wo', 'ん': 'nn', 'ー': '-'})
    for ch, c in zip('きしちにひみりぎじびぴ', ['ky', 'sy', 'ty', 'ny', 'hy', 'my', 'ry', 'gy', 'zy', 'by', 'py']):
        for y, v in zip('ゃゅょ', 'auo'):
            KANA[ch + y] = c + v
    KANA.update({'ふぁ': 'fa', 'ふぃ': 'fi', 'ふぇ': 'fe', 'ふぉ': 'fo', 'てぃ': 'thi', 'でぃ': 'dhi'})
_table()


def romaji(kana):
    out, i, double = '', 0, False
    while i < len(kana):
        if kana[i] == 'っ':
            double, i = True, i + 1
            continue
        r = KANA.get(kana[i:i + 2]) if len(kana[i:i + 2]) == 2 else None
        n = 2 if r else 1
        r = r or KANA[kana[i]]
        out += (r[0] if double else '') + r
        double, i = False, i + n
    return out


NEAR = {'a': 'sqz', 'i': 'uok', 'u': 'yij', 'e': 'wrd', 'o': 'ipl', 'k': 'jli', 's': 'adw', 't': 'ryg',
        'n': 'bmh', 'h': 'gjn', 'm': 'nk', 'r': 'etf', 'g': 'fht', 'z': 'xas', 'd': 'sfe', 'b': 'vnh',
        'y': 'tuh', 'w': 'qes', 'p': 'ol', '-': 'p'}


def slip(r, rng):
    """One slip of the finger: another vowel, a neighbour key, a letter
    missing, a letter too many, two letters the wrong way round."""
    for _ in range(50):
        kind = rng.choice(['vowel', 'near', 'missing', 'extra', 'swap'])
        i = rng.randrange(1, len(r) - 1)
        if kind == 'vowel':
            if r[i] not in 'aiueo':
                continue
            t = r[:i] + rng.choice([v for v in 'aiueo' if v != r[i]]) + r[i + 1:]
        elif kind == 'near':
            t = r[:i] + rng.choice(NEAR.get(r[i], 'x')) + r[i + 1:]
        elif kind == 'missing':
            t = r[:i] + r[i + 1:]
        elif kind == 'extra':
            t = r[:i] + r[i] + r[i:]
        else:
            if r[i] == r[i + 1]:
                continue
            t = r[:i] + r[i + 1] + r[i] + r[i + 2:]
        if t != r and t.replace('nn', 'n') != r.replace('nn', 'n'):
            return kind, t
    raise ValueError(r)


def run(*a, timeout=600):
    return subprocess.run(a, capture_output=True, timeout=timeout)


def ps(cmd):
    r = run('powershell', '-NoProfile', '-Command', cmd)
    return (r.stdout + r.stderr).decode('mbcs', 'replace').strip()


def languages(first, second):
    say('languages', ps(
        "$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
        f"$l[0].InputMethodTips.Add('{first}'); $l[0].InputMethodTips.Add('{second}'); "
        "$l.Add('en-US'); Set-WinUserLanguageList $l -Force; "
        f"Set-WinDefaultInputMethodOverride -InputTip '{first}'")[-300:])


def install(msi, first_time=True):
    r = run('msiexec', '/i', str(W / msi), '/qn', '/norestart')
    say('install', msi, 'exit', r.returncode, ps(
        f"(Get-Item '{DIR}\\mozc_server.exe').VersionInfo.FileVersion"))
    if first_time:
        t = [x for x in tips() if x[2] == 'mio']
        if t:
            install_tip(t[0][0], t[0][1])
        PROFILE.mkdir(parents=True, exist_ok=True)
        (PROFILE / 'welcome_shown.txt').write_text('1')
    subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
    time.sleep(10)


def notepad():
    global edit, hw
    before = {x[0] for x in windows()}
    subprocess.Popen(['notepad.exe'])
    win = find(lambda w: w[2] == 'Notepad' and w[0] not in before, 20)
    hw = win[0]
    place(hw, 100, 80, 800, 300)
    focus(hw)
    edit = child_edit(hw)
    hkl = user32.LoadKeyboardLayoutW('00000411', 1)
    user32.PostMessageW(hw, 0x0050, 0, hkl)
    time.sleep(0.8)
    r = wintypes.RECT(); user32.GetWindowRect(edit, ctypes.byref(r))
    click(r.left + 100, r.top + 60)
    time.sleep(0.4)
    say('notepad ime open', ime_open(edit, True), keyboard_layout(hw))
    time.sleep(0.5)


def tap_vk(v):
    _send(v); time.sleep(0.03); _send(v, True)


def text():
    n = user32.SendMessageW(edit, 0x000E, 0, 0)
    b = ctypes.create_unicode_buffer(n + 2)
    user32.SendMessageW(edit, 0x000D, n + 1, b)
    return b.value


def play(keys, wait=0.7, after=0.35):
    """Types into an empty Notepad and returns what is there at the end."""
    user32.SendMessageW(edit, 0x000C, 0, ctypes.c_wchar_p(''))
    time.sleep(0.05)
    i, letters, mode_a = 0, False, False
    while i < len(keys):
        if keys[i] == '{':
            k, i = keys[i + 1], i + 3
            if k == 's':
                time.sleep(wait if letters else after)
                tap('space'); letters = False
            elif k == 'e':
                time.sleep(wait if letters else after)
                tap('enter'); letters = False; time.sleep(0.15)
            elif k == 'n':
                mode_a = not mode_a
                if IME == 'msime':
                    ime = imm32.ImmGetDefaultIMEWnd(edit)
                    user32.SendMessageW(ime, 0x0283, 0x0002, 0 if mode_a else 0x19)
                else:                    # 変換: あ -> A -> 標準変換 -> あ
                    for _ in range(1 if mode_a else 2):
                        tap_vk(0x1C); time.sleep(0.25)
                time.sleep(0.3)
        else:
            tap({'-': 'minus', '.': 'period', ',': 'comma'}.get(keys[i], keys[i]), 0.01)
            letters = True; i += 1; time.sleep(GAP)
    time.sleep(0.15)
    out = text()
    for _ in range(2):
        if out:
            break
        time.sleep(0.3); out = text()
    # Nothing half-typed may go into the next case.
    tap('esc'); time.sleep(0.03); tap('esc'); time.sleep(0.03)
    return out.replace('\r\n', '')


def case(group, name, keys, wanted, note='', **kw):
    got = play(keys, **kw)
    ok = got in wanted.split('|')
    results.append(dict(group=group, id=name, keys=keys, wanted=wanted, got=got, ok=ok, note=note))
    say('CASE', group, 'OK  ' if ok else 'NG  ', name, keys, '→', got, '' if ok else f'(want {wanted})', note)


def lines(name):
    return [l.rstrip('\n').split('\t') for l in (HERE / name).open(encoding='utf-8')
            if l.strip() and not l.startswith('#')]


def warm():
    for k in ('tesutodesu{s}{e}', 'ohayou{s}{e}', 'kyouhaiitennkidesu{s}{e}'):
        say('warm', play(k, wait=2.0, after=1.0))


def reported(tag):
    for c in lines('cases.tsv'):
        case(tag, c[0], c[1], c[2], c[3] if len(c) > 3 else '')


def live(rows):
    for i, (want, kana) in enumerate(rows):
        case('live', f's{i}', romaji(kana) + '{e}', want)
    if IME != 'msime':                   # with time for Zenz to answer
        for i, (want, kana) in enumerate(rows[:40]):
            case('live-wait', f's{i}', romaji(kana) + '{e}', want, wait=2.2)


def space(rows):
    for i, (want, kana) in enumerate(rows):
        case('space1', f's{i}', romaji(kana) + '{s}{e}', want)
    # With live conversion the first Space goes back to the reading; the
    # second one converts.
    for i, (want, kana) in enumerate(rows):
        case('space2', f's{i}', romaji(kana) + '{s}{s}{e}', want)


def slips(rows):
    rng = random.Random(7)
    for i, (want, kana) in enumerate(rows):
        kind, t = slip(romaji(kana), rng)
        case('slip', f's{i}-{kind}', t + '{s}{e}', want, romaji(kana))


# Other slips, and Space after any time from at once to a second.
def slips_any_time(rows):
    rng = random.Random(11)
    for i, (want, kana) in enumerate(rows):
        kind, t = slip(romaji(kana), rng)
        case('slip-any-time', f's{i}-{kind}', t + '{s}{e}', want, romaji(kana),
             wait=rng.choice([0.05, 0.3, 0.5, 0.7, 0.75, 0.8, 1.0]))


# Space or Enter right after the last letter, before the live conversion had
# time to show.
def fast(rows):
    for i, (want, kana) in enumerate(rows[40:90]):
        case('fast-space-enter', f's{i}', romaji(kana) + '{s}{e}', want,
             wait=0.02, after=0.05)
        case('fast-enter', f's{i}', romaji(kana) + '{e}', want, wait=0.02)


def sentences():
    rows = lines('sentences.tsv')
    for name, part in (('live', live), ('space', space), ('slip', slips), ('any', slips_any_time),
                       ('fast', fast)):
        if PART in ('', name):
            part(rows)


# The first word after mio starts (after a restart of Windows, an update):
# every process of mio is stopped, then a word is typed at once or a little
# later, and once more.
def cold():
    names = ('mozc_server.exe', 'mozc_renderer.exe', 'mozc_zenz_scorer.exe', 'llama-server.exe', 'mozc_llama_server_guard.exe')
    need = lines('need_zenz.tsv')
    for lead in (0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 6, 6, 6, 6, 6):
        for n in names:
            run('taskkill', '/f', '/im', n)
        time.sleep(1)
        if lead:
            subprocess.Popen([str(DIR / 'mozc_broker.exe'), '--mode=prelaunch_processes'])
            time.sleep(lead)
            say('before typing', ps(f"Get-Process | ? {{ $_.Path -like '{DIR}*' }} | % {{ $_.Name + ':' + [int]($_.WorkingSet64/1MB) + 'MB' }}").split())
        # Slips that are put right only with Zenz; another three each time.
        for k in (1, 2, 3):
            slip, want = need.pop(0)
            case(f'cold{lead}-{k}', 'need', slip + '{s}{e}', want)
        say('running', ps(f"Get-Process | ? {{ $_.Path -like '{DIR}*' }} | % {{ $_.Name + ':' + [int]($_.WorkingSet64/1MB) + 'MB' }}").split())


def english():
    for w in dict.fromkeys((HERE / 'words.txt').read_text().split()):
        case('english', w, w + '{s}{e}', '|'.join({w, w.capitalize(), {'youtube': 'YouTube', 'github': 'GitHub'}.get(w, w)}))


def main():
    for h, title, cls, _ in windows():
        if cls not in ('Shell_TrayWnd', 'Progman', 'WorkerW') and title:
            user32.ShowWindow(h, 6)
    if IME == 'msime':
        languages(MS_TIP, MS_TIP)
        time.sleep(3)
    else:
        if IME != 'installed': install({'new': 'new.msi', 'old': 'old.msi', 'swap': 'old.msi'}[IME])
        languages(MIO_TIP, MS_TIP)
        time.sleep(3)
    notepad(); warm()
    shot(f'{sys.argv[2]}-start')
    if IME == 'installed': shot('installed')
    reported('reported')
    if IME == 'swap':
        say('--- new version over it, nothing restarted, same Notepad')
        install('new.msi', False)
        focus(hw); time.sleep(0.5); ime_open(edit, True); time.sleep(0.5)
        warm(); shot('swap-same-notepad'); reported('same-notepad')
        say('--- new Notepad, still no restart')
        run('taskkill', '/f', '/im', 'notepad.exe'); time.sleep(1)
        notepad(); warm(); shot('swap-new-notepad'); reported('new-notepad')
        say('mio processes', ps(f"Get-Process | ? {{ $_.Path -like '{DIR}*' }} | % {{ $_.Name + ' ' + $_.StartTime }}"))
    else:
        if PART == 'cold':
            cold()
        if PART == 'zenz':
            for i, (want, kana) in enumerate(lines('sentences.tsv')[:12]):
                case('live-wait', f's{i}', romaji(kana) + '{e}', want, wait=2.2)
            import zenz_time
            pipes = [p for p in os.listdir('\\\\.\\pipe\\') if 'zenz' in p.lower()]
            say('pipes', pipes)
            for p in pipes:
                if 'smalllm' not in p:
                    zenz_time.main(say, r'\\.\pipe' + '\\' + p)
        if PART in ('', 'slip'):
            english()
        sentences()
        # Live or not, the same word again after use: learning must not spoil it.
        reported('reported-after-use')
    groups = {}
    for r in results:
        g = groups.setdefault(r['group'], [0, 0]); g[1] += 1; g[0] += r['ok']
    for g, (a, b) in groups.items():
        say('TOTAL', sys.argv[2], g, f'{a}/{b}', f'{100 * a / b:.1f}%')
    (W / f'{sys.argv[2]}.json').write_text(json.dumps(results, ensure_ascii=False, indent=0), encoding='utf-8')


main()

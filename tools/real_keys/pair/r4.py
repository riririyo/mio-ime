# Checks of the fourth round (run inside pair.py).
#   r4gray: the key that takes the gray word, over an update of the released
#   mio.  r4shelf: the handle of the copy shelf.  r4zenz: with the real Zenz.
#   r4drag: large pictures.  r4pics: the same screens with two builds.
# Everything printed is what was really on the screen or on disk.
exec(compile((HERE / 'r2.py').read_text('utf-8').split('\ndir_of_broker =')[0], 'r2.py', 'exec'), globals())
from pywinauto import Desktop

TOOL = str(pathlib.Path(BROKER).parent / 'mozc_tool.exe')
VK_HENKAN = 0x1C


def ui_window(words, timeout=40):
    end = time.time() + timeout
    while time.time() < end:
        for w in Desktop(backend='uia').windows():
            try:
                if any(x in w.window_text() for x in words): return w
            except Exception:
                pass
        time.sleep(0.5)


def control(w, name, kind=None):
    for c in w.descendants():
        try:
            if c.window_text() == name and (kind is None or c.element_info.control_type == kind): return c
        except Exception:
            pass


def center(r): return (r.left + r.right) // 2, (r.top + r.bottom) // 2
def press(w, name, kind=None):
    c = control(w, name, kind); click(*center(c.rectangle())); time.sleep(1.5); return c


def settings(page=None):
    subprocess.Popen([TOOL, '--mode=config_dialog']); time.sleep(6)
    w = ui_window(['mio の設定']); time.sleep(1)
    if page: press(w, page, 'CheckBox')
    return w


def close_settings(w):
    press(w, '保存して閉じる', 'Button'); time.sleep(3)
    if ui_window(['mio の設定'], 2): w.close(); time.sleep(2)


def restart_mio():
    d = pathlib.Path(BROKER).parent
    ps(f"Get-Process | ? {{ $_.Path -like '{d}*' }} | Stop-Process -Force"); time.sleep(3)
    subprocess.Popen([BROKER, '--mode=prelaunch_processes']); time.sleep(12)


# ---- the gray word ----
def config(tag):
    c = Conv(); o = c.ask(c.cp.Input.GET_CONFIG).config
    names = type(o).InlineCompletionAcceptKey
    say('R4 config', tag, 'key', names.Name(o.run_with_you_inline_accept_key), 'stored', o.HasField('run_with_you_inline_accept_key'))
    return c


def focused():
    class G(ctypes.Structure):
        _fields_ = [('size', wintypes.DWORD), ('flags', wintypes.DWORD), ('active', wintypes.HWND), ('focus', wintypes.HWND),
                    ('capture', wintypes.HWND), ('menu', wintypes.HWND), ('move', wintypes.HWND), ('caret', wintypes.HWND), ('r', wintypes.RECT)]
    g = G(); g.size = ctypes.sizeof(g); user32.GetGUIThreadInfo(0, ctypes.byref(g))
    return g.focus


SENTENCE = 'siryouwookuttekudasai'
def teach():
    clear(); letters(SENTENCE); time.sleep(1.5); tap('enter'); time.sleep(1.2); got = text(); leave(); clear()
    return got


def gray(tag, keys=('enter', 'tab')):
    for wait in (0.35, 1.5):
        for k in keys:
            taught = teach()
            letters('siryou'); time.sleep(1.2); tap('space'); time.sleep(wait); shot(f'gray-{tag}-{k}-{int(wait * 10)}-a', (100, 80, 1000, 420))
            tap(k); time.sleep(1.2); shot(f'gray-{tag}-{k}-{int(wait * 10)}-b', (100, 80, 1000, 420))
            first = text(); same = focused() == edit
            tap('enter'); time.sleep(0.8)
            say('R4 gray', tag, k, wait, '| taught', repr(taught), '| after key', repr(first), '| then Enter', repr(text()), '| focus in edit', same)
            leave()


EDGE_PAGE = """<meta charset=utf-8><title>gray</title><body style='margin:8px;font:20px "Yu Gothic UI"'>
<textarea id=a rows=4 cols=30 style='font:inherit'></textarea><br><input id=b style='font:inherit'><button id=c>次の欄</button>
<script>setInterval(()=>{document.title='gray|'+JSON.stringify(a.value)+'|'+document.activeElement.id+'|'},200)</script>"""


def gray_edge(tag):
    p = W / f'gray-{tag}.html'; p.write_text(EDGE_PAGE, 'utf-8')
    before = {x[0] for x in windows()}
    subprocess.Popen([EDGE, '--no-first-run', '--no-default-browser-check', '--disable-features=msEdgeSidebarV2',
                      '--user-data-dir=' + str(W / ('edge-' + tag)), '--app=' + p.as_uri()])
    h = find(lambda w: w[2] == 'Chrome_WidgetWin_1' and w[0] not in before and 'gray' in w[1], 40)[0]
    time.sleep(5); place(h, 1000, 80, 800, 500); focus(h); time.sleep(1)
    r = [w[3] for w in windows() if w[0] == h][0]

    def value(): return (title(h) or [''])[0]

    def fresh():
        click(r[0] + 100, r[1] + 110); time.sleep(0.5); combo('ctrl', 'a'); tap('back'); time.sleep(0.5)

    fresh(); say('R4 edge ime', ime_open(h, True))
    for k in ('enter', 'tab'):
        fresh(); letters(SENTENCE); time.sleep(1.5); tap('enter'); time.sleep(1.5); taught = value(); leave(); fresh()
        letters('siryou'); time.sleep(1.2); tap('space'); time.sleep(1.5); shot(f'edge-{tag}-{k}-a', r)
        tap(k); time.sleep(1.5); shot(f'edge-{tag}-{k}-b', r); first = value()
        tap('enter'); time.sleep(1)
        say('R4 edge', tag, k, '| taught', repr(taught), '| after key', repr(first), '| then Enter', repr(value()))
        leave()
    user32.PostMessageW(h, 0x0010, 0, 0); time.sleep(2)


def r4gray():
    global hw, edit
    config('released-fresh').reset()
    gray('released', keys=('enter',))
    # the released dialog stores the whole config, with the Enter it showed
    w = settings('入力の補助')
    for n in range(2):      # off and on again: applied, so the dialog writes
        press(w, '続きをグレーの文字で出す', 'CheckBox'); press(w, '適用', 'Button'); time.sleep(2)
        say('R4 released gray switch', checkbox(w, '続きをグレーの文字で出す'))
    shot('released-dialog', full=True); close_settings(w)
    config('released-saved')
    back_to_notepad(); gray('released-saved', keys=('enter',))
    # update over it
    run('taskkill', '/f', '/im', 'notepad.exe'); time.sleep(1)
    r = run('msiexec', '/i', str(W / 'new.msi'), '/qn', '/norestart')
    say('R4 update', r.returncode, ps(f"(Get-Item '{pathlib.Path(BROKER).parent}\\mozc_server.exe').VersionInfo.FileVersion"))
    restart_mio(); notepad()
    config('updated')
    back_to_notepad(); gray('updated'); gray_edge('updated')
    # Enter chosen again in the settings, and kept over a restart
    w = settings('入力の補助')
    box = control(w, 'グレーの文字を入れるキー', 'ComboBox'); click(*center(box.rectangle())); time.sleep(1.5); shot('combo', full=True)
    tap('up'); tap('up'); tap('enter'); time.sleep(1); shot('combo-chosen', full=True); close_settings(w)
    config('chosen-enter')
    run('taskkill', '/f', '/im', 'notepad.exe'); restart_mio(); notepad()
    config('after-restart')
    w = settings('入力の補助'); shot('dialog-after-restart', full=True); close_settings(w)
    config('after-reopen'); back_to_notepad(); gray('enter-again')


# ---- the handle of the copy shelf ----
def shelf(kind):
    return [x for x in windows() if x[2] == 'SakiyomiCopyShelf' + kind]
def is_open(): return bool(shelf('Panel'))
def handle_point():
    r = shelf('Handle')[0][3]; return (r[0] + r[2]) // 2, (r[1] + r[3]) // 2
def away(): move_abs(960, 450); time.sleep(0.3)


def shut():
    away()
    for _ in range(3):
        time.sleep(1.5)
        if not is_open(): return True
        click(*handle_point()); time.sleep(0.3); away()
    return not is_open()


def hover():
    move_abs(960, 450); time.sleep(0.3); x, y = handle_point()
    move_abs(x - 3, y); time.sleep(0.1); move_abs(x, y); time.sleep(1.5)
    return is_open()


def handle_menu(tag, choose=None):
    x, y = handle_point(); move_abs(x, y); time.sleep(0.5); mouse(0x0008); time.sleep(0.05); mouse(0x0010); time.sleep(1.5)
    shot(f'menu-{tag}', full=True)
    item = None
    for m in Desktop(backend='uia').windows():
        try:
            for c in m.descendants(control_type='MenuItem'):
                if c.window_text() == 'マウスが触れただけでは棚を開かない': item = c
        except Exception:
            pass
    say('R4 menu', tag, 'item', bool(item))
    if choose and item: click(*center(item.rectangle())); time.sleep(2)
    else: tap('esc'); time.sleep(0.5)


def checkbox(w, name): return control(w, name, 'CheckBox').get_toggle_state()


def r4shelf():
    for h in (hw,): user32.ShowWindow(h, 6)
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(8)
    say('R4 shut', shut())
    say('R4 off: touch opens', hover()); shot('off-hover', full=True); say('R4 shut', shut())
    click(*handle_point()); time.sleep(1); away(); time.sleep(3); say('R4 off: click-opened still open 3 s after the mouse left', is_open()); say('R4 shut', shut())
    handle_menu('turn-on', choose=True); say('R4 shut', shut())
    say('R4 on: touch opens', hover()); shot('on-hover', full=True)
    click(*handle_point()); time.sleep(1.5); say('R4 on: click opens', is_open()); shot('on-click', full=True)
    away(); time.sleep(3); say('R4 on: still open 3 s after the mouse left', is_open())
    click(*handle_point()) if not is_open() else None
    time.sleep(1); click(*handle_point()); time.sleep(1.5); say('R4 on: second click closes', not is_open())
    say('R4 shut', shut())
    powershell(DRAW + "[Windows.Forms.Clipboard]::SetText('クリック設定の確認')"); time.sleep(2); say('R4 on: copy opens', is_open()); shot('on-copy', full=True)
    say('R4 shut', shut())
    folder = W / 'dragsrc'; folder.mkdir(exist_ok=True); (folder / 'note.txt').write_text('x', 'utf-8')
    subprocess.Popen(['explorer.exe', str(folder)]); time.sleep(6)
    e = find(lambda w: w[2] == 'CabinetWClass', 20)[0]; place(e, 20, 20, 900, 700); focus(e); time.sleep(2)
    w = ui_window(['dragsrc']); item = None
    for c in w.descendants(control_type='ListItem'):
        if c.window_text().startswith('note'): item = c
    x0, y0 = center(item.rectangle()); x1, y1 = handle_point()
    move_abs(x0, y0); time.sleep(0.5); mouse(0x0002); time.sleep(0.5)
    for i in range(1, 31): move_abs(x0 + (x1 - x0) * i / 30, y0 + (y1 - y0) * i / 30); time.sleep(0.03)
    time.sleep(1.5); say('R4 on: a drag onto the handle opens', is_open()); shot('on-drag', full=True)
    move_abs(x0, y0); time.sleep(0.5); tap('esc'); time.sleep(0.3); mouse(0x0004); time.sleep(1); user32.ShowWindow(e, 6)
    say('R4 shut', shut())
    # restart
    restart_mio()
    if not shelf('Handle'): subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(8)
    say('R4 shut', shut()); say('R4 after restart: touch opens', hover()); handle_menu('after-restart')
    say('R4 shut', shut())
    # the settings dialog shows it and changes it
    w = settings('コピー棚'); place_dialog(w); say('R4 dialog shows', checkbox(w, 'マウスが触れただけでは棚を開かない')); shot('dialog-on', full=True)
    press(w, 'マウスが触れただけでは棚を開かない', 'CheckBox'); press(w, '適用', 'Button'); time.sleep(3)
    say('R4 shut', shut()); say('R4 dialog off: touch opens', hover()); handle_menu('dialog-off'); say('R4 shut', shut())
    press(w, 'マウスが触れただけでは棚を開かない', 'CheckBox'); press(w, '適用', 'Button'); time.sleep(3)
    say('R4 shut', shut()); say('R4 dialog on: touch opens', hover()); say('R4 shut', shut())
    # the menu changes it while the dialog is open
    handle_menu('turn-off', choose=True); time.sleep(3)
    say('R4 dialog after menu', checkbox(w, 'マウスが触れただけでは棚を開かない')); shot('dialog-after-menu', full=True)
    close_settings(w); say('R4 shut', shut()); say('R4 menu off, dialog saved and closed: touch opens', hover()); handle_menu('end')


def place_dialog(w):
    place(w.handle, 20, 20, 1200, 900); time.sleep(1.5)


# ---- the real Zenz ----
def r4zenz():
    c = Conv(); set_live(c, True)
    keep = c.take
    def take(o):
        keep(o)
        if o.HasField('zenz_live_correction_debug') or o.zenz_live_correction_applied:
            c.zenz = ('applied' if o.zenz_live_correction_applied else o.zenz_live_correction_debug)
    c.take = take
    for k in ('kuro-dokakuro-doko-do', 'kuro-doko-do'):
        for n in range(10):
            c.reset(); c.zenz = ''; c.type(k); c.pump(2.4); shown = c.pre
            c.key(special=4); c.pump(0.6)
            say('R4 conv', n, k, '| shown', shown, '| after Space', c.pre, '| zenz', c.zenz)
            c.key(special=10); c.key(special=10); c.pre = ''; c.words = []; c.due = None
    back_to_notepad()
    for k, tag in (('kuro-dokakuro-doko-do', 'long'), ('kuro-doko-do', 'short')):
        for n in range(10):
            clear(); letters(k); time.sleep(2.4); shot(f'z-{tag}-{n}', (100, 80, 1000, 420)); leave()
        seq(f'{tag}-commit', k, 'space', 'enter', wait=2.4); leave()
    for n in range(3):
        seq(f'chrome{n}', 'chromedehiraku', 'space', 'space', 'enter', wait=1.5, pictures=n == 0); leave()
    for live, k in ((True, 'denhsa'), (False, 'arigatpu')):
        set_live(c, live); back_to_notepad(); L = 'live' if live else 'nolive'
        seq(f'{L}-esc', k, 'space', 'esc', 'esc', pictures=True); leave()
        seq(f'{L}-again', k, 'space', pictures=True); leave()
        seq(f'{L}-second-space', k, 'space', 'space', 'enter'); leave()
        seq(f'{L}-after-second', k, 'space', pictures=True); leave()


# ---- large pictures ----
def r4drag():
    from PIL import Image, ImageChops
    os.environ['OLD'] = '1'; os.environ['BIGS'] = '5'
    r2drag()
    folder = W / 'bigdir'; folder.mkdir(exist_ok=True)
    subprocess.Popen(['explorer.exe', str(folder)]); time.sleep(5)
    e = find(lambda w: w[2] == 'CabinetWClass' and 'bigdir' in w[1], 20)[0]
    place(e, 20, 60, 560, 500)
    for n in range(3):
        copy_big(20 + n); src = W / f'src{n}.png'
        powershell(DRAW + f"[Windows.Forms.Clipboard]::GetImage().Save('{src}', [Drawing.Imaging.ImageFormat]::Png)")
        for f in folder.iterdir(): f.unlink()
        focus(e); time.sleep(1); shelf_drag(*drop_on(e)); time.sleep(4)
        for f in folder.iterdir():
            a = Image.open(f).convert('RGB'); b = Image.open(src).convert('RGB')
            say('R4 explorer 4k', n, a.size, f.stat().st_size, 'bytes; same pixels as copied', a.size == b.size and ImageChops.difference(a, b).getbbox() is None)
        if not list(folder.iterdir()): say('R4 explorer 4k', n, 'nothing arrived')


# ---- the same screens with both builds ----
def r4pics():
    c = Conv(); set_live(c, True); back_to_notepad()
    # (e)
    seq('pe', 'kuro-dokakuro-doko-do', 'space', wait=2.4, pictures=True); leave()
    # (d) the A mode
    clear(); _send(VK_HENKAN); time.sleep(0.05); _send(VK_HENKAN, True); time.sleep(0.8)
    letters('gennjou'); time.sleep(1.2); shot('pd-0', full=True); tap('space'); time.sleep(1.5); shot('pd-1', full=True)
    say('R4 pd', repr(text())); leave()
    for _ in range(2): _send(VK_HENKAN); time.sleep(0.05); _send(VK_HENKAN, True); time.sleep(0.4)
    user32.ShowWindow(hw, 6)
    # (b)
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(8); say('R4 shut', shut())
    x, y = handle_point(); move_abs(x, y); time.sleep(0.3); mouse(0x0008); time.sleep(0.05); mouse(0x0010); time.sleep(1.5)
    say('R4 handle', shelf('Handle')[0][3]); shot('pb', full=True); tap('esc'); time.sleep(0.5); shut()
    # (c)
    subprocess.Popen([TOOL, '--mode=welcome']); time.sleep(6)
    w = ui_window(['はじめに']); press(w, '次へ', 'Button'); say('R4 pc window', w.rectangle())
    for n in range(8): shot(f'pc-{n}', full=True); time.sleep(0.6)
    w.close(); time.sleep(2)
    # (a) the whole page: smaller scale, tall window
    set_scale(125); time.sleep(5); say('R4 screen', screen_size(), get_scale())
    w = settings('コピー棚'); user32.ShowWindow(w.handle, 3); time.sleep(3)
    say('R4 pa window', w.rectangle()); shot('pa', full=True)
    for x in w.descendants():
        try:
            if x.element_info.control_type in ('CheckBox', 'Text'): say('R4 pa item', repr(x.window_text()[:40]), x.rectangle())
        except Exception:
            pass


# ---- two Spaces on an English word, again and again ----
def r4chrome():
    for n in range(5):
        seq(f'chrome{n}', 'chromedehiraku', 'space', 'space', 'enter', wait=1.5, pictures=True); leave()


# ---- the same words again after they were committed once ----
def r4again():
    c = Conv(); set_live(c, True)
    last = {}
    keep = c.take
    def take(o): last['o'] = o; keep(o)
    c.take = take
    def dump(tag):
        o = last['o']
        say('R4 again', tag, '| pre', [(s.value, int(s.annotation)) for s in o.preedit.segment], '| cursor', o.preedit.cursor,
            '| hl', o.preedit.highlighted_position if o.preedit.HasField('highlighted_position') else None,
            '| cands', [x.value for x in o.candidate_window.candidate], '| focus', o.candidate_window.focused_index if o.candidate_window.HasField('focused_index') else None,
            '| words', [x.value for x in o.all_candidate_words.candidates][:5], '| result', o.result.value)
    for word in ('chromedehiraku', 'wordwotukau', 'kyouhaiitenki'):
        for n in range(4):
            c.reset(); c.type(word); c.pump(1.5); dump(f'{word} {n} typed')
            for s in range(3):
                c.key(special=4); c.pump(0.5); dump(f'{word} {n} space{s + 1}')
                if n == 0 and s == 1: break
            c.key(special=5); c.pump(0.5); dump(f'{word} {n} enter'); c.pre = ''; c.words = []; c.due = None
    back_to_notepad()
    for n in range(4):
        seq(f'chrome{n}', 'chromedehiraku', 'space', 'space', 'enter', wait=1.5, pictures=True); leave()


# ---- the drag of a large picture, both builds on one machine ----
def r4time():
    global NEWEST
    def loop(tag):
        subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(8)
        yes = open_page('accept', False, (20, 330, 560, 400))
        for n in range(8):
            copy_big(n + 1); timed_drag(*drop_on(yes), f'{tag}-{n}'); time.sleep(4)
        user32.PostMessageW(yes, 0x0010, 0, 0); time.sleep(3)
    loop('old')
    r = run('msiexec', '/i', str(W / 'new.msi'), '/qn', '/norestart'); say('R4 update', r.returncode)
    restart_mio(); loop('new')


globals()[MODE]()

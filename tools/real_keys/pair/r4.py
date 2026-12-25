# Checks of the fourth round (run inside pair.py).
exec(compile((HERE / 'r2.py').read_text('utf-8').split('\ndir_of_broker =')[0], 'r2.py', 'exec'), globals())
from pywinauto import Desktop

TOOL = str(pathlib.Path(BROKER).parent / 'mozc_tool.exe')


def ui_window(words, timeout=30):
    end = time.time() + timeout
    while time.time() < end:
        for w in Desktop(backend='uia').windows():
            try:
                if any(x in w.window_text() for x in words): return w
            except Exception:
                pass
        time.sleep(0.5)


def dump(w, tag, kinds=None):
    for c in w.descendants():
        try:
            k = c.element_info.control_type; n = c.window_text()
            if not n and k not in ('CheckBox', 'ComboBox', 'Button'): continue
            r = c.rectangle(); extra = ''
            if k in ('CheckBox', 'Button'):
                try: extra = f' toggle={c.get_toggle_state()}'
                except Exception: pass
            say('UI', tag, k, repr(n[:60]), (r.left, r.top, r.right, r.bottom), extra)
        except Exception as e:
            say('UI', tag, 'error', e)


def r4probe():
    say('R4 screen', screen_size())
    subprocess.Popen([TOOL, '--mode=config_dialog']); time.sleep(6)
    w = ui_window(['設定', 'mio']); say('R4 window', w and w.window_text(), w and w.rectangle())
    shot('config-first', full=True); dump(w, 'config')
    for n in ('コピー棚', '入力の補助', '入力'):
        found = [c for c in w.descendants() if c.window_text() == n]
        if found:
            found[0].click_input(); time.sleep(2); shot('config-' + n, full=True); dump(w, n)
    w.close(); time.sleep(2)
    subprocess.Popen([TOOL, '--mode=welcome']); time.sleep(6)
    w = ui_window(['はじめに']); say('R4 welcome', w and w.window_text(), w and w.rectangle())
    for n in range(14):
        shot(f'welcome-{n}', full=True)
        nxt = [c for c in w.descendants(control_type='Button') if c.window_text() in ('次へ', 'はじめる')]
        say('R4 welcome page', n, [c.window_text() for c in w.descendants(control_type='Text')][:4])
        if not nxt or nxt[0].window_text() == 'はじめる': break
        nxt[0].click_input(); time.sleep(1.5)
    w.close(); time.sleep(2)
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(5)
    say('R4 shelf windows', [(x[2], x[3]) for x in windows() if x[2].startswith('SakiyomiCopyShelf')])
    time.sleep(6)
    h = [x for x in windows() if x[2] == 'SakiyomiCopyShelfHandle']
    say('R4 handle', h and h[0][3])
    if h:
        r = h[0][3]; move_abs((r[0] + r[2]) // 2, (r[1] + r[3]) // 2); time.sleep(0.3); mouse(0x0008); time.sleep(0.05); mouse(0x0010); time.sleep(1.5)
        shot('handle-menu', full=True)
        for m in Desktop(backend='uia').windows():
            try:
                for c in m.descendants(control_type='MenuItem'): say('UI menu', repr(c.window_text()), c.rectangle())
            except Exception:
                pass
        tap('esc')
    say('R4 panel after', [(x[2], x[3]) for x in windows() if x[2].startswith('SakiyomiCopyShelf')])


dir_of_broker = pathlib.Path(BROKER).parent
globals()[MODE]()

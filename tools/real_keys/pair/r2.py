# Checks of the second round (run inside pair.py, which provides the helpers).
#   r2type: keys in Notepad.  r2drag: the copy shelf.  r2pics: the same scenes
#   with two builds, for before/after pictures.
# Everything printed is what was really on the screen or on disk.

EDGE = [x for x in (r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe',
                    r'C:\Program Files\Microsoft\Edge\Application\msedge.exe') if os.path.exists(x)][0]
NEWEST = 103  # from the top of the shelf panel to the middle of its newest card


def back_to_notepad():
    focus(hw); r = wintypes.RECT(); user32.GetWindowRect(edit, ctypes.byref(r))
    click(r.left + 60, r.top + 40); time.sleep(0.3)


def state(): return text() + (' [list]' if candidates() else '')


def act(k):
    if isinstance(k, tuple): combo(*k)
    else: tap(k)


def seq(tag, keys, *rest, wait=1.2, after=0.7, pictures=False):
    clear(); letters(keys); time.sleep(wait); out = [state()]
    if pictures: shot(f'{tag}-0', full=True)
    for n, k in enumerate(rest, 1):
        act(k); time.sleep(after); out.append(state())
        if pictures: shot(f'{tag}-{n}', full=True)
    say('R2', tag, '|', ' | '.join(repr(x) for x in out))
    return out


def set_live(c, on):
    o = c.ask(c.cp.Input.GET_CONFIG)
    i = c.cp.Input(); i.type = c.cp.Input.SET_CONFIG; i.config.CopyFrom(o.config); i.config.use_live_conversion = on
    c.raw(i.SerializeToString()); time.sleep(2)
    o = c.ask(c.cp.Input.GET_CONFIG)
    say('R2 config live', o.config.use_live_conversion, 'zenz', o.config.use_zenz_live_correction,
        'shelf', o.config.run_with_you_copy_shelf)


def r2type():
    c = Conv(); set_live(c, True)
    say('R2 processes', procs(dir_of_broker))
    # 7 short English that is already shown
    for n in range(3):
        seq(f'chrome-slow{n}', 'chromedehiraku', 'space', 'space', 'enter', pictures=n == 0); leave()
    seq('chrome-fast', 'chromedehiraku', 'space', 'space', 'enter', wait=0.05); leave()
    # 8 Esc and F6 on a word that differs from what was shown
    for live in (True, False):
        set_live(c, live); back_to_notepad(); L = 'live' if live else 'nolive'
        for k in ('ssdnoyouryou', 'usbwosasu', 'htmlnotagu'):
            seq(f'{L}-esc-{k[:6]}', k, 'space', 'esc', 'esc', pictures=k == 'ssdnoyouryou'); leave()
            seq(f'{L}-f6-{k[:6]}', k, 'space', 'f6', 'enter', pictures=False); leave()
    set_live(c, True); back_to_notepad()
    # 9 frank
    seq('frank', 'frank', 'space', 'enter', pictures=True); leave()
    seq('frankni', 'frankni', 'space', 'enter', pictures=True); leave()
    seq('frank-wrong', 'frank', 'space', 'space', 'enter'); leave()
    seq('frank-after', 'frank', 'space', 'space', 'enter', pictures=True); leave()
    seq('frank-after-fast', 'frank', 'space', 'enter', wait=0.05); leave()
    seq('frankni-after', 'frankni', 'space', 'enter', wait=0.05); leave()
    # 10 nothing but closing words after the end of a sentence
    for k in ('kyouhaiitennkidesune.', 'asitahaamegahurisoudesu.', 'mazidayo.', 'kyouha', 'asitahayasumidesu.'):
        clear(); letters(k); time.sleep(1.2); tap('enter'); time.sleep(1.2)
        say('R2 after', k, repr(text()), 'list window', bool(candidates())); shot('after-' + k[:6], full=True)
        leave()
    req = c.cp.Input(); req.type = c.cp.Input.SET_REQUEST; req.request.zero_query_suggestion = True
    c.raw(req.SerializeToString())
    for k in ('kyouhaiitennkidesune.', 'asitahaamegahurisoudesu.', 'mazidayo.', 'sorehaiine.'):
        c.reset(); c.type(k); c.pump(1.0); c.words = []; c.key(special=5); c.pump(0.5)
        say('R2 server after', k, repr(c.result), 'offers', c.words[:6])
    c.reset(); back_to_notepad()
    # 11 the real Zenz
    for k in ('kuro-dokakuro-doko-do', 'kuro-doko-do'):
        for n in range(5):
            seq(f'zenz-slow-{len(k)}-{n}', k, 'space', wait=2.4, pictures=n == 0); leave()
        for n in range(5):
            seq(f'zenz-fast-{len(k)}-{n}', k, 'space', wait=0.05, pictures=False); leave()
    seq('shift-right', 'kuro-dokakuro-doko-do', 'space', ('shift', 'right'), 'enter', wait=2.4, pictures=True); leave()
    seq('shift-right-next', 'kuro-dokakuro-doko-do', 'space', wait=2.4, pictures=True); leave()


# ---- what the real Zenz answers, and what becomes of it ----
def r2zenz():
    import urllib.request
    c = Conv(); set_live(c, True)
    keep = c.take
    def take(o):
        keep(o)
        if o.HasField('zenz_live_correction_debug') or o.zenz_live_correction_applied:
            c.zenz = ('applied' if o.zenz_live_correction_applied else o.zenz_live_correction_debug)
    c.take = take
    for k in ('kuro-dokakuro-doko-do', 'kuro-doko-do'):
        for speed, wait in (('slow', 2.4), ('fast', 0.0)):
            for n in range(5):
                c.reset(); c.zenz = ''; c.type(k); c.pump(wait); shown = c.pre
                c.key(special=4); c.pump(0.6)
                say('R2 conv', speed, n, k, '| shown', shown, '| after Space', c.pre, '| zenz', c.zenz)
                c.key(special=10); c.key(special=10); c.pre = ''; c.words = []; c.due = None
    cmd = ps("Get-CimInstance Win32_Process -Filter \"Name='llama-server.exe'\" | % { $_.CommandLine }")
    port = re.search(r'--port (\d+)', cmd); key = re.search(r'--api-key (\S+)', cmd)
    say('R2 llama', bool(port), bool(key))
    if port and key:
        for reading in ('クロードカクロードコード', 'クロードコード', 'クロードカクロード'):
            body = json.dumps(dict(prompt='\uee02\uee00' + reading + '\uee01', n_predict=64, temperature=0, top_k=1)).encode()
            req = urllib.request.Request(f'http://127.0.0.1:{port[1]}/completion', body,
                                         {'Content-Type': 'application/json', 'Authorization': 'Bearer ' + key[1].strip('"')})
            try: say('R2 llama', reading, '->', repr(json.loads(urllib.request.urlopen(req, timeout=60).read())['content']))
            except Exception as e: say('R2 llama', reading, 'failed', e)
    # a word that differs from what is shown, with live conversion off and on
    for live in (False, True):
        set_live(c, live); back_to_notepad(); L = 'live' if live else 'nolive'
        for k in ('denhsa', 'arigatpu', 'kyouhaamegahururasii'):
            seq(f'{L}-esc-{k[:6]}', k, 'space', 'esc', 'esc', pictures=True); leave()


# ---- the copy shelf ----
def powershell(script):
    p = W / 'r2.ps1'; p.write_text(script, 'utf-8-sig')
    r = run('powershell', '-NoProfile', '-STA', '-ExecutionPolicy', 'Bypass', '-File', str(p))
    return (r.stdout + r.stderr).decode('mbcs', 'replace').strip()


DRAW = "Add-Type -A System.Windows.Forms,System.Drawing\n"
def copy_quad():
    # red | green over blue | yellow: shows both colours and orientation
    powershell(DRAW + "$b = New-Object Drawing.Bitmap 320,200; $g = [Drawing.Graphics]::FromImage($b)\n"
               "$g.FillRectangle([Drawing.Brushes]::Red,0,0,160,100); $g.FillRectangle([Drawing.Brushes]::Lime,160,0,160,100)\n"
               "$g.FillRectangle([Drawing.Brushes]::Blue,0,100,160,100); $g.FillRectangle([Drawing.Brushes]::Yellow,160,100,160,100)\n"
               "[Windows.Forms.Clipboard]::SetImage($b)\n")
    time.sleep(3)


def copy_big(seed):
    # a 3840x2160 picture that looks like a screen full of windows and text
    say('R2 big', powershell(DRAW + "$r = New-Object Random " + str(seed) + "; $b = New-Object Drawing.Bitmap 3840,2160; $g = [Drawing.Graphics]::FromImage($b)\n"
        "$g.Clear([Drawing.Color]::White); $f = New-Object Drawing.Font 'Yu Gothic UI',14\n"
        "for ($i=0; $i -lt 250; $i++) { $br = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb($r.Next(256),$r.Next(256),$r.Next(256))); $g.FillRectangle($br,$r.Next(3700),$r.Next(2100),$r.Next(20,500),$r.Next(10,200)) }\n"
        "for ($i=0; $i -lt 90; $i++) { $g.DrawString(('画面の文章 ' * 8) + $r.Next(999999), $f, [Drawing.Brushes]::Black, 40, $i*24) }\n"
        "[Windows.Forms.Clipboard]::SetImage($b); 'ok'"))
    time.sleep(5)


def panel():
    p = [w for w in windows() if w[2] == 'SakiyomiCopyShelfPanel']
    if not p:
        subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(2)
        p = [w for w in windows() if w[2] == 'SakiyomiCopyShelfPanel']
    return p[0]


def grab_point():
    r = panel()[3]
    return (r[0] + r[2]) // 2, r[1] + NEWEST


def temp_files():
    return sorted((f.name, f.stat().st_size) for d in LOW.rglob('copy_shelf_drag') for f in d.iterdir())


PAGE = """<meta charset=utf-8><title>drop</title><body style='margin:0;height:100vh;background:#eef;font:20px "Yu Gothic UI"'>
<div id=o style='padding:8px'>ここにドロップ</div><img id=i style='display:block;margin:8px;max-width:90%;max-height:70vh'>
<script>
const REFUSE=%s;
addEventListener('dragenter',e=>e.preventDefault());
addEventListener('dragover',e=>{e.preventDefault(); if(REFUSE) e.dataTransfer.dropEffect='none'});
addEventListener('drop',async e=>{e.preventDefault();
 const f=[...e.dataTransfer.files]; const s=e.dataTransfer.getData('text');
 let t='drop types='+[...e.dataTransfer.types]+' files='+f.map(x=>x.name+':'+x.size+':'+x.type)+(s?' text='+s:'');
 document.title=t; o.textContent=t;
 if(f.length&&f[0].type.startsWith('image/')){ i.src=URL.createObjectURL(f[0]); }
 await new Promise(r=>setTimeout(r,3000));
 for(const x of f){try{t+=' read='+(await x.arrayBuffer()).byteLength;
   const b=await createImageBitmap(x); const c=new OffscreenCanvas(b.width,b.height).getContext('2d'); c.drawImage(b,0,0);
   const px=(u,v)=>[...c.getImageData(b.width*u|0,b.height*v|0,1,1).data].slice(0,3).join('.');
   t+=' size='+b.width+'x'+b.height+' corners='+[px(.25,.25),px(.75,.25),px(.25,.75),px(.75,.75)].join('/')}catch(err){t+=' read=ERROR '+err}}
 document.title=t; o.textContent=t})
</script>"""


def open_page(name, refuse, box):
    p = W / f'{name}.html'
    p.write_text(PAGE.replace('%s', 'true' if refuse else 'false').replace('<title>drop', f'<title>{name}'), 'utf-8')
    before = {x[0] for x in windows()}
    subprocess.Popen([EDGE, '--no-first-run', '--no-default-browser-check', '--disable-features=msEdgeSidebarV2',
                      '--user-data-dir=' + str(W / name), '--app=' + p.as_uri()])
    h = find(lambda w: w[2] == 'Chrome_WidgetWin_1' and w[0] not in before and name in w[1], 40)[0]
    time.sleep(4); place(h, *box); focus(h); time.sleep(1)
    return h


def title(h): return [w[1] for w in windows() if w[0] == h]
def drop_on(h):
    r = [w[3] for w in windows() if w[0] == h][0]
    return (r[0] + r[2]) // 2, (r[1] + r[3]) // 2


def shelf_drag(x1, y1, cancel=False):
    x0, y0 = grab_point()
    move_abs(x0, y0); time.sleep(0.3); mouse(0x0002); time.sleep(0.3)
    for k in range(1, 6): move_abs(x0 - 4 * k, y0); time.sleep(0.03)
    time.sleep(0.8)
    for i in range(1, 41):
        f = i / 40; move_abs(x0 - 20 + (x1 - x0 + 20) * f, y0 + (y1 - y0) * f); time.sleep(0.02)
    time.sleep(0.5)
    if cancel: tap('esc'); time.sleep(0.5)
    mouse(0x0004); time.sleep(0.5)


def timed_drag(x1, y1, tag):
    # how long the shelf does not answer once the mouse has moved: the time the
    # drag takes to start
    x0, y0 = grab_point(); h = panel()[0]
    move_abs(x0, y0); time.sleep(0.5); mouse(0x0002); time.sleep(0.5)
    wall = time.time(); t0 = time.perf_counter()
    for k in range(1, 4): move_abs(x0 - 8 * k, y0)
    worst = 0; until = t0 + 3; res = ctypes.c_size_t()
    while time.perf_counter() < until:
        a = time.perf_counter()
        user32.SendMessageTimeoutW(h, 0, 0, 0, 0x0001, 10000, ctypes.byref(res))
        worst = max(worst, time.perf_counter() - a); time.sleep(0.002)
    made = [(f.name, f.stat().st_size, round((f.stat().st_mtime - wall) * 1000))
            for d in LOW.rglob('copy_shelf_drag') for f in d.iterdir() if f.stat().st_mtime >= wall - 0.5]
    for i in range(1, 41):
        f = i / 40; move_abs(x0 - 24 + (x1 - x0 + 24) * f, y0 + (y1 - y0) * f); time.sleep(0.02)
    time.sleep(0.5); mouse(0x0004)
    say('R2 time', tag, 'shelf busy for', round(worst * 1000), 'ms; file (name, bytes, written after ms)', made)


def menu(downs, tag):
    r = panel()[3]
    mouse_move((r[0] + r[2]) // 2, r[1] + 22); time.sleep(0.3); mouse(0x0008); time.sleep(0.05); mouse(0x0010); time.sleep(1)
    for _ in range(downs): tap('down'); time.sleep(0.1)
    shot('menu-' + tag, full=True); tap('enter'); time.sleep(1.5)


def r2drag():
    old = os.environ.get('OLD') == '1'
    say('R2 wordpad exists', bool(glob.glob(r'C:\Program Files\Windows NT\Accessories\wordpad.exe')))
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(5)
    no = open_page('refuse', True, (20, 20, 480, 300))
    yes = open_page('accept', False, (20, 330, 560, 400))
    copy_quad(); say('R2 panel', panel()[3]); shot('shelf-quad', full=True)
    say('R2 temp at start', temp_files())
    # refused: by a page, by the shelf itself, by Esc
    shelf_drag(*drop_on(no)); time.sleep(1); say('R2 refused-page', title(no), 'temp', temp_files())
    shelf_drag(grab_point()[0], grab_point()[1] - 30); time.sleep(1); say('R2 refused-shelf temp', temp_files())
    focus(yes); shelf_drag(*drop_on(yes), cancel=True); time.sleep(1); say('R2 cancelled', title(yes), 'temp', temp_files())
    # into the browser
    focus(yes); shelf_drag(*drop_on(yes)); time.sleep(5); say('R2 edge', title(yes), 'temp', temp_files()); shot('edge-drop', full=True)
    # into a folder
    for h in (no, yes): user32.ShowWindow(h, 6)
    folder = W / 'dropdir'; folder.mkdir(exist_ok=True)
    subprocess.Popen(['explorer.exe', str(folder)]); time.sleep(5)
    e = find(lambda w: w[2] == 'CabinetWClass', 20)[0]
    place(e, 20, 60, 560, 500); focus(e); time.sleep(1)
    shelf_drag(*drop_on(e)); time.sleep(3); shot('explorer-drop', full=True)
    from PIL import Image
    got = list(folder.iterdir())
    say('R2 explorer', [(f.name, f.stat().st_size) for f in got])
    for f in got:
        im = Image.open(f).convert('RGB'); wd, ht = im.size
        say('R2 png', f.name, im.size, 'corners', [im.getpixel((int(wd * u), int(ht * v))) for v in (.25, .75) for u in (.25, .75)])
    user32.ShowWindow(e, 6)
    # click = copy
    powershell(DRAW + "[Windows.Forms.Clipboard]::Clear()")
    time.sleep(1); click(*grab_point()); time.sleep(1.5)
    say('R2 click-copy', powershell(DRAW + "$i = [Windows.Forms.Clipboard]::GetImage(); if ($i) { '' + $i.Width + 'x' + $i.Height } else { 'no image' }"))
    # text and files as before
    powershell(DRAW + "[Windows.Forms.Clipboard]::SetText('ドラッグ試験の文章')"); time.sleep(3)
    user32.ShowWindow(yes, 9); focus(yes); shelf_drag(*drop_on(yes)); time.sleep(5); say('R2 text-drag', title(yes))
    src = W / 'card-file.txt'; src.write_text('file card', 'utf-8')
    powershell(f"Set-Clipboard -Path '{src}'"); time.sleep(3)
    user32.ShowWindow(yes, 6); user32.ShowWindow(e, 9); focus(e); shelf_drag(*drop_on(e)); time.sleep(3)
    say('R2 file-drag', [f.name for f in folder.iterdir()], 'original still there', src.exists())
    user32.ShowWindow(e, 6); user32.ShowWindow(yes, 9); focus(yes)
    # a very large picture
    for n in range(int(os.environ.get('BIGS') or 3)):
        copy_big(n + 1); timed_drag(*drop_on(yes), f'4k-{n}'); time.sleep(5); say('R2 4k edge', title(yes))
    shot('4k-drop', full=True)
    if old: return
    # what removes the files
    say('R2 before close-all', temp_files()); menu(4, 'closeall'); say('R2 after close-all', temp_files(), 'panel', panel()[3])
    copy_quad(); focus(yes); shelf_drag(*drop_on(yes)); time.sleep(2); say('R2 before kill', temp_files())
    ps("Get-CimInstance Win32_Process | ? { $_.CommandLine -like '*copy_shelf*' } | % { Stop-Process -Id $_.ProcessId -Force }"); time.sleep(2)
    say('R2 killed', temp_files())
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(5); say('R2 restarted', temp_files())
    copy_quad(); focus(yes); shelf_drag(*drop_on(yes)); t = time.time(); say('R2 wait start', temp_files())
    for minutes in (9, 11.5):
        time.sleep(max(0, minutes * 60 - (time.time() - t))); say('R2 after minutes', minutes, temp_files())
    focus(yes); shelf_drag(*drop_on(yes)); time.sleep(2); say('R2 before off', temp_files()); menu(6, 'off'); say('R2 switched off', temp_files())


# ---- the same scenes with both builds ----
def r2pics():
    c = Conv(); set_live(c, True); back_to_notepad()
    say('R2 scale', get_scale())
    # (a) Chromeで開く after Space
    seq('pa', 'chromedehiraku', 'space', 'space', wait=1.5, pictures=True); leave()
    # (b) after 「マジだよ。」, with today and tomorrow typed before
    for k in ('kyouhaiitennkidesune.', 'asitahaamegahurisoudesu.', 'mazidayo.'):
        clear(); letters(k); time.sleep(1.2); tap('enter'); time.sleep(1.5)
    say('R2 pb', repr(text()), 'list window', bool(candidates())); shot('pb', full=True); leave()
    # (c) frank, after ｆらんｋ was committed once
    seq('pc0', 'frank', 'space', 'space', 'enter', wait=1.5, pictures=True); leave()
    seq('pc1', 'frank', 'space', wait=1.5, pictures=True); leave()
    seq('pc2', 'frankni', 'space', wait=1.5, pictures=True); leave()
    # (d) クロードコード
    seq('pd', 'kuro-dokakuro-doko-do', 'space', wait=2.4, pictures=True); leave()
    # (e) a shelf picture into the browser
    clear()
    for w in windows():
        if w[0] == hw: user32.ShowWindow(hw, 6)
    subprocess.Popen([BROKER, '--mode=copy_shelf_show']); time.sleep(5)
    sw, sh = user32.GetSystemMetrics(0), user32.GetSystemMetrics(1)
    page = open_page('accept', False, (20, 20, sw // 2, sh - 120))
    copy_quad(); shot('pe0', full=True)
    r = panel()[3]; say('R2 panel', r, 'screen', sw, sh)
    global NEWEST
    NEWEST = int(103 * user32.GetDpiForWindow(panel()[0]) / 96)
    shelf_drag(*drop_on(page)); time.sleep(6); say('R2 pe', title(page)); shot('pe1', full=True)


dir_of_broker = pathlib.Path(BROKER).parent
{'r2type': r2type, 'r2drag': r2drag, 'r2pics': r2pics, 'r2zenz': r2zenz}[MODE]()

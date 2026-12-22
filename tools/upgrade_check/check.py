"""Updates an installed sakiyomi to mio with sakiyomi's own update window."""
import base64, ctypes, datetime, hashlib, http.server, io, json, os, pathlib
import re, ssl, subprocess, sys, threading, time, winreg

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.x509.oid import NameOID
from PIL import ImageGrab
from pywinauto import Desktop

W = pathlib.Path(sys.argv[1]).resolve()
OLD, NEW = W / 'old.msi', W / 'new.msi'
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')
PROFILE = pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow/Mozc'
HOSTS = pathlib.Path(r'C:\Windows\System32\drivers\etc\hosts')
failures = []


def say(*a):
    print(datetime.datetime.now().strftime('%H:%M:%S'), *a, flush=True)


def check(ok, what):
    say('OK  ' if ok else 'FAIL', what)
    if not ok:
        failures.append(what)


def shot(name, box=None):
    try:
        im = ImageGrab.grab(bbox=box).convert('P', palette=1, colors=128)
        b = io.BytesIO()
        im.save(b, 'PNG', optimize=True)
        s = base64.b64encode(b.getvalue()).decode()
        print(f'IMG-BEGIN {name} {im.size}')
        for i in range(0, len(s), 4000):
            print('IMG ' + s[i:i + 4000])
        print('IMG-END', flush=True)
    except Exception as e:
        say('no picture', name, e)


def run(*a, timeout=600):
    return subprocess.run(a, capture_output=True, timeout=timeout)


def products():
    out = []
    for view in (winreg.KEY_WOW64_64KEY, winreg.KEY_WOW64_32KEY):
        k = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                           r'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall',
                           0, winreg.KEY_READ | view)
        for i in range(winreg.QueryInfoKey(k)[0]):
            with winreg.OpenKey(k, winreg.EnumKey(k, i)) as s:
                def v(n):
                    try:
                        return winreg.QueryValueEx(s, n)[0]
                    except OSError:
                        return ''
                if v('Publisher') == 'SUZU':
                    out.append((v('DisplayName'), v('DisplayVersion')))
    return sorted(set(out))


def ps(cmd):
    return run('pwsh', '-NoProfile', '-Command', cmd).stdout.decode('utf-8', 'replace').strip()


def versions():
    return ps(f"Get-ChildItem '{DIR}' -Filter mozc_*.exe | % {{ $_.Name + ' ' + "
              "$_.VersionInfo.FileVersion + ' ' + $_.VersionInfo.ProductName }")


def files():
    out = {}
    for p in PROFILE.rglob('*'):
        if p.is_file():
            try:
                out[str(p.relative_to(PROFILE))] = hashlib.sha256(p.read_bytes()).hexdigest()
            except OSError as e:
                out[str(p.relative_to(PROFILE))] = f'locked {e.errno}'
    return out


def sakiyomi_processes():
    return ps(f"Get-Process | ? {{ $_.Path -like '{DIR}*' }} | % {{ $_.Name }}").split()


# ---- GitHub, played by this machine ----
releases = {}      # path of the question -> JSON answer
downloads = {}     # path of the file -> file on disk
asked = []


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a):
        pass

    def do_GET(self):
        asked.append(f"{self.headers.get('Host')} {self.path}")
        if self.path in releases:
            answer = releases[self.path]
            if isinstance(answer, str):          # a redirect after a rename
                self.send_response(301)
                self.send_header('Location', answer)
                self.send_header('Content-Length', '0')
                self.end_headers()
                return
            body = json.dumps(answer, ensure_ascii=False).encode()
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
        elif self.path in downloads:
            body = downloads[self.path].read_bytes()
            self.send_response(200)
        else:
            body = b'{"message":"Not Found"}'
            self.send_response(404)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        try:
            self.wfile.write(body)
        except OSError:
            pass


def start_server():
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'upgrade check')])
    now = datetime.datetime.now(datetime.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name)
            .public_key(key.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now - datetime.timedelta(days=1))
            .not_valid_after(now + datetime.timedelta(days=2))
            .add_extension(x509.SubjectAlternativeName(
                [x509.DNSName('api.github.com'), x509.DNSName('github.com')]), False)
            .add_extension(x509.BasicConstraints(True, None), True)
            .sign(key, hashes.SHA256()))
    pem = W / 's.pem'
    pem.write_bytes(key.private_bytes(serialization.Encoding.PEM,
                                      serialization.PrivateFormat.TraditionalOpenSSL,
                                      serialization.NoEncryption())
                    + cert.public_bytes(serialization.Encoding.PEM))
    (W / 's.cer').write_bytes(cert.public_bytes(serialization.Encoding.DER))
    say('certificate', run('certutil', '-addstore', '-f', 'Root', str(W / 's.cer')).returncode)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(pem)
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 443), Handler)
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    with HOSTS.open('a') as f:
        f.write('\n127.0.0.1 api.github.com\n127.0.0.1 github.com\n')
    run('ipconfig', '/flushdns')


def release(repo, tag, msi, name, digest=True):
    path = f'/{repo}/releases/download/{tag}/{name}'
    downloads[path] = msi
    asset = {'name': name, 'size': msi.stat().st_size,
             'uploader': {'login': 'x', 'html_url': 'https://github.com/x'},
             'browser_download_url': 'https://github.com' + path}
    if digest:
        asset['digest'] = 'sha256:' + hashlib.sha256(msi.read_bytes()).hexdigest()
    return {'url': f'https://api.github.com/repos/{repo}/releases/1',
            'html_url': f'https://github.com/{repo}/releases/tag/{tag}',
            'id': 1, 'author': {'login': 'x', 'html_url': 'https://github.com/x'},
            'tag_name': tag, 'name': tag, 'assets': [asset], 'body': 'test'}


# ---- the update window ----
def update_window(timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        for w in Desktop(backend='uia').windows():
            try:
                if w.window_text() in ('sakiyomi の更新', 'mio の更新'):
                    return w
            except Exception:
                pass
        time.sleep(0.5)
    return None


def texts(w):
    try:
        return [c.window_text() for c in w.descendants() if c.window_text()]
    except Exception:
        return []


def wait_text(words, timeout):
    end, last = time.time() + timeout, None
    while time.time() < end:
        w = update_window(5)
        t = texts(w) if w else []
        if t and t != last:
            last = t
            say('  window:', ' | '.join(t).replace('\n', ' / '))
        for word in words:
            if any(word in x for x in t):
                return word, w
        time.sleep(0.5)
    return None, update_window(1)


def press(w, label):
    for c in w.descendants(control_type='Button'):
        if c.window_text() == label:
            try:
                c.invoke()
            except Exception:
                c.click_input()
            return True
    say('no button', label, texts(w))
    return False


def open_check():
    subprocess.Popen([str(DIR / 'mozc_tool.exe'), '--mode=update_check'])


def close_check():
    w = update_window(3)
    if w:
        press(w, '閉じる') if any(x == '閉じる' for x in texts(w)) else None
    time.sleep(3)


def window_box(w):
    r = w.rectangle()
    return (max(r.left, 0), max(r.top, 0), r.right, r.bottom)


def main():
    say('screen', ImageGrab.grab().size, 'admin', ctypes.windll.shell32.IsUserAnAdmin())
    r = run('msiexec', '/i', str(OLD), '/qn', '/norestart')
    check(r.returncode in (0, 3010), f'sakiyomi installed (exit {r.returncode})')
    say(products()); say(versions())
    PROFILE.mkdir(parents=True, exist_ok=True)
    # The converter and the drawing program of sakiyomi make their own files.
    for exe in ('mozc_server.exe', 'mozc_renderer.exe'):
        subprocess.Popen([str(DIR / exe)])
    time.sleep(12)
    run('taskkill', '/f', '/im', 'mozc_server.exe'); run('taskkill', '/f', '/im', 'mozc_renderer.exe')
    # モジレコ on (1094), 「コピーしたときに棚を開かない」 on (1102).
    cfg = PROFILE / 'config1.db'
    old = cfg.read_bytes() if cfg.exists() else b''
    say('config made by sakiyomi:', len(old), 'bytes')
    cfg.write_bytes(old + bytes([0xB0, 0x44, 0x01, 0xF0, 0x44, 0x01]))
    for n in ('my_info.tsv', 'continuation_personal.tsv', 'continuation_learned.tsv',
              'app_conversion_memory.tsv', 'reading_correction.tsv', 'pinned_candidates.tsv',
              'copy_shelf_pins.txt', 'copy_shelf_place.txt', 'typing_history.dat',
              'monthly_recap.dat', 'monthly_recap_prev.dat', 'monthly_recap_archive.dat',
              'zenz_feedback.tsv', 'typo_learned.tsv', 'welcome_shown.txt'):
        if not (PROFILE / n).exists():
            (PROFILE / n).write_bytes(f'test {n}\n'.encode())
    (PROFILE / 'copy_shelf_pins').mkdir(exist_ok=True)
    (PROFILE / 'copy_shelf_pins' / 'p1.png').write_bytes(b'test picture')
    before = files()
    say(len(before), 'files before:', ', '.join(sorted(before)))

    start_server()
    tag = 'build-20991231-0000-abc1234'
    old_question = '/repos/riririyo/run-with-you-ime/releases/latest'

    say('--- 1. an old sakiyomi after a rename: the answer has another user name')
    releases[old_question] = 'https://api.github.com/repositories/1480179379/releases/latest'
    releases['/repositories/1480179379/releases/latest'] = release(
        'renamed-user/run-with-you-ime', tag, NEW, 'sakiyomi.msi')
    open_check()
    hit, w = wait_text(['いつもの場所では', '新しい版があります', '確認できませんでした', '最新です'], 90)
    check(hit == 'いつもの場所では', f'old version refuses the renamed place (got {hit})')
    if w: shot('old-after-rename', window_box(w))
    say(asked); asked.clear()
    close_check()

    say('--- 2. the bridge: the same msi in the old repository')
    releases.clear()
    releases[old_question] = release('riririyo/run-with-you-ime', 'build-20261222-1308-8e0430b', NEW, 'sakiyomi.msi')
    open_check()
    hit, w = wait_text(['新しい版があります', 'ではありませんでした', '確認できませんでした', '最新です'], 90)
    check(hit == '新しい版があります', f'old version finds the bridge (got {hit})')
    if w: shot('old-found', window_box(w))
    if not (w and press(w, 'ダウンロードして入れる')): return
    hit, w = wait_text(['インストールを始める', 'できませんでした'], 180)
    check(hit == 'インストールを始める', f'downloaded and checked (got {hit})')
    if w: shot('old-ready', window_box(w))
    if not (w and press(w, 'インストールを始める')): return
    hit, w = wait_text(['更新が終わりました', 'もう一度試す', 'インストールしませんでした'], 600)
    if w: shot('old-installed', window_box(w))
    say('asked:', asked); asked.clear()
    p = products()
    say(p); say(versions())
    check(len(p) == 1 and p[0][0] == 'mio' and p[0][1].startswith('101.2.'), f'one product, mio 1.2: {p}')
    check('101.1.' not in versions() and '101.2.' in versions(), 'the programs are the new ones')
    svc = ps("Get-Service *Cache* | ? { $_.Name -match 'Mozc|Sakiyomi' } | % { $_.Name + ' ' + $_.Status }")
    check(svc == 'SakiyomiCacheService Running', f'service: {svc}')
    after = files()
    lost = [n for n in before if n not in after]
    changed = [n for n in before if n in after and after[n] != before[n]]
    say('new files:', [n for n in after if n not in before])
    check(not lost, f'no file lost {lost}')
    say('changed:', changed)
    learned = [n for n in changed if n.endswith(('.tsv', '.dat', '.txt', '.png')) or n == 'config1.db']
    check(not learned, f'settings and learned data are byte for byte the same {learned}')
    say('running from the new folder:', sakiyomi_processes())
    close_check()

    say('--- 3. the settings in the new version')
    subprocess.Popen([str(DIR / 'mozc_tool.exe'), '--mode=config_dialog'])
    time.sleep(12)
    shot('new-settings')
    for w in Desktop(backend='uia').windows():
        try:
            if 'mio' in w.window_text() and '設定' in w.window_text():
                say('window', w.window_text(), window_box(w))
                on = []
                for c in w.descendants(control_type='CheckBox'):
                    on.append(f'{c.window_text()[:24]}={c.get_toggle_state()}')
                say('boxes:', on)
                w.close()
        except Exception as e:
            say('window?', e)
    time.sleep(2)
    for mode in ('welcome', 'monthly_recap', 'typing_history'):
        run('taskkill', '/f', '/im', 'mozc_tool.exe')
        subprocess.Popen([str(DIR / 'mozc_tool.exe'), f'--mode={mode}'])
        time.sleep(7)
        shot('new-' + mode)
    run('taskkill', '/f', '/im', 'mozc_tool.exe')
    cfg_now = cfg.read_bytes()
    check(bytes([0xB0, 0x44, 0x01]) in cfg_now and bytes([0xF0, 0x44, 0x01]) in cfg_now,
          'モジレコ and the copy shelf setting are still on')

    say('--- 3b. every page, Japanese Windows settings, light and dark')
    ps('Set-Culture ja-JP; Set-WinUILanguageOverride ja-JP')
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Control Panel\Desktop') as k:
        winreg.SetValueEx(k, 'PreferredUILanguages', 0, winreg.REG_MULTI_SZ, ['ja-JP'])
    os.environ['LANG'] = 'ja_JP'
    ps("(New-Object -ComObject Shell.Application).MinimizeAll()")
    key = r'Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
    for light in (1, 0):
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key) as k:
            winreg.SetValueEx(k, 'AppsUseLightTheme', 0, winreg.REG_DWORD, light)
        theme = 'light' if light else 'dark'
        subprocess.Popen([str(DIR / 'mozc_tool.exe'), '--mode=config_dialog'])
        time.sleep(8)
        time.sleep(1)
        w = next((x for x in Desktop(backend='uia').windows() if x.window_text().startswith('mio の設定')), None)
        if w:
            names = [c.window_text() for c in w.descendants(control_type='CheckBox')]
            pages = names[names.index('入力'):] if '入力' in names else []
            say('pages', pages)
            for i, n in enumerate(pages):
                for c in w.descendants(control_type='CheckBox'):
                    if c.window_text() == n:
                        c.click_input(); break
                time.sleep(0.8)
                shot(f'{theme}-{i}', window_box(w))
                right = w.rectangle().right
                out = [e.element_info.automation_id.split('.')[-1] for e in w.descendants(control_type='Group')
                       if e.rectangle().right > right and e.is_visible()]
                check(not out, f'{theme} {n}: nothing reaches out of the window {out[:4]}')
        run('taskkill', '/f', '/im', 'mozc_tool.exe')
        for mode in ('welcome', 'monthly_recap', 'typing_history', 'about_dialog'):
            subprocess.Popen([str(DIR / 'mozc_tool.exe'), f'--mode={mode}'])
            time.sleep(5)
            shot(f'{theme}-{mode}')
            run('taskkill', '/f', '/im', 'mozc_tool.exe')

    say('--- 4. the new version asks by number, also after a rename')
    exe = (DIR / 'mozc_tool.exe').read_bytes()
    by_number = b'/repositories/1506671497/releases/latest' in exe
    check(by_number, 'this build asks by number')
    if by_number:
        q = '/repositories/1506671497/releases/latest'
        for label, answer, want in (
                ('same name', release('riririyo/mio-ime', tag, NEW, 'mio.msi'), '新しい版があります'),
                ('renamed', release('renamed-user/mio-ime', tag, NEW, 'mio.msi'), '新しい版があります'),
                ('renamed, no checksum', release('renamed-user/mio-ime', tag, NEW, 'mio.msi', False), 'いつもの場所では'),
                ('nothing newer', release('riririyo/mio-ime', 'build-20200101-0000-abc1234', NEW, 'mio.msi'), '最新です')):
            releases.clear(); releases[q] = answer
            open_check()
            hit, w = wait_text(['いつもの場所では', '新しい版があります', '確認できませんでした', '最新です'], 90)
            check(hit == want, f'{label}: {hit}')
            if label == 'renamed' and hit == want:
                press(w, 'ダウンロードして入れる')
                hit, w = wait_text(['インストールを始める', 'できませんでした'], 180)
                check(hit == 'インストールを始める', f'renamed: downloaded and checked (got {hit})')
                if w: shot('new-ready-renamed', window_box(w))
            close_check()
        say('asked:', asked)
    say('--- 5. the real GitHub')
    lines = [l for l in HOSTS.read_text().splitlines() if 'github.com' not in l]
    HOSTS.write_text('\n'.join(lines) + '\n')
    run('ipconfig', '/flushdns')
    time.sleep(3)
    asked.clear()
    open_check()
    hit, w = wait_text(['いつもの場所では', '新しい版があります', '確認できませんでした', '最新です'], 90)
    check(hit == '最新です' and not asked, f'mio asks the real GitHub: {hit}')
    if w: shot('real-github', window_box(w))
    close_check()


try:
    main()
except Exception:
    import traceback
    traceback.print_exc()
    failures.append('the check stopped')
finally:
    lines = [l for l in HOSTS.read_text().splitlines() if 'github.com' not in l]
    HOSTS.write_text('\n'.join(lines) + '\n')
print('RESULT', 'all ok' if not failures else failures, flush=True)
os._exit(1 if failures else 0)

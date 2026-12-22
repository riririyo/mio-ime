"""Updates an installed mio from the real GitHub after the account was renamed."""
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
    check(r.returncode in (0, 3010), f'the mio before the release installed (exit {r.returncode})')
    first = products()
    say(first); say(versions())
    PROFILE.mkdir(parents=True, exist_ok=True)
    for exe in ('mozc_server.exe', 'mozc_renderer.exe'):
        subprocess.Popen([str(DIR / exe)])
    time.sleep(12)
    run('taskkill', '/f', '/im', 'mozc_server.exe'); run('taskkill', '/f', '/im', 'mozc_renderer.exe')
    for n in ('my_info.tsv', 'continuation_personal.tsv', 'pinned_candidates.tsv',
              'copy_shelf_pins.txt', 'typing_history.dat', 'monthly_recap.dat',
              'welcome_shown.txt'):
        if not (PROFILE / n).exists():
            (PROFILE / n).write_bytes(f'test {n}\n'.encode())
    before = files()

    say('--- the real GitHub, after the account got its new name')
    open_check()
    hit, w = wait_text(['新しい版があります', 'ではありませんでした', '確認できませんでした', '最新です'], 90)
    check(hit == '新しい版があります', f'mio finds the release (got {hit})')
    if w: shot('renamed-found', window_box(w))
    if not (w and press(w, 'ダウンロードして入れる')): return
    hit, w = wait_text(['インストールを始める', 'できませんでした'], 180)
    check(hit == 'インストールを始める', f'downloaded and checked (got {hit})')
    if not (w and press(w, 'インストールを始める')): return
    hit, w = wait_text(['更新が終わりました', 'もう一度試す', 'インストールしませんでした'], 600)
    if w: shot('renamed-installed', window_box(w))
    p = products()
    say(p); say(versions())
    check(len(p) == 1 and p[0][0] == 'mio' and p != first, f'one product, a newer mio: {first} -> {p}')
    after = files()
    changed = [n for n in before if after.get(n) != before[n]
               and (n.endswith(('.tsv', '.dat', '.txt')) or n == 'config1.db')]
    check(not changed, f'settings and learned data are byte for byte the same {changed}')
    close_check()

    open_check()
    hit, w = wait_text(['いつもの場所では', '新しい版があります', '確認できませんでした', '最新です'], 90)
    check(hit == '最新です', f'the new mio asks the real GitHub: {hit}')
    if w: shot('renamed-latest', window_box(w))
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

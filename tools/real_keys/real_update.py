"""Updates the mio before (WORKDIR/old.msi) with its own update window from the
real GitHub release, then asks again. real.py w installed types afterwards."""
import base64, ctypes, datetime, hashlib, io, os, pathlib
import subprocess, sys, time, winreg

from PIL import ImageGrab
from pywinauto import Desktop

W = pathlib.Path(sys.argv[1]).resolve()
OLD = W / 'old.msi'
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')
PROFILE = pathlib.Path(os.environ['USERPROFILE']) / 'AppData/LocalLow/Mozc'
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
    # typed with the release before, so that there is something really learned
    say('--- typing with the release before')
    subprocess.run([sys.executable, '-u', str(pathlib.Path(__file__).with_name('real.py')), str(W), os.environ.get('TYPING', 'installed-slip')], timeout=900)
    run('taskkill', '/f', '/im', 'notepad.exe')
    run('taskkill', '/f', '/im', 'mozc_server.exe'); run('taskkill', '/f', '/im', 'mozc_renderer.exe')
    time.sleep(3)
    for n in ('my_info.tsv', 'continuation_personal.tsv', 'pinned_candidates.tsv',
              'copy_shelf_pins.txt', 'typing_history.dat', 'monthly_recap.dat',
              'welcome_shown.txt'):
        if not (PROFILE / n).exists():
            (PROFILE / n).write_bytes(f'test {n}\n'.encode())
    before = files()
    for n in sorted(before):
        say('before', n, (PROFILE / n).stat().st_size, before[n][:16])

    say('--- the real GitHub release')
    open_check()
    hit, w = wait_text(['新しい版があります', 'ではありませんでした', '確認できませんでした', '最新の版です'], 90)
    check(hit == '新しい版があります', f'mio finds the release (got {hit})')
    if w: shot('update-found', window_box(w))
    if not (w and press(w, 'ダウンロードして更新')):
        failures.append('no button to download'); return
    hit, w = wait_text(['インストールを始める', 'できませんでした'], 180)
    check(hit == 'インストールを始める', f'downloaded and checked (got {hit})')
    if not (w and press(w, 'インストールを始める')):
        failures.append('no button to install'); return
    hit, w = wait_text(['更新が終わりました', 'もう一度試す', 'インストールしませんでした'], 600)
    if w: shot('update-installed', window_box(w))
    p = products()
    say(p); say(versions())
    check(len(p) == 1 and p[0][0] == 'mio' and p != first, f'one product, a newer mio: {first} -> {p}')
    after = files()
    for n in sorted(before):
        say('after ', n, after.get(n, 'gone')[:16], 'same' if after.get(n) == before[n] else 'CHANGED')
    changed = [n for n in before if after.get(n) != before[n]
               and (n.endswith(('.tsv', '.dat', '.txt')) or n == 'config1.db')]
    check(not changed, f'settings and learned data are byte for byte the same {changed}')
    close_check()

    open_check()
    hit, w = wait_text(['いつもの場所では', '新しい版があります', '確認できませんでした', '最新の版です'], 90)
    check(hit == '最新の版です', f'the new mio asks the real GitHub: {hit}')
    if w: shot('update-latest', window_box(w))
    close_check()


try:
    main()
except Exception:
    import traceback
    traceback.print_exc()
    failures.append('the check stopped')
print('RESULT', 'all ok' if not failures else failures, flush=True)
os._exit(1 if failures else 0)

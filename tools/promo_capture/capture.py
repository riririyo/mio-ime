"""Probe: can the real mio be typed into and recorded on a test machine?"""
import os, pathlib, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winput import *  # noqa
import ctypes
from ctypes import wintypes

W = pathlib.Path(sys.argv[1]).resolve()
DIR = pathlib.Path(r'C:\Program Files (x86)\sakiyomi')


def run(*a, timeout=600):
    return subprocess.run(a, capture_output=True, timeout=timeout)


def main():
    say('screen before', screen_size())
    set_resolution(1920, 1080)
    time.sleep(2)
    say('screen after', screen_size())
    fonts = sorted(p.name for p in pathlib.Path(r'C:\Windows\Fonts').iterdir()
                   if any(k in p.name.lower() for k in ('yu', 'meiryo', 'msgothic', 'noto', 'bizud', 'msmincho')))
    say('fonts', fonts)
    r = run('msiexec', '/i', str(W / 'mio.msi'), '/qn', '/norestart')
    say('install exit', r.returncode)
    if not DIR.exists():
        for p in pathlib.Path(r'C:\Program Files (x86)').iterdir():
            say('pf86', p.name)
    t = tips()
    say('tips', t)
    mine = [x for x in t if 'mio' in x[2].lower() or 'sakiyomi' in x[2].lower() or 'mozc' in x[2].lower()]
    if mine:
        install_tip(mine[0][0], mine[0][1])
    tip = '0411:{10A67BC8-22FA-4A59-90DC-2546652C56BF}{186F700C-71CF-43FE-A00E-AACB1D9E6D3D}'
    out = run('powershell', '-NoProfile', '-Command',
              "$l = New-WinUserLanguageList ja-JP; $l[0].InputMethodTips.Clear(); "
              f"$l[0].InputMethodTips.Add('{tip}'); "
              "$l[0].InputMethodTips.Add('0411:{03B5835F-F03C-411B-9CE2-AA23E1171E36}{A76C93D9-5523-4E90-AAFA-4DB112F9AC76}'); "
              "$l.Add('en-US'); Set-WinUserLanguageList $l -Force; "
              f"Set-WinDefaultInputMethodOverride -InputTip '{tip}'; "
              "Get-WinUserLanguageList | Format-List | Out-String")
    say('languages', out.returncode, out.stdout.decode('mbcs', 'replace')[-1500:], out.stderr.decode('mbcs', 'replace')[-500:])
    shot('after-install')
    subprocess.Popen(['notepad.exe'])
    w = find(lambda w: w[2] == 'Notepad' or 'Notepad' in w[1], 20)
    say('notepad', w)
    if not w:
        say('windows', [x[1:3] for x in windows()])
        shot('no-notepad')
        return
    h = w[0]
    place(h, 160, 120, 1600, 820)
    focus(h)
    edit = child_edit(h) or h
    for _ in range(4):
        combo('ctrl', 'plus')
        time.sleep(0.1)
    say('layout', keyboard_layout(h))
    hkl = user32.LoadKeyboardLayoutW('00000411', 1)
    say('hkl', hex(hkl & 0xFFFFFFFF))
    user32.PostMessageW(h, 0x0050, 0, hkl)
    time.sleep(1.0)
    say('layout after request', keyboard_layout(h))
    if keyboard_layout(h) == '0x4090409':
        combo('win', 'space')
        time.sleep(1.0)
        say('layout after win+space', keyboard_layout(h))
    r = wintypes.RECT(); user32.GetWindowRect(edit, ctypes.byref(r))
    click(r.left + 300, r.top + 200)
    time.sleep(0.5)
    say('ime open before', ime_status(edit))
    say('ime open set', ime_open(edit, True))
    if not ime_status(edit):
        tap('kanji')
        time.sleep(0.5)
        say('after kanji key', ime_status(edit))
    shot('ready')
    rec = Recorder(W / 'probe.mp4')
    log = []
    type_keys('kyouhaame', 0.25, log)
    time.sleep(1.5)
    shot('typed-kyouhaame')
    tap('enter')
    time.sleep(0.8)
    type_keys('saiyop', 0.25, log)
    time.sleep(1.2)
    shot('typed-saiyop')
    tap('space')
    time.sleep(1.0)
    shot('after-space')
    tap('space')
    time.sleep(1.0)
    shot('after-space2')
    tap('enter')
    time.sleep(0.8)
    type_keys('opusyonwominaosita.', 0.2, log)
    tap('enter')
    time.sleep(0.6)
    type_keys('kinou', 0.25, log)
    time.sleep(1.2)
    shot('kinou')
    tap('space')
    time.sleep(1.0)
    shot('kinou-space')
    rec.stop()
    data = (W / 'probe.mp4').read_bytes() if (W / 'probe.mp4').exists() else b''
    say('video bytes', len(data))
    if data:
        dump('probe.mp4', data, 'VID')
    say('processes', run('tasklist').stdout.decode('mbcs', 'replace').count('mozc'))


if __name__ == '__main__':
    main()

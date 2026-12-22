"""Probe: can the test screen run at 200% so mio's windows are drawn large and sharp?"""
import os, pathlib, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capture as C
from capture import *  # noqa
from winput import *  # noqa

HERE = pathlib.Path(__file__).resolve().parent


def main():
    set_resolution(1920, 1080)
    say('scale before', get_scale(), screen_size())
    k = winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Notepad')
    C.notepad_style()
    winreg.SetValueEx(k, 'iPointSize', 0, winreg.REG_DWORD, 200)
    C.install()
    C.languages()
    C.clean_desktop()
    import imageio_ffmpeg
    dpi_aware_exe(imageio_ffmpeg.get_ffmpeg_exe())
    say('scale after set', set_scale(200), screen_size())
    time.sleep(3)
    shot('p-desktop', full=True)
    C.scene_warm()
    hw, edit, wr, er = C.notepad(150, 120, 1500, 760)
    say('notepad rect', wr, er)
    tap('enter')
    c = C.Clip('p-type')
    time.sleep(0.6)
    c.keys('kyouhaame')
    time.sleep(1.4)
    shot('p-kyouhaame', full=True)
    c.key('enter', 0.6)
    c.keys('saiyop')
    time.sleep(1.4)
    shot('p-saiyop', full=True)
    c.key('space', 1.4)
    shot('p-saiyop-space', full=True)
    c.key('enter', 0.6)
    c.done(window=wr, edit=er)
    # typing speed, live conversion, commit with Enter
    lines = (HERE / 'corpus.txt').read_text().split()
    t0 = time.monotonic()
    for i, line in enumerate(lines):
        type_keys(line, 0.015)
        time.sleep(0.25)
        if i % 2:
            tap('space'); time.sleep(0.35)
        tap('enter'); time.sleep(0.15)
        tap('enter'); time.sleep(0.1)
    say('typed', len(lines), 'lines in', round(time.monotonic() - t0, 1), 's')
    shot('p-memo', full=True)
    # a second round: prefixes, to see the gray text after Space
    for line in lines[:8]:
        type_keys(line[:max(6, len(line) // 2)], 0.02)
        time.sleep(0.3)
        tap('space'); time.sleep(0.5)
        shot('p-gray-' + line[:8], full=True)
        tap('enter'); time.sleep(0.2)
        tap('enter'); time.sleep(0.1)
    C.close(hw)
    time.sleep(2)
    C.scene_windows()
    before = {x_[0] for x_ in windows()}
    subprocess.Popen([str(C.DIR / 'mozc_tool.exe'), '--mode=typing_history'])
    w = find(lambda w_: w_[0] not in before and w_[1], 20)
    time.sleep(3)
    if w:
        shot('p-history', w[3], full=True)
    subprocess.Popen([str(C.DIR / 'mozc_broker.exe'), '--mode=copy_shelf'])
    time.sleep(3)
    hw, edit, wr, er = C.notepad(100, 100, 1100, 500, '見積もりを送ります。\r\n会議は3時からです。')
    for line in range(2):
        a, b = C.line_range(edit, line)
        user32.SendMessageW(edit, 0x00B1, a, b)
        time.sleep(0.5); combo('ctrl', 'c'); time.sleep(1.5)
    shot('p-shelf', full=True)
    say('windows', [(t, cl, r) for _, t, cl, r in windows()][:30])
    C.close(hw)
    for p in sorted(C.W.glob('p-*.mp4')):
        dump(p.name, p.read_bytes(), 'VID')


if __name__ == '__main__':
    main()

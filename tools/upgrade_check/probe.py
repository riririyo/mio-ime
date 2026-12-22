import base64, io, pathlib, subprocess, sys, time
from PIL import ImageGrab
from pywinauto import Desktop
W = pathlib.Path(sys.argv[1]).resolve()
print(subprocess.run(['msiexec', '/i', str(W / 'new.msi'), '/qn', '/norestart']).returncode)
subprocess.Popen([r'C:\Program Files (x86)\sakiyomi\mozc_tool.exe', '--mode=config_dialog'])
time.sleep(10)
w = next(x for x in Desktop(backend='uia').windows() if x.window_text().startswith('mio の設定'))
R = w.rectangle(); print('window', R)
for c in w.descendants(control_type='CheckBox'):
    if c.window_text() == 'Input Appearance':
        c.click_input(); break
time.sleep(1)
def walk(e, n):
    r = e.rectangle()
    if r.width() > 60 and r.left - R.left > 170:
        print('T', '  ' * n + e.element_info.control_type, repr(e.window_text()[:30]), e.element_info.automation_id[-70:], r.left - R.left, r.right - R.left, r.top - R.top, r.bottom - R.top)
    for c in e.children():
        walk(c, n + 1)
walk(w, 0)

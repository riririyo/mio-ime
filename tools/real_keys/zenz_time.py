"""How long the installed Zenz scorer takes for the questions of Space."""
import ctypes, statistics, struct, time
from ctypes import wintypes
k = ctypes.WinDLL('kernel32', use_last_error=True)
k.CreateFileW.restype = wintypes.HANDLE
PIPE = None
GEN = 0x90000000


def ask(prompt, timeout=3000):
    global GEN
    GEN += 1
    t = time.perf_counter()
    for _ in range(40):
        h = k.CreateFileW(PIPE, 0xC0000000, 0, None, 3, 0, None)
        if h not in (None, wintypes.HANDLE(-1).value):
            break
        time.sleep(0.05)
    else:
        return None, 'no pipe %d' % ctypes.get_last_error()
    body = prompt.encode()
    data = struct.pack('<IHHIIII', 0x315A4E5A, 1, 1, GEN & 0xffffffff, timeout, 256, len(body)) + body
    n = wintypes.DWORD()
    k.WriteFile(wintypes.HANDLE(h), data, len(data), ctypes.byref(n), None)
    out = b''
    buf = ctypes.create_string_buffer(65536)
    while k.ReadFile(wintypes.HANDLE(h), buf, 65536, ctypes.byref(n), None) and n.value:
        out += buf.raw[:n.value]
        if len(out) >= 28:
            _, _, _, _, st, lat, vs, ds = struct.unpack('<IHHIIIII', out[:28])
            if len(out) >= 28 + vs + ds:
                break
    k.CloseHandle(wintypes.HANDLE(h))
    ms = (time.perf_counter() - t) * 1000
    if len(out) < 28:
        return ms, 'short answer'
    return ms, (st, lat, out[28:28 + vs].decode(errors='replace')[:60].replace('\n', ' / '), out[28 + vs:28 + vs + ds].decode(errors='replace')[:60])


def score(*items):
    return '\uee0f' + '\n'.join(a + '\t' + b for a, b in items)


ROWS = [score(('イ', 'ランナバア'), ('イ', 'ロンナバア')),
        score(('', 'ウチサユイ'), ('ウチ', 'ヤスイ')),
        score(('ミチガコオ', 'ッテイテアブ'), ('ミチガコオ', 'ッテイッテア')),
        score(('キョウハイ', 'イテンキデ'), ('キョウハイ', 'ウテンキデ'), ('キョウハ', 'アイテンキ')),
        score(('ニ', 'ダンガタカ'), ('ネ', 'ダンガタカ'))]
LIVE = ['\uee00%s\uee01' % s for s in ('アシタノカイギハナンジカラデスカ', 'シリョウヲオクッテクダサイ', 'デンシャガオクレテイマス')]


def main(say, pipe):
    global PIPE
    PIPE = pipe
    def series(name, before):
        got = []
        for i in range(15):
            before(i)
            ms, what = ask(ROWS[i % len(ROWS)])
            got.append(ms or 9999)
            if i < 6 or not isinstance(what, tuple) or what[0]:
                say('ZENZ', name, i, round(ms or -1), what)
        got.sort()
        say('ZENZ', name, 'median', round(statistics.median(got)), 'max', round(got[-1]), 'over 220:', sum(g > 220 for g in got), 'of', len(got))
    series('again', lambda i: time.sleep(0.3))
    series('after-live', lambda i: (ask(LIVE[i % 3]), time.sleep(0.5)))
    series('after-idle', lambda i: time.sleep(4))
    for i, p in enumerate(LIVE * 3):
        ms, what = ask(p)
        say('ZENZ live', i, round(ms or -1), what)

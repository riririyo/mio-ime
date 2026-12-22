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
    import threading
    CTX = '明日の会議は何時からですか資料を送ってください電車が遅れています昨日の夜はよく眠れた新しい靴を買った部屋を掃除しないといけない'
    TOPIC = '会議 資料 電車 天気 予定 写真 財布 授業 課題 音楽 運動 薬'
    LONG = ['\uee00%s\uee02%s%s\uee01' % (s, t, CTX[-48:]) for s in
            ('ミモチモネエネ', 'イランナバアイデ', 'ネダンガタカスギル') for t in ('', TOPIC + '。')]
    for i, p in enumerate(LONG * 3):
        ms, what = ask(p)
        say('ZENZ long', i, round(ms or -1), what)
    for gap in (0.0, 0.05, 0.12):
        for i in range(10):
            t = threading.Thread(target=ask, args=(LONG[i % len(LONG)],))
            t.start(); time.sleep(gap)
            t0 = time.perf_counter()
            h = k.CreateFileW(PIPE, 0xC0000000, 0, None, 3, 0, None)
            busy = h in (None, wintypes.HANDLE(-1).value)
            if not busy: k.CloseHandle(wintypes.HANDLE(h))
            while busy:
                h = k.CreateFileW(PIPE, 0xC0000000, 0, None, 3, 0, None)
                if h not in (None, wintypes.HANDLE(-1).value):
                    k.CloseHandle(wintypes.HANDLE(h)); break
                time.sleep(0.005)
            say('ZENZ busy', gap, i, 'busy' if busy else 'free', round((time.perf_counter() - t0) * 1000))
            t.join(); time.sleep(0.2)

"""Kana to romaji keys, romaji to kana, and slips of the finger."""
KANA = {}
def _table():
    for c, k in {'': 'あいうえお', 'k': 'かきくけこ', 's': 'さしすせそ', 't': 'たちつてと', 'n': 'なにぬねの',
            'h': 'はひふへほ', 'm': 'まみむめも', 'r': 'らりるれろ', 'g': 'がぎぐげご', 'z': 'ざじずぜぞ',
            'd': 'だぢづでど', 'b': 'ばびぶべぼ', 'p': 'ぱぴぷぺぽ', 'x': 'ぁぃぅぇぉ'}.items():
        for v, ch in zip('aiueo', k): KANA[ch] = c + v
    KANA.update({'や': 'ya', 'ゆ': 'yu', 'よ': 'yo', 'わ': 'wa', 'を': 'wo', 'ん': 'nn', 'ー': '-', 'ゔ': 'vu',
                 'ゃ': 'xya', 'ゅ': 'xyu', 'ょ': 'xyo', '、': ',', '。': '.', '・': '/', 'ゎ': 'xwa', 'ヶ': 'xke'})
    for ch, c in zip('きしちにひみりぎじびぴぢ', ['ky', 'sy', 'ty', 'ny', 'hy', 'my', 'ry', 'gy', 'zy', 'by', 'py', 'dy']):
        for y, v in zip('ゃゅょぇ', 'auoe'): KANA[ch + y] = c + v
    KANA.update({'ふぁ': 'fa', 'ふぃ': 'fi', 'ふぇ': 'fe', 'ふぉ': 'fo', 'てぃ': 'thi', 'でぃ': 'dhi', 'うぃ': 'wi',
                 'うぇ': 'we', 'ゔぁ': 'va', 'ゔぃ': 'vi', 'ゔぇ': 've', 'ゔぉ': 'vo', 'つぁ': 'tsa', 'でゅ': 'dhu'})
_table()
BACK = {v: k for k, v in KANA.items()}
def hira(s): return ''.join(chr(ord(c) - 0x60) if 'ァ' <= c <= 'ヴ' else c for c in s)
def romaji(kana):
    kana = hira(kana); out, i, dbl = '', 0, False
    while i < len(kana):
        if kana[i] == 'っ':
            if i + 1 < len(kana) and kana[i + 1] in KANA and KANA[kana[i + 1]][0] not in 'aiueonx-,.': dbl = True
            else: out += 'xtu'
            i += 1; continue
        n = 2 if kana[i:i + 2] in KANA and len(kana[i:i + 2]) == 2 else 1
        r = KANA.get(kana[i:i + n], kana[i:i + n])
        out += (r[0] if dbl else '') + r; dbl = False; i += n
    return out
def kana(r):
    out, i = '', 0
    while i < len(r):
        if r[i] == 'n' and r[i + 1:i + 2] == 'n': out += 'ん'; i += 2; continue
        for n in (3, 2, 1):
            if r[i:i + n] in BACK and len(r[i:i + n]) == n: out += BACK[r[i:i + n]]; i += n; break
        else:
            if r[i] == 'n' and i + 1 < len(r) and r[i + 1] not in 'aiueoy': out += 'ん'
            elif r[i:i + 1] == r[i + 1:i + 2] and r[i] not in 'aiueo': out += 'っ'
            else: out += r[i]
            i += 1
    return out
ROWS = ['qwertyuiop-', 'asdfghjkl', 'zxcvbnm']
def neighbours(c):
    for y, row in enumerate(ROWS):
        if c in row:
            x = row.index(c); o = [row[k] for k in (x - 1, x + 1) if 0 <= k < len(row)]
            if y: o += [ROWS[y - 1][k] for k in (x, x + 1) if k < len(ROWS[y - 1])]
            if y < 2: o += [ROWS[y + 1][k] for k in (x - 1, x) if 0 <= k < len(ROWS[y + 1])]
            return [q for q in o if q.isalpha()]
    return []
def slip(r, kind, rng):
    for _ in range(500):
        i = rng.randrange(len(r))
        if kind == 'near' and neighbours(r[i]): t = r[:i] + rng.choice(neighbours(r[i])) + r[i + 1:]
        elif kind == 'swap' and i + 1 < len(r): t = r[:i] + r[i + 1] + r[i] + r[i + 2:]
        elif kind == 'missing': t = r[:i] + r[i + 1:]
        elif kind == 'extra':   # the same key twice, or the key beside it as well
            x = r[i] if rng.random() < .5 else rng.choice(neighbours(r[i]) or [r[i]])
            t = r[:i] + r[i] + x + r[i + 1:]
        else: continue
        if t != r and kana(t) != kana(r): return t
    raise ValueError(r)

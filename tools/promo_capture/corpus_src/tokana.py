import random, sys
B = {}
rows = {'': 'aiueo', 'k': 'かきくけこ', 's': 'さしすせそ', 't': 'たちつてと', 'n': 'なにぬねの', 'h': 'はひふへほ',
        'm': 'まみむめも', 'y': 'や ゆ よ', 'r': 'らりるれろ', 'w': 'わ   を', 'g': 'がぎぐげご', 'z': 'ざじずぜぞ',
        'd': 'だぢづでど', 'b': 'ばびぶべぼ', 'p': 'ぱぴぷぺぽ'}
for c, ks in rows.items():
    if c == '':
        for k, v in zip('あいうえお', 'aiueo'): B[k] = v
        continue
    for k, v in zip(ks, 'aiueo'):
        if k != ' ': B[k] = c + v
B['を'] = 'wo'
for a, b in {'ぁ': 'xa', 'ぃ': 'xi', 'ぅ': 'xu', 'ぇ': 'xe', 'ぉ': 'xo', 'ー': '-', '、': ',', '。': '.', '！': '!', '？': '?'}.items():
    B[a] = b
Y = {'ゃ': 'ya', 'ゅ': 'yu', 'ょ': 'yo'}
I = {'き': 'k', 'し': 's', 'ち': 't', 'に': 'n', 'ひ': 'h', 'み': 'm', 'り': 'r', 'ぎ': 'g', 'じ': 'z', 'び': 'b', 'ぴ': 'p'}
F = {'ふぁ': 'fa', 'ふぃ': 'fi', 'ふぇ': 'fe', 'ふぉ': 'fo', 'てぃ': 'thi', 'でぃ': 'dhi', 'うぃ': 'wi', 'うぇ': 'we'}


def roma(s):
    out = []
    i = 0
    while i < len(s):
        ch = s[i]
        two = s[i:i + 2]
        if two in F:
            out.append(F[two]); i += 2; continue
        if ch in I and i + 1 < len(s) and s[i + 1] in Y:
            out.append(I[ch] + Y[s[i + 1]]); i += 2; continue
        if ch == 'ん':
            out.append('nn'); i += 1; continue
        if ch == 'っ':
            nxt = roma(s[i + 1:i + 3])[:1] if i + 1 < len(s) else 'x'
            out.append(nxt if nxt and nxt not in 'aiueon,.!?-' else 'xtu'); i += 1; continue
        if ch not in B:
            raise ValueError(f'{ch!r} in {s}')
        out.append(B[ch]); i += 1
    return ''.join(out)


if __name__ == '__main__':
    sents = [l.strip() for l in open('kana.txt') if l.strip()]
    phr = [l.strip() for l in open('phrases.txt') if l.strip()]
    rnd = random.Random(24)
    lines = []
    for n in range(6000):
        s = rnd.choice(sents)
        r = rnd.random()
        if r < 0.22:
            line = [rnd.choice(phr), s]
        elif r < 0.40:
            line = [s, rnd.choice(phr)]
        elif r < 0.50:
            line = [rnd.choice(phr)]
        else:
            line = [s]
        lines.append(' '.join(roma(x) for x in line))
    open(sys.argv[1], 'w').write('\n'.join(lines) + '\n')
    print(lines[:6])

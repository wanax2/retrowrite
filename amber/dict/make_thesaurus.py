import sys, zlib, struct, re
src, dst = sys.argv[1], sys.argv[2]
lines = open(src, encoding='utf-8').read().split('\n')
out = []
i = 1
n = 0
while i < len(lines):
    head = lines[i]; i += 1
    if not head: continue
    word, cnt = head.rsplit('|', 1)
    cnt = int(cnt)
    meanings = []
    for k in range(cnt):
        parts = lines[i + k].split('|')
        pos = parts[0].strip('()')
        syns = []
        for s in parts[1:]:
            s = s.strip()
            if not s: continue
            if s.endswith('(antonym)'): s = '~' + s[:-len('(antonym)')].strip()
            else: s = re.sub(r'\s*\((generic|similar|related) term\)$', '', s)
            if s not in syns: syns.append(s)
        meanings.append(pos + '|' + '|'.join(syns))
    i += cnt
    out.append(word + '\t' + '\t'.join(meanings))
    n += 1
data = ('\n'.join(out) + '\n').encode('utf-8')
open(dst, 'wb').write(struct.pack('>I', len(data)) + zlib.compress(data, 9))
print(n, 'entries', len(data), 'bytes ->', len(zlib.compress(data, 9)))

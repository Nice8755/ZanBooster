# รหัสย่อของรหัสเครื่องสำหรับ themes/themes.json → beta.got (เครื่องที่ได้พรีเมียมเบต้าแล้ว จะไม่เห็นแถบชวนรับเบต้าอีก)
# ใช้: python tools/beta-id.py ZB-XXXXX-XXXXX [ZB-...]  → พิมพ์รหัสย่อ (ถอดกลับเป็นรหัสเครื่องไม่ได้) · --add = ใส่ลง themes.json ให้เลย
# ต้องตรงกับ betaId() ใน recovered/ui.html
import json, os, sys

M = 0xFFFFFFFF


def imul(a, b):
    return (a * b) & M


def beta_id(m):
    h1, h2 = 0xdeadbeef, 0x41c6ce57
    for ch in 'zanbeta:' + m.strip().upper():
        c = ord(ch)
        h1 = imul(h1 ^ c, 2654435761)
        h2 = imul(h2 ^ c, 1597334677)
    h1 = imul(h1 ^ (h1 >> 16), 2246822507) ^ imul(h2 ^ (h2 >> 13), 3266489909)
    h2 = imul(h2 ^ (h2 >> 16), 2246822507) ^ imul(h1 ^ (h1 >> 13), 3266489909)
    return '%08x%08x' % (h2 & M, h1 & M)


if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if a != '--add']
    ids = [beta_id(a) for a in args]
    for a, i in zip(args, ids):
        print(a, '->', i)
    if '--add' in sys.argv:
        f = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'themes', 'themes.json')
        d = json.load(open(f, encoding='utf-8'))
        got = d.setdefault('beta', {}).setdefault('got', [])
        got += [i for i in ids if i not in got]
        open(f, 'w', encoding='utf-8').write(json.dumps(d, ensure_ascii=False, indent=2) + '\n')
        print('themes.json beta.got =', len(got))

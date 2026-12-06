# แปลง Zan_Tex.ini (ที่เจ้าของจดในเกม) เป็นรายชื่อในตัว addon/zan_roads.hpp (ZAN_ROADS)
# ใช้: python tools/zan-tex-to-hpp.py "D:\FiveM\FiveM.app\plugins\Zan_Tex.ini" [ไฟล์อื่นอีกได้ ...]
#   - รวมกับรายชื่อเดิมใน zan_roads.hpp (รหัสซ้ำ = ใช้ค่าจากไฟล์ ini ล่าสุด)
#   - ชื่อชนิดอ่านจาก KINDS ใน addon/zan.cpp (Road=1, Sidewalk=2, ... None=0 = ไม่ใช่ / กันตัวหาเองจับผิด)
#   - เสร็จแล้ว build ตัวเสริมใหม่ตามปกติ (รายชื่อฝังในตัวเสริม ลูกค้าไม่ต้องจดเอง)
import re, sys

ROOT = __file__.replace('\\', '/').rsplit('/tools/', 1)[0]
CPP = ROOT + '/addon/zan.cpp'
HPP = ROOT + '/addon/zan_roads.hpp'


def kinds():
    s = open(CPP, encoding='utf-8').read()
    m = re.search(r'const char \*const KINDS\[\] = \{([^}]*)\}', s)
    names = re.findall(r'"([^"]*)"', m.group(1))
    return {n.replace(' ', ''): i for i, n in enumerate(names) if i > 0}


def old_list():
    out = {}
    try:
        for h, k in re.findall(r'\{\s*0x([0-9A-Fa-f]+)ull,\s*(\d+)\s*\}', open(HPP, encoding='utf-8').read()):
            out[int(h, 16)] = int(k)
    except FileNotFoundError:
        pass
    return out


def main(files):
    if not files:
        print(__doc__ or 'ใส่ที่อยู่ไฟล์ Zan_Tex.ini'); return 1
    K = kinds()
    lst = old_list()
    add = bad = 0
    for f in files:
        for line in open(f, encoding='utf-8', errors='replace'):
            m = re.match(r'\s*([0-9A-Fa-f]{16})=(\S+)', line)
            if not m:
                continue
            name = m.group(2)
            if 'auto-no' in line:  # 4.20.75 "ไม่ใช่" ที่ตัวเสริมจดเองเคยผิด ไม่เอาเข้ารายชื่อ
                continue
            k = 0 if name == 'None' else K.get(name)
            if k is None:
                bad += 1; print('ข้าม (ไม่รู้จักชนิด):', line.strip()); continue
            lst[int(m.group(1), 16)] = k
            add += 1
    cnt = {}
    for k in lst.values():
        cnt[k] = cnt.get(k, 0) + 1
    names = {v: n for n, v in K.items()}
    names[0] = 'None'
    rows = ''.join(f'\t{{ 0x{h:016X}ull, {k} }}, // {names.get(k, k)}\n' for h, k in sorted(lst.items(), key=lambda x: (x[1], x[0])))
    head = open(HPP, encoding='utf-8').read().split('static const zan_builtin ZAN_ROADS[] = {')[0]
    open(HPP, 'w', encoding='utf-8', newline='\n').write(head + 'static const zan_builtin ZAN_ROADS[] = {\n' + rows + '\t{ 0ull, -1 }, // ตัวปิดท้าย (ไม่ใช้)\n};\n')
    print(f'อ่าน {add} รายการ · ข้าม {bad} · รายชื่อทั้งหมด {len(lst)} รูป')
    for k in sorted(cnt):
        print(f'  {names.get(k, k)}: {cnt[k]}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

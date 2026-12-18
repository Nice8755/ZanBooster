# Zan add-on: test every kind and every style with real ReShade (run after run.ps1, which downloads ReShade)
import os, re, sys, json, shutil, subprocess, base64, io
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
work = os.path.join(os.environ.get('RUNNER_TEMP', '.'), 'zan-all')
os.makedirs(work, exist_ok=True)
rs = os.path.join(os.environ.get('RUNNER_TEMP', '.'), 'zan-e2e', 'ReShade64.dll')
src = open(os.path.join(root, 'addon', 'zan.cpp'), encoding='utf-8').read()
tables = {}
for m in re.finditer(r'const style_set (\w+)\[\] = \{(.*?)\n\};', src, re.S):
    rows = [l for l in m.group(2).split('\n') if l.strip().startswith('{ "')]
    tables[m.group(1)] = (len(rows), [i for i, l in enumerate(rows) if re.search(r',\s*true\s*\}', l)])
ksty = re.findall(r'ks\((\w+)\)', re.search(r'const kind_styles KSTY\[\] = \{(.*?)\};', src).group(1))
kinds = json.loads('[' + re.search(r'const char \*const KINDS_TH\[\] = \{(.*?)\};', src).group(1) + ']')
N = len(ksty)
cnt = [tables[t][0] for t in ksty]
cust = [tables[t][1][0] if tables[t][1] else -1 for t in ksty]
print('kinds', N, 'styles', cnt)

def cfg(d):
    return '\r\n'.join(f'{k}={v}' for k, v in d.items())
cases = [('base', {'World': 0})]
for s in range(1, max(cnt)):
    d = {'World': 1}
    for k in range(1, N):
        d[f'Style{k}'] = s if s < cnt[k] else (s - 1) % (cnt[k] - 1) + 1
    cases.append((f'style{s}', d))
cases.append(('hd', {'World': 1, 'HD': 1}))
cases.append(('wet', {'World': 1, 'Wet': 1}))
cases.append(('dark0', {'World': 1, 'Style1': 1, 'Style2': 1}))
cases.append(('dark1', {'World': 1, 'Style1': 1, 'Style2': 1, 'RoadDark': 0.6, 'WalkDark': 0.6}))
for name, col in (('custA', '0.90 0.15 0.15'), ('custB', '0.15 0.30 0.95')):
    d = {'World': 1}
    for k in range(1, N):
        if cust[k] >= 0: d[f'Style{k}'] = cust[k]; d[f'Color{k}'] = col
    cases.append((name, d))

res = {}; mig = {}
for name, d in cases:
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\n' + cfg(d) + '\r\n')
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1200'], cwd=dd, capture_output=True, text=True, timeout=240).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    line = next((l for l in out.splitlines() if l.startswith('E2E cells')), '')
    mig[name] = next((l for l in out.splitlines() if l.startswith('E2E migrate')), '')
    res[name] = [tuple(map(float, c.split(','))) for c in line.split()[2:]]
    print('=====', name, 'ok' if len(res[name]) == N else 'NO RESULT ' + out[-300:])
    lg = os.path.join(dd, 'Zan_Log.txt')
    if os.path.exists(lg) and name in ('base', 'style1'): print(open(lg).read())
    try:
        from PIL import Image
        im = Image.open(os.path.join(dd, 'shot.bmp')).resize((384, 256)); b = io.BytesIO(); im.save(b, 'JPEG', quality=85)
        s = base64.b64encode(b.getvalue()).decode()
        for i in range(0, len(s), 3000): print('IMG', name, i, s[i:i + 3000])
    except Exception as e:
        print('no shot', e)

# 4.20.89 mark box: box over cell 5 (top row, last column of a 6x4 grid) -> must find texture 5 and outline only that cell
pick = {}
for name, box, k in (('pick5', '0.86,0.03,0.98,0.17', 5), ('pick14', '0.37,0.43,0.47,0.57', 14)):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\n')
    env = dict(os.environ, ZAN_PICKTEST=box)
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '900', 'nomark'], cwd=dd, capture_output=True, text=True, timeout=240, env=env).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    qh = next((l for l in out.splitlines() if l.startswith('E2E qhash')), '').split()[2:]
    pf = os.path.join(dd, 'Zan_Pick.txt')
    txt = open(pf).read().strip() if os.path.exists(pf) else 'no Zan_Pick.txt'
    print('PICK', name, txt)
    pick[name] = (k, qh, txt)

# 4.21.07 same road texture in two sizes, darkness moved while playing: both must end up equally dark (one used to fall back to the game's own road)
twin = {}
for name, env2 in (('twin', {}), ('twindark', {'ZAN_DARKTEST': '1'}), ('twinfetch', {'ZAN_NOHOLD': '1'}), ('walloff', {'ZAN_WALLDRAW': '1'}), ('wallauto', {'ZAN_WALLDRAW': '1'}), ('wallfetch', {'ZAN_WALLDRAW': '1', 'ZAN_NOHOLD': '1'})):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\nStyle1=14\r\n' + ('Style6=5\r\n' if name in ('wallauto', 'wallfetch') else ''))
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1500'], cwd=dd, capture_output=True, text=True, timeout=240, env=dict(os.environ, **({} if name.startswith('wall') else {'ZAN_TWIN': '1'}), **env2)).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    line = next((l for l in out.splitlines() if l.startswith('E2E cells')), '')
    twin[name] = [tuple(map(float, c.split(','))) for c in line.split()[2:]]
    lg = os.path.join(dd, 'Zan_Log.txt')
    if os.path.exists(lg): print(''.join('LOG ' + l for l in open(lg) if 'pair' in l or 'slots' in l or 'jobs' in l))
    print('TWIN', name, 'small', twin[name][0] if twin[name] else out[-200:], 'full', twin[name][1] if twin[name] else '')

# 4.21.14 patterns saved to disk: same folder twice, the second run is short and must show the Zan pattern straight away
disk = {}
dd = os.path.join(work, 'disk')
shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\nStyle1=14\r\nStyle2=15\r\n')
for run, frames in (('first', '1200'), ('second', '60')):
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), frames], cwd=dd, capture_output=True, text=True, timeout=240).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    line = next((l for l in out.splitlines() if l.startswith('E2E cells')), '')
    lg = os.path.join(dd, 'Zan_Log.txt')
    log = open(lg).read() if os.path.exists(lg) else ''
    dl = next((l for l in log.splitlines() if l.startswith('disk ')), 'no disk line')
    disk[run] = ([tuple(map(float, c.split(','))) for c in line.split()[2:]], dl)
    print('DISK', run, dl, 'files', len([f for f in os.listdir(os.path.join(dd, 'Zan_Cache'))]) if os.path.isdir(os.path.join(dd, 'Zan_Cache')) else 'no Zan_Cache')

def diff(a, b): return max(abs(x - y) for x, y in zip(a[:3], b[:3]))
def moved(a, b): return diff(a, b) > 1 or abs(a[3] - b[3]) > 1.5  # colour or grain (small stars barely move the average)
bad = []
CAR = tuple(k for k in range(1, N) if k not in (1, 2, 3, 4, 6, 8, 9, 22, 24))  # 4.21.10 grass back + pole  # 4.21.04 only road, lines, sidewalk, leaves are left: the rest must stay untouched
print('MIGRATE', mig.get('style1', ''))
if mig.get('style1', '') != f'E2E migrate {N - 1}/{N - 1} old 0': bad.append('old texture codes not moved to the new quality-independent code: ' + mig.get('style1', 'none'))
base = res.get('base')
if not base or len(base) != N: print('E2E FAIL: no baseline'); sys.exit(1)
for k in (1, 2):
    a, b = disk.get('first', ([], ''))[0], disk.get('second', ([], ''))[0]
    if len(a) != N or len(b) != N: bad.append('disk: no result'); break
    if not moved(a[k], base[k]): bad.append(f'disk: {kinds[k]} first run did not change')
    if diff(a[k], b[k]) > 2: bad.append(f'disk: {kinds[k]} second run not the Zan pattern straight away ({a[k]} vs {b[k]})')
if not re.search(r'disk hit=[1-9]', disk.get('second', ([], ''))[1]): bad.append('disk: second run did not read saved patterns: ' + disk.get('second', ([], ''))[1])
table = {}
for name, d in cases[1:]:
    r = res.get(name)
    if not r or len(r) != N: bad.append(f'{name}: no result'); continue
    if moved(r[0], base[0]): bad.append(f'{name}: unmarked texture changed')
    for k in range(1, N):
        if f'Style{k}' in d and d[f'Style{k}'] > 0:
            ok = moved(r[k], base[k])
            if k == 22 and not d.get('Style1') and not d.get('Wet'): continue  # road gloss follows the road
            if k in CAR:  # 4.20.85 car kinds removed: must stay untouched
                if ok: bad.append(f'{name}: {kinds[k]} changed (car kinds are off)')
                continue
            table.setdefault(k, []).append((name, d[f'Style{k}'], ok))
            if not ok: bad.append(f'{name}: {kinds[k]} style {d[f"Style{k}"]} no change')
for k in (1, 2, 3):  # HD = sharper (more grain contrast), average colour stays the same
    print(f'HD {kinds[k]}: grain {base[k][3]:.2f} -> {res["hd"][k][3]:.2f}')
    if res['hd'][k][3] <= base[k][3] + .3: bad.append(f'hd: {kinds[k]} not sharper')
for k in (1, 22):
    if diff(res['wet'][k], base[k]) <= 1: bad.append(f'wet: {kinds[k]} no change')
for k in (1, 2):
    if diff(res['dark1'][k], res['dark0'][k]) <= 1: bad.append(f'dark: {kinds[k]} no change')
for k in range(1, N):
    # 4.20.97 เส้นถนน/ลูกศรล็อกเป็นขาวจั๊ว (สีจากหลอดสีเส้น ไม่ใช่วงล้อ) → ไม่ตรวจสีเลือกเอง
    if k not in CAR and k not in (8, 9, 22) and cust[k] >= 0 and diff(res['custA'][k], res['custB'][k]) <= 1: bad.append(f'custom colour: {kinds[k]} no change')
for k in range(1, N):
    t = table.get(k, [])
    print(f'KIND {k} {kinds[k]}: {sum(1 for x in t if x[2])}/{len(t)} styles changed')
for name, (k, qh, txt) in pick.items():
    m = dict(x.split('=', 1) for x in txt.split()[1:] if '=' in x) if txt.startswith('pick') else {}
    want = qh[k] if len(qh) > k else '?'
    if m.get('phase') != '4' or m.get('hash') != want: bad.append(f'{name}: mark box found {m.get("hash")} want {want} ({txt})'); continue
    cx, cy = (k % 6) * 128, (k // 6) * 128
    x0, y0, x1, y1 = map(int, m['box'].split(','))
    if x0 < cx - 16 or y0 < cy - 16 or x1 > cx + 144 or y1 > cy + 144 or int(m['cells']) < 30: bad.append(f'{name}: outline wrong ({txt})')
    else: print(f'{name}: mark box PASS ({txt})')
for name, t in twin.items():
    if len(t) != N: bad.append(f'{name}: no result'); continue
    if name.startswith('wall'): # walls found from how the game draws them (nothing marked)
        if name == 'walloff' and max(t[0][:3]) < 110: bad.append(f'walloff: wall changed without a style: {t[0][:3]}')
        if name != 'walloff' and max(t[0][:3]) > 60: bad.append(f'{name}: wall not restyled: {t[0][:3]}')
        continue
    if diff(t[0], t[1]) > 4: bad.append(f'{name}: same road in two sizes is not equally dark: {t[0][:3]} vs {t[1][:3]}')
    if max(t[0][:3]) > 45: bad.append(f'{name}: road is not black: {t[0][:3]}')
if len(twin.get('twindark', [])) == N and len(twin.get('twin', [])) == N and max(twin['twindark'][1][:3]) >= max(twin['twin'][1][:3]): bad.append('darkness moved while playing did nothing')
if bad:
    print('E2E FAIL:'); [print('  ' + b) for b in bad]; sys.exit(1)
print('E2E ALL PASS: every kind, every style, HD, wet, darkness and custom colours change; unmarked texture untouched')

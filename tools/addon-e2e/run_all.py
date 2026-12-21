# Zan add-on: test every kind and every style with real ReShade (run after run.ps1, which downloads ReShade)
import os, re, sys, json, shutil, subprocess, base64, io
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
work = os.path.join(os.environ.get('RUNNER_TEMP', '.'), 'zan-all')
os.makedirs(work, exist_ok=True)
rs = os.path.join(os.environ.get('RUNNER_TEMP', '.'), 'zan-e2e', 'ReShade64.dll')
src = open(os.path.join(root, 'addon', 'zan.cpp'), encoding='utf-8').read()
# 4.21.30 the same tests split over machines: ZAN_PART=i/n runs every n-th case and saves the results, ZAN_PART=check joins all parts and runs every check
PART = os.environ.get('ZAN_PART', ''); _no = [0]
def mine(cases):
    if not PART: return list(cases)
    if PART == 'check': return []
    i, n = map(int, PART.split('/')); out = []
    for c in cases:
        if _no[0] % n == i: out.append(c)
        _no[0] += 1
    return out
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
# 4.21.32 every slider: three positions must give three different results, also on the look of the game itself
for nm, st in (('org', {'Style1': 0, 'Style2': 0}), ('zan', {'Style1': 14, 'Style2': 22})):
    for tag, dk in (('lo', -0.3), ('mid', 0), ('hi', 0.4)):
        cases.append((f'sl_{nm}_{tag}', dict({'World': 1, 'SliderFix': 1, 'RoadDark': dk, 'WalkDark': dk}, **st)))
cases.append(('sl_wet', {'World': 1, 'Style1': 14, 'Wet': 0.5}))
cases.append(('sl_hue', {'World': 1, 'Style1': 14, 'RoadHue': 0.5}))
cases.append(('sl_hd', {'World': 1, 'HD': 0.5}))
cases.append(('sl_fix', {'World': 1, 'Style1': 14, 'Style2': 22, 'RoadDark': -0.5, 'WalkDark': -0.5}))
cases.append(('sl_keep', {'World': 1, 'SliderFix': 1, 'Style1': 14, 'Style2': 22, 'RoadDark': -0.5, 'WalkDark': -0.5}))
for name, col in (('custA', '0.90 0.15 0.15'), ('custB', '0.15 0.30 0.95')):
    d = {'World': 1}
    for k in range(1, N):
        if cust[k] >= 0: d[f'Style{k}'] = cust[k]; d[f'Color{k}'] = col
    cases.append((name, d))

res = {}; mig = {}
for name, d in mine(cases):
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
for name, box, k in mine((('pick5', '0.86,0.03,0.98,0.17', 5), ('pick14', '0.37,0.43,0.47,0.57', 14))):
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
for name, env2 in mine((('twin', {}), ('twindark', {'ZAN_DARKTEST': '1'}), ('twinfetch', {'ZAN_NOHOLD': '1'}), ('walloff', {'ZAN_WALLDRAW': '1'}), ('wallauto', {'ZAN_WALLDRAW': '1'}), ('wallfetch', {'ZAN_WALLDRAW': '1', 'ZAN_NOHOLD': '1'}))):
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

# 4.21.26 clean roads: litter decal must vanish (alpha 0), a worn line must become one solid colour that follows the line colour slider (cells are drawn over magenta)
clean = {}
for name, conf, env2 in mine((('cleanoff', 'World=0', {}), ('clean', 'World=1\r\nStyle1=14', {}), ('cleanfetch', 'World=1\r\nStyle1=14', {'ZAN_NOHOLD': '1'}), ('cleanhue', 'World=1\r\nStyle1=14\r\nLineHue=0.5', {}))):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\n' + conf + '\r\n')
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1500'], cwd=dd, capture_output=True, text=True, timeout=240, env=dict(os.environ, ZAN_CLEANTEST='1', **env2)).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    line = next((l for l in out.splitlines() if l.startswith('E2E cells')), '')
    clean[name] = [tuple(map(float, c.split(','))) for c in line.split()[2:]]
    print('CLEAN', name, 'litter', clean[name][0] if clean[name] else out[-200:], 'line', clean[name][7] if clean[name] else '')
    try:
        from PIL import Image
        b = io.BytesIO(); Image.open(os.path.join(dd, 'shot.bmp')).convert('RGB').crop((0, 0, 768, 256)).save(b, 'JPEG', quality=85); s64 = base64.b64encode(b.getvalue()).decode()
        for i in range(0, len(s64), 3000): print('IMG', name, i, s64[i:i + 3000])
    except Exception as e: print('no shot', name, e)

# 4.21.19 aurora on while the game keeps loading and dropping textures: the add-on used to lock itself and take the game down (std::system_error)
churn = {}
for name, env2 in mine((('churn', {}), ('churnfetch', {'ZAN_NOHOLD': '1'}))):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\nRecord=2\r\nCollect=1\r\nStyle1=16\r\nStyle2=18\r\nStyle11=4\r\nWet=1\r\n')
    try:
        p = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '4000'], cwd=dd, capture_output=True, text=True, timeout=400, env=dict(os.environ, ZAN_CHURN='1', **env2))
        rc, out = p.returncode, p.stdout
    except subprocess.TimeoutExpired:
        rc, out = 'TIMEOUT', ''
    lg = os.path.join(dd, 'Zan_Log.txt'); log = open(lg, encoding='utf-8', errors='replace').read() if os.path.exists(lg) else ''
    late = next((l for l in log.splitlines() if l.startswith('late=')), 'no late line')
    churn[name] = (rc, 'E2E done' in out, late)
    print('CHURN', name, 'exit', rc if isinstance(rc, str) else hex(rc & 0xffffffff), 'finished', 'E2E done' in out, late, next((l for l in log.splitlines() if l.startswith('pair ')), ''), next((l for l in log.splitlines() if l.startswith('jobs ')), ''))

# 4.21.14 patterns saved to disk: same folder twice, the second run is short and must show the Zan pattern straight away
disk = {}
dd = os.path.join(work, 'disk'); _disk = mine([1])
shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
if _disk:
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\nStyle1=14\r\nStyle2=15\r\n')
for run, frames in (('first', '1200'), ('second', '60')) if _disk else ():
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

# 4.21.15 falling petals on screen (ReShade effect the add-on writes itself) + PrintScreen saves a picture and copies it
import ctypes
petal = {}
for name, pv in mine((('petal0', 0), ('petal1', 1), ('petal3', 3))):  # petal3 = own screenshot key F12 (ShotKey=123), the others ReShade's PrintScreen
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    shots = os.path.join(dd, 'shots')
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[INPUT]\r\nKeyScreenshot=44,0,0,0\r\n[SCREENSHOT]\r\nSavePath=' + shots + '\r\nFileFormat=2\r\nJPEGQuality=95\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=0\r\nPetal=' + str(pv) + '\r\nShotClip=1\r\n' + ('ShotKey=123\r\n' if pv == 3 else ''))
    u = ctypes.windll.user32
    if u.OpenClipboard(None): u.EmptyClipboard(); u.CloseClipboard()
    env = dict(os.environ, ZAN_POST='1', ZAN_SHOTKEY='123' if pv == 3 else '44')
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1500'], cwd=dd, env=env, capture_output=True, text=True, timeout=240).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    import time; time.sleep(1)
    clip = bool(u.IsClipboardFormatAvailable(8))
    fx = os.path.exists(os.path.join(dd, 'reshade-shaders', 'Shaders', 'Zan', 'ZanPetals.fx'))
    jp = [f for f in os.listdir(shots)] if os.path.isdir(shots) else []
    lg = os.path.join(dd, 'Zan_Log.txt'); log = open(lg, encoding='utf-8', errors='replace').read() if os.path.exists(lg) else ''
    pl = next((l for l in log.splitlines() if l.startswith('petal=')), 'no petal line')
    rl = os.path.join(dd, 'ReShade.log'); rlog = open(rl, encoding='utf-8', errors='replace').read() if os.path.exists(rl) else ''
    errs = [l for l in rlog.splitlines() if 'ZanPetals' in l and ('rror' in l or 'ailed' in l)]
    px = None
    try:
        from PIL import Image
        px = Image.open(os.path.join(dd, 'shot.bmp')).convert('RGB')
        im = px.resize((384, 320)); b = io.BytesIO(); im.save(b, 'JPEG', quality=85)
        s64 = base64.b64encode(b.getvalue()).decode()
        for i in range(0, len(s64), 3000): print('IMG', name, i, s64[i:i + 3000])
    except Exception as e: print('no shot', name, e)
    petal[name] = (px, clip, fx, jp, pl, errs)
    print('PETAL', name, 'fx', fx, 'shots', jp, 'clipboard', clip, pl, 'errors', errs[:3])
    if errs or name == 'petal1': print(''.join('RSLOG ' + l + '\n' for l in rlog.splitlines() if 'Zan' in l or 'rror' in l or 'creenshot' in l or 'arning' in l)[:4000])

# 4.21.24 screenshot like FiveM: BGRA screen + HUD drawn after the scene -> saved picture has true colours and no HUD
shotr = {}; linkr = {}
for name, key in mine((('shotK', 123), ('shotP', 44))):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    shots = os.path.join(dd, 'shots')
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[INPUT]\r\nKeyScreenshot=44,0,0,0\r\n[SCREENSHOT]\r\nSavePath=' + shots + '\r\nFileFormat=2\r\nJPEGQuality=95\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=0\r\nPetal=0\r\nShotClip=1\r\nShotLink=1\r\n' + ('ShotKey=123\r\n' if key != 44 else ''))
    # 4.21.31 stand-in for the Zan Booster program: answer the add-on's link request
    import threading, time
    LINK = 'https://zan-stats.zanhub.workers.dev/i/' + name.lower() + 'e2etest.jpg'; asked = []; stop = threading.Event()
    def answer():
        rq = os.path.join(dd, 'Zan_Shot.req')
        while not stop.is_set():
            time.sleep(.1)
            try:
                q = open(rq, encoding='utf-8').read().splitlines(); os.remove(rq)
                asked.append(q); open(os.path.join(dd, 'Zan_Shot.tmp'), 'w', newline='').write(q[0] + '\n' + LINK + '\n')
                os.replace(os.path.join(dd, 'Zan_Shot.tmp'), os.path.join(dd, 'Zan_Shot.res'))
            except OSError: pass
    th = threading.Thread(target=answer, daemon=True); th.start()
    env = dict(os.environ, ZAN_POST='1', ZAN_SHOTKEY=str(key), ZAN_BGRA='1', ZAN_SKYTEST='0')
    try:
        subprocess.run([os.path.join(dd, 'e2e_all.exe'), '900'], cwd=dd, env=env, capture_output=True, text=True, timeout=240)
    except subprocess.TimeoutExpired:
        pass
    time.sleep(1.5); stop.set(); th.join(2)
    ctypes.windll.kernel32.GlobalLock.restype = ctypes.c_void_p; ctypes.windll.kernel32.GlobalLock.argtypes = [ctypes.c_void_p]
    ctypes.windll.kernel32.GlobalUnlock.argtypes = [ctypes.c_void_p]; u = ctypes.windll.user32; u.GetClipboardData.restype = ctypes.c_void_p
    text = ''
    if u.OpenClipboard(None):
        hg = u.GetClipboardData(13)
        if hg:
            text = ctypes.wstring_at(ctypes.windll.kernel32.GlobalLock(hg)); ctypes.windll.kernel32.GlobalUnlock(hg)
        u.CloseClipboard()
    linkr[name] = (text == LINK, bool(u.IsClipboardFormatAvailable(8)), bool(asked) and os.path.exists(asked[-1][1]))
    print('LINK', name, 'text', repr(text), 'picture+file', linkr[name][1:], 'asked', asked)
    jp = sorted(f for f in os.listdir(shots) if f.lower().endswith('.jpg')) if os.path.isdir(shots) else []
    lg = os.path.join(dd, 'Zan_Log.txt'); log = open(lg, encoding='utf-8', errors='replace').read() if os.path.exists(lg) else ''
    pl = next((l for l in log.splitlines() if l.startswith('petal=')), 'no petal line')
    shres = None
    try:
        from PIL import Image
        scr = Image.open(os.path.join(dd, 'shot.bmp')).convert('RGB')
        pic = Image.open(os.path.join(shots, jp[-1])).convert('RGB')
        for nm, im in (('screen', scr), ('photo', pic)):
            b = io.BytesIO(); im.resize((384, 320)).save(b, 'JPEG', quality=85); s64 = base64.b64encode(b.getvalue()).decode()
            for i in range(0, len(s64), 3000): print('IMG', name + nm, i, s64[i:i + 3000])
        def mean(im, box):
            c = im.crop(box); px = list(c.getdata()); n = len(px)
            return [sum(p[k] for p in px) / n for k in range(3)]
        hud = (152, 42, 208, 98)
        # outside the HUD: the whole bottom part of the screen (cells 6..29)
        rest = (0, 128, pic.size[0], pic.size[1])
        shres = (mean(scr, hud), mean(pic, hud), mean(scr, rest), mean(pic, rest), mean(pic, (130, 2, 148, 30)))
    except Exception as e: print('no shot', name, e)
    shotr[name] = (jp, pl, shres)
    print('SHOT', name, 'files', jp, pl, 'means', [[round(v, 1) for v in m] for m in shres] if shres else None)

sky = {}
for name, st, yaw in mine((('sky0', 0, 30), ('sky1', 1, 30), ('sky2', 2, 30), ('sky3', 3, 30), ('sky4', 4, 30), ('sky4b', 4, 110), ('sky5', 5, 30), ('sky6', 6, 30), ('sky3h', 3, 30), ('skynodepth', 4, None))):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=0\r\nSkyAuto=0\r\nFullSky=%d\r\n' % st + ('FullSkyAmt=0.5\r\n' if name == 'sky3h' else ''))
    env = dict(os.environ, ZAN_POST='1')
    if yaw is not None: env['ZAN_SKYTEST'] = str(yaw)
    if name in ('sky1', 'sky2', 'sky3', 'sky4', 'sky5', 'sky6'): env['ZAN_MOVE'] = '1'
    try:
        out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1400'], cwd=dd, env=env, capture_output=True, text=True, timeout=300).stdout
    except subprocess.TimeoutExpired:
        out = 'TIMEOUT'
    lg = os.path.join(dd, 'Zan_Log.txt'); log = open(lg, encoding='utf-8', errors='replace').read() if os.path.exists(lg) else ''
    rl = os.path.join(dd, 'ReShade.log'); rlog = open(rl, encoding='utf-8', errors='replace').read() if os.path.exists(rl) else ''
    errs = [l for l in rlog.splitlines() if 'ZanSky' in l and ('rror' in l or 'ailed' in l)]
    try:
        from PIL import Image
        for fn, nm in (("shot.bmp", name), ("shot_a.bmp", name + "a")):
            if not os.path.exists(os.path.join(dd, fn)): continue
            im = Image.open(os.path.join(dd, fn)).convert("RGB"); sky[nm] = im
            b = io.BytesIO(); im.crop((0, 0, 768, 262)).save(b, "JPEG", quality=80); s64 = base64.b64encode(b.getvalue()).decode()
            for i in range(0, len(s64), 3000): print("IMG", nm, i, s64[i:i + 3000])
    except Exception as e: print('no shot', name, e, out[-200:])
    print('SKY', name, next((l for l in log.splitlines() if l.startswith('fullsky=')), 'no line'), next((l for l in log.splitlines() if l.startswith('late=')), ''), 'errors', errs[:3])
    if errs: print(''.join('RSLOG ' + l + '\n' for l in rlog.splitlines() if 'Sky' in l or 'rror' in l)[:3000])

# 4.21.34 the sky follows the time in the city: SkyDay by day, the game's own at dusk, SkyNight comes up slowly as it gets dark
SKYT = [(f't_{t}{s}', lum, d, n) for t, lum in (('day', .55), ('dusk', .23), ('dark', .15), ('night', .04)) for s, d, n in (('0', 0, 0), ('n', 0, 1), ('b', 4, 1))]
for name, lum, day, ngt in mine(SKYT):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=0\r\nSkyDay=%d\r\n' % day + ('FullSky=1\r\n' if name.endswith('n') else 'SkyNight=%d\r\n' % ngt))  # ..n: the old setting must move over
    try: print('SKYT', name, [l for l in subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1400'], cwd=dd, env=dict(os.environ, ZAN_POST='1', ZAN_SKYTEST='30', ZAN_SKYLUM=str(lum), ZAN_ENDAT='40000'), capture_output=True, text=True, timeout=300).stdout.splitlines() if 'endat' in l])
    except subprocess.TimeoutExpired: pass
    try:
        from PIL import Image
        im = Image.open(os.path.join(dd, 'shot.bmp')).convert('RGB'); sky[name] = im
        b = io.BytesIO(); im.crop((0, 0, 768, 262)).save(b, 'JPEG', quality=80); s64 = base64.b64encode(b.getvalue()).decode()
        for i in range(0, len(s64), 3000): print('IMG', name, i, s64[i:i + 3000])
    except Exception as e: print('no shot', name, e)

# 4.21.27 street light colour: the light itself (not only the bulb) follows the lamp style at night
lamp = {}; lampbad = []
for name, st, night in mine((('lamp0', 0, 1), ('lamp3', 3, 1), ('lamp3h', 3, 1), ('lampday0', 0, 2), ('lampday', 3, 2), ('lampshade0', 0, 3), ('lampshade', 3, 3), ('lampdead0', 0, 4), ('lampdead', 3, 4))):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\nStyle16=%d\r\n' % st + ('LampLight=0.4\r\n' if name == 'lamp3h' else ''))
    if name == 'lamp0':  # the colour effect of the program itself: must compile in the real ReShade
        import gzip
        raw = open(os.path.join(root, 'app', 'assets', 'zg.bin'), 'rb').read(); key = b'ZanBooster-fx'
        fx = gzip.decompress(bytes(b ^ key[i % len(key)] for i, b in enumerate(raw)))
        open(os.path.join(dd, 'ZanGrade.fx'), 'wb').write(fx)
    env = dict(os.environ, ZAN_POST='1', ZAN_SKYTEST='30', ZAN_NIGHT=str(night))
    try: subprocess.run([os.path.join(dd, 'e2e_all.exe'), '1400'], cwd=dd, env=env, capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired: pass
    lg = os.path.join(dd, 'Zan_Log.txt'); log = open(lg, encoding='utf-8', errors='replace').read() if os.path.exists(lg) else ''
    rl = os.path.join(dd, 'ReShade.log'); rlog = open(rl, encoding='utf-8', errors='replace').read() if os.path.exists(rl) else ''
    errs = [l for l in rlog.splitlines() if ('ZanLight' in l or 'ZanGrade' in l) and ('rror' in l or 'ailed' in l)]
    if errs: lampbad.append(name + ': effect does not compile ' + errs[0][-300:])
    if name == 'lamp0':
        g = [l for l in rlog.splitlines() if 'ZanGrade' in l]; print('GRADE', g[:4])
    try:
        from PIL import Image
        im = Image.open(os.path.join(dd, 'shot.bmp')).convert('RGB')
        lamp[name] = [im.getpixel(p) for p in ((180, 420), (520, 420), (300, 300), (180, 70), (340, 515), (690, 420), (300, 480))]
    except Exception as e: print('no shot', name, e)
    print('LAMP', name, lamp.get(name), [l for l in log.splitlines() if l.startswith(('lamplight=', 'fullsky=', 'late='))], 'errors', errs[:3])

# 4.21.30 falling things live in the world and land on the ground (camera 1.6 m above a real floor in the test scene)
land = {}
for name, pv, fr in mine((('land0', 0, 1400), ('land1', 1, 1400), ('land1b', 1, 1700), ('land2', 2, 1400), ('land3', 3, 1400))):
    dd = os.path.join(work, name)
    shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd)
    shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=0\r\nPetal=%d\r\n' % pv)
    try: subprocess.run([os.path.join(dd, 'e2e_all.exe'), str(fr)], cwd=dd, env=dict(os.environ, ZAN_POST='1', ZAN_SKYTEST='30', ZAN_NIGHT='2'), capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired: pass
    lg = os.path.join(dd, 'Zan_Log.txt'); log = open(lg, encoding='utf-8', errors='replace').read() if os.path.exists(lg) else ''
    rl = os.path.join(dd, 'ReShade.log'); rlog = open(rl, encoding='utf-8', errors='replace').read() if os.path.exists(rl) else ''
    errs = [l for l in rlog.splitlines() if 'ZanPetals' in l and ('rror' in l or 'ailed' in l)]
    try:
        from PIL import Image
        im = Image.open(os.path.join(dd, 'shot.bmp')).convert('RGB'); land[name] = im
        b = io.BytesIO(); im.save(b, 'JPEG', quality=88); s64 = base64.b64encode(b.getvalue()).decode()
        for i in range(0, len(s64), 3000): print('IMG', name, i, s64[i:i + 3000])
    except Exception as e: print('no shot', name, e)
    print('LAND', name, [l for l in log.splitlines() if l.startswith(('campos=', 'petal=', 'late='))], 'errors', errs[:3])
    if errs: lampbad.append(name + ': effect does not compile ' + errs[0][-300:])

NAMES = ('res', 'mig', 'pick', 'twin', 'clean', 'churn', 'disk', 'petal', 'shotr', 'linkr', 'sky', 'lamp', 'lampbad', 'land')
if PART:
    import pickle, glob
    pdir = os.path.join(root, 'parts'); os.makedirs(pdir, exist_ok=True)
    if PART != 'check':
        pickle.dump({n: globals()[n] for n in NAMES}, open(os.path.join(pdir, PART.replace('/', '-') + '.pkl'), 'wb')); print('PART', PART, 'saved'); sys.exit(0)
    files = sorted(glob.glob(os.path.join(pdir, '**', '*.pkl'), recursive=True)); print('PARTS', len(files))
    for f in files:
        d = pickle.load(open(f, 'rb'))
        for n in NAMES:
            if n == 'lampbad': lampbad += d[n]
            else: globals()[n].update(d[n])
    if len(files) != int(os.environ['ZAN_PARTS']): print('E2E FAIL: parts missing', files); sys.exit(1)

def diff(a, b): return max(abs(x - y) for x, y in zip(a[:3], b[:3]))
def moved(a, b): return diff(a, b) > 1 or abs(a[3] - b[3]) > 1.5  # colour or grain (small stars barely move the average)
bad = []
CAR = tuple(k for k in range(1, N) if k not in (1, 2, 3, 4, 6, 8, 9, 10, 11, 15, 16, 22, 24))  # 4.21.15 clouds, stars, water, street lights back  # 4.21.10 grass back + pole  # 4.21.04 only road, lines, sidewalk, leaves are left: the rest must stay untouched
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
    if name.startswith('sl_'): continue  # checked below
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
lum = lambda c: .299 * c[0] + .587 * c[1] + .114 * c[2]
if all(len(res.get(n, [])) == N for n, d in cases if n.startswith('sl_')):
    for k in (1, 2):
        for nm in ('org', 'zan'):
            v = [lum(res[f'sl_{nm}_{t}'][k]) for t in ('lo', 'mid', 'hi')]; print(f'SLIDER dark {kinds[k]} {nm}: ' + ' > '.join(f'{x:.1f}' for x in v))
            if not (v[0] > v[1] + 4 and v[1] > v[2] + 4): bad.append(f'slider dark: {kinds[k]} {nm} does not follow {v}')
        if diff(res['sl_org_mid'][k], base[k]) > 1: bad.append(f'slider dark 100%: {kinds[k]} is not the look of the game')
        if diff(res['sl_fix'][k], res['sl_zan_mid'][k]) > 1: bad.append(f'slider repair: {kinds[k]} still at 0% {res["sl_fix"][k]}')
        if lum(res['sl_keep'][k]) < lum(res['sl_zan_mid'][k]) + 8: bad.append(f'slider 0% chosen later is not kept: {kinds[k]}')
    for n in ('sl_wet', 'sl_hue'):
        print('SLIDER', n, res[n][1], 'was', res['sl_zan_mid'][1])
        if diff(res[n][1], res['sl_zan_mid'][1]) <= 1: bad.append(f'{n}: road no change')
    g = [r[1][3] for r in (base, res['sl_hd'], res['hd'])]; print('SLIDER hd grain', g)
    if not g[0] + .1 < g[1] < g[2]: bad.append(f'slider hd does not follow {g}')
else: bad.append('slider cases: no result')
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
co = clean.get('cleanoff', [])
if len(co) != N or diff(co[0], (255, 0, 255)) < 60: bad.append(f'cleanoff: test litter not visible {co[:1]}')
for name in ('clean', 'cleanfetch', 'cleanhue'):
    c = clean.get(name, [])
    if len(c) != N: bad.append(f'{name}: no result'); continue
    if diff(c[0], (255, 0, 255)) > 1.5: bad.append(f'{name}: litter still there {c[0]}')
    if name != 'cleanhue' and abs(c[7][1] - 112) > 10: bad.append(f'{name}: line is not solid white {c[7]} (want green near 112)')
if len(clean.get('cleanhue', [])) == N and len(clean.get('clean', [])) == N and diff(clean['cleanhue'][7], clean['clean'][7]) < 40: bad.append('line colour slider does nothing')
for name, t in twin.items():
    if len(t) != N: bad.append(f'{name}: no result'); continue
    if name.startswith('wall'): # walls found from how the game draws them (nothing marked)
        if name == 'walloff' and max(t[0][:3]) < 110: bad.append(f'walloff: wall changed without a style: {t[0][:3]}')
        if name != 'walloff' and max(t[0][:3]) > 60: bad.append(f'{name}: wall not restyled: {t[0][:3]}')
        continue
    if diff(t[0], t[1]) > 4: bad.append(f'{name}: same road in two sizes is not equally dark: {t[0][:3]} vs {t[1][:3]}')
    if max(t[0][:3]) > 45: bad.append(f'{name}: road is not black: {t[0][:3]}')
if len(twin.get('twindark', [])) == N and len(twin.get('twin', [])) == N and max(twin['twindark'][1][:3]) >= max(twin['twin'][1][:3]): bad.append('darkness moved while playing did nothing')
for name, (rc, done, late) in churn.items():
    if rc != 0 or not done: bad.append(f'{name}: the game went down (exit {rc}, {late})')
    elif ' err=0 ' not in late + ' ': bad.append(f'{name}: the add-on swallowed an error ({late})')
def part(a, b, box):
    if a is None or b is None: return -1
    from PIL import ImageChops
    d = ImageChops.difference(a.crop(box), b.crop(box)).convert('L'); v = list(d.getdata())
    return sum(v) / len(v)
SKYB, GROUND, HUDB = (300, 10, 760, 240), (0, 262, 768, 510), (156, 46, 204, 94)
s0 = sky.get('sky0')
for name in ('sky1', 'sky2', 'sky3', 'sky4', 'sky4b', 'sky5', 'sky6'):
    a, g, h = (part(sky.get(name), s0, b) for b in (SKYB, GROUND, HUDB))
    print(f'SKY {name}: sky {a:.1f} ground {g:.2f} hud {h:.2f}')
    if a < 15: bad.append(f'{name}: sky not replaced ({a:.1f})')
    if not 0 <= g < .6: bad.append(f'{name}: ground touched ({g:.2f})')
    if not 0 <= h < 2: bad.append(f'{name}: HUD covered ({h:.2f})')
for name, want in (('sky1', 8), ('sky2', 2), ('sky3', 8), ('sky4', 8), ('sky5', 5), ('sky6', 5)):  # 4.21.34 every sky must visibly move in 3 seconds (colour of 24 px blocks, stars do not count)
    a, b = sky.get(name + 'a'), sky.get(name)
    if a is None or b is None: bad.append(f'{name}: no second picture'); continue
    from PIL import Image
    small = [list(i.crop((0, 104, 768, 248)).resize((32, 6), Image.BOX).getdata()) for i in (a, b)]
    v = sorted((max(abs(p - q) for p, q in zip(c, d)) for c, d in zip(*small)), reverse=True); mv = sum(v[:19]) / 19
    print(f'SKY move {name}: {mv:.2f} max {v[0]}')
    if mv < want: bad.append(f'{name}: sky stands still ({mv:.2f})')
def glow(a, b):  # strongest fifth of 24 px blocks
    from PIL import Image
    if a is None or b is None: return -1
    q = [list(i.crop((0, 104, 768, 248)).resize((32, 6), Image.BOX).getdata()) for i in (a, b)]
    v = sorted((max(abs(p - r) for p, r in zip(c, d)) for c, d in zip(*q)), reverse=True); return sum(v[:38]) / 38
G = {t + s: glow(sky.get(f't_{t}{s}'), sky.get(f't_{t}0')) for t in ('day', 'dusk', 'dark', 'night') for s in 'nb'}
print('SKY time', {k: round(v, 1) for k, v in G.items()})
if min(G.values()) < 0: bad.append(f'sky time: no picture {G}')
if G['dayn'] > 1: bad.append(f'sky time: aurora in daylight ({G["dayn"]:.1f})')
if G['dayb'] < 15: bad.append(f'sky time: chosen day sky missing ({G["dayb"]:.1f})')
if max(G['duskn'], G['duskb']) > 3: bad.append(f'sky time: dusk is not the game sky {G}')
for s in 'nb':
    if not (G['night' + s] > 8 and 1 < G['dark' + s] < G['night' + s] * .85): bad.append(f'sky time: aurora does not come up slowly {G}')
h0, h1, h2 = part(sky.get('sky3h'), s0, SKYB), part(sky.get('sky3'), s0, SKYB), part(sky.get('sky3h'), sky.get('sky3'), SKYB)
print(f'SLIDER sky: half {h0:.1f} full {h1:.1f}')
if not (3 < h0 < h1 - 3 and h2 > 3): bad.append(f'slider sky does not follow (half {h0:.1f} full {h1:.1f})')
t = part(sky.get('sky4'), sky.get('sky4b'), SKYB)
print(f'SKY turn: {t:.1f}')
if t < 2: bad.append(f'sky does not turn with the camera ({t:.1f})')
bad += lampbad
for n, what in (('lampshade', 'day with a dark road'), ('lampdead', 'full screen of the server')):  # 4.21.33 must stay as the game draws it
    a, b = lamp.get(n), lamp.get(n + '0'); print('LAMP', what, b, a)
    if not (a and b): bad.append(n + ': no picture'); continue
    if max(diff(x, y) for x, y in zip(a, b)) > 3: bad.append(f'{n}: {what} coloured {b} {a}')
l0, l3, d0, d3 = (lamp.get(n) for n in ('lamp0', 'lamp3', 'lampday0', 'lampday'))
if not (l0 and l3 and d0 and d3): bad.append('lamp: no picture')
else:
    if l3[0][2] - l3[0][0] < 40: bad.append(f'lamp: light on the ground keeps its colour {l3[0]}')
    lh = lamp.get('lamp3h'); b3 = [c[0][2] - c[0][0] for c in (l0, lh or l0, l3)]; print('SLIDER lamp', b3)
    if not b3[0] + 5 < b3[1] < b3[2] - 5: bad.append(f'slider lamp does not follow {b3}')
    if diff(l3[1], l0[1]) > 12: bad.append(f'lamp: strong colours touched {l0[1]} {l3[1]}')
    if diff(l3[2], l0[2]) > 3: bad.append(f'lamp: dark ground touched {l0[2]} {l3[2]}')
    if diff(l3[3], l0[3]) > 3: bad.append(f'lamp: HUD touched {l0[3]} {l3[3]}')
    if max(diff(l3[i], l0[i]) for i in (4, 5, 6)) > 6: bad.append(f'lamp: car or wall touched {l0[4:]} {l3[4:]}')
    if max(diff(x, y) for x, y in zip(d0, d3)) > 3: bad.append(f'lamp: day changed {d0} {d3}')
def pxdiff(a, b):
    if a is None or b is None or a.size != b.size: return -1
    from PIL import ImageChops
    d = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 24 else 0)
    return sum(1 for v in d.getdata() if v) / (a.size[0] * a.size[1])
for name in ('land1', 'land2', 'land3'):
    a, b = land.get(name), land.get('land0')
    if a is None or b is None: bad.append(f'{name}: no picture'); continue
    W, H = b.size
    gr = pxdiff(a.crop((0, H // 2, W, H)), b.crop((0, H // 2, W, H))); al = pxdiff(a, b)
    print(f'LAND {name}: ground {gr * 100:.2f}% all {al * 100:.2f}%')
    if not 0.002 < gr < 0.2: bad.append(f'{name}: ground cover {gr * 100:.2f}% (want 0.2-20%)')
p0 = petal.get('petal0', (None,) * 6)
for name in ('petal1', 'petal3'):
    px, clip, fx, jp, pl, errs = petal.get(name, (None, False, False, [], '', ['no run']))
    frac = pxdiff(px, p0[0])
    print(f'PETAL {name}: {frac * 100:.2f}% of the screen covered')
    if not fx: bad.append(f'{name}: ZanPetals.fx not written')
    if errs: bad.append(f'{name}: ZanPetals.fx compile error {errs[:2]}')
    if 'found=1' not in pl: bad.append(f'{name}: technique not found ({pl})')
    if not (0.005 < frac < 0.25): bad.append(f'{name}: petals cover {frac * 100:.2f}% of the screen (want 0.5-25%)')
    if not any(f.lower().endswith('.jpg') for f in jp): bad.append(f'{name}: PrintScreen saved no jpg ({jp})')
    if not clip: bad.append(f'{name}: picture not copied to the clipboard ({pl})')
for name in ('shotK', 'shotP'):
    if linkr.get(name) != (True, True, True): bad.append(f'{name}: link not pasteable (text, picture, file) {linkr.get(name)}')
    jp, pl, shres = shotr.get(name, ([], '', None))
    if not jp: bad.append(f'{name}: no picture saved'); continue
    if shres is None: bad.append(f'{name}: picture unreadable'); continue
    sh, ph, sr, pr, pc = shres
    if 'nohud=1' not in pl: bad.append(f'{name}: not taken before the HUD ({pl})')
    if max(abs(a - b) for a, b in zip(sr, pr)) > 10: bad.append(f'{name}: colours differ from the screen {[round(v) for v in sr]} vs {[round(v) for v in pr]}')
    if max(abs(a - b) for a, b in zip(ph, pc)) > 14: bad.append(f'{name}: HUD still in the picture (HUD area {[round(v) for v in ph]}, scene {[round(v) for v in pc]})')
    if max(abs(a - b) for a, b in zip(sh, ph)) < 10: bad.append(f'{name}: test HUD not visible on screen')
if p0[0] is not None and 'found=1' not in p0[4]: bad.append(f'petal0: technique not found ({p0[4]})')
if bad:
    print('E2E FAIL:'); [print('  ' + b) for b in bad]; sys.exit(1)
print('E2E ALL PASS: every kind, every style, HD, wet, darkness and custom colours change; unmarked texture untouched; petals + screenshot copy work')

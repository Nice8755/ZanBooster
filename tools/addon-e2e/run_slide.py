# 4.21.32 every slider in the Zan menu: a separate program drags it with the real mouse, the value must follow
import ctypes, os, shutil, subprocess, sys, time
from ctypes import wintypes
sys.stdout.reconfigure(encoding='utf-8', errors='replace')
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
tmp = os.environ.get('RUNNER_TEMP', '.'); rs = os.path.join(tmp, 'zan-e2e', 'ReShade64.dll')
dd = os.path.join(tmp, 'zan-slide'); shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
shutil.copy(os.path.join(root, 'e2e_all.exe'), dd); shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\**\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n[ZAN]\r\nWorld=1\r\nSliderFix=1\r\nStyle1=14\r\nStyle2=22\r\nStyle16=3\r\nFullSky=2\r\n')
p = subprocess.Popen([os.path.join(dd, 'e2e_all.exe'), '20000'], cwd=dd, env=dict(os.environ, ZAN_PICKOPEN='1', ZAN_SLIDETEST='1'), stdout=subprocess.DEVNULL)
u = ctypes.windll.user32; f = os.path.join(dd, 'Zan_Slide.txt'); W, H = u.GetSystemMetrics(0), u.GetSystemMetrics(1); hw = None
def lines(): return [l.split() for l in open(f).read().splitlines() if len(l.split()) == 7] if os.path.exists(f) else []
def at(x, y, fl=0):
    c = wintypes.RECT(); u.GetClientRect(hw, ctypes.byref(c))  # picture 768 x 640 stretched to the window
    q = wintypes.POINT(round(x * c.right / 768), round(y * c.bottom / 640)); u.ClientToScreen(hw, ctypes.byref(q)); u.SetCursorPos(q.x, q.y)
    u.mouse_event(0x8001 | fl, (q.x * 65536 + 32768) // W, (q.y * 65536 + 32768) // H, 0, 0)
def snap(n):
    import base64, io
    from PIL import ImageGrab
    b = io.BytesIO(); r = wintypes.RECT(); u.GetWindowRect(hw, ctypes.byref(r)); ImageGrab.grab((r.left, r.top, r.right, r.bottom)).convert('RGB').save(b, 'JPEG', quality=80); s = base64.b64encode(b.getvalue()).decode()
    for i in range(0, len(s), 3000): print('IMG', n, i, s[i:i + 3000])
want, got, bad, tries = {}, {}, [], {}; t0 = time.time()
while time.time() - t0 < 150 and p.poll() is None:
    time.sleep(.25); ls = lines()
    for l in ls:
        if l[0] == 'done': got[(l[1], l[2])] = float(l[6])
    if any(l[0] == "end" for l in ls): break  # the add-on may write one more line after it
    if not ls or ls[-1][0] != 'sl': continue
    key = (ls[-1][1], ls[-1][2]); time.sleep(.4); l = lines()[-1]  # the page has finished scrolling
    if l[0] != 'sl' or (l[1], l[2]) != key: continue
    if tries.get(key, 0) >= 3: bad.append(f'slider {key} does not react'); break
    tries[key] = tries.get(key, 0) + 1; hw = u.FindWindowW('zanall', None)
    x0, x1, y, v = map(float, l[3:7]); t = .3 if v > .55 else .75; want[key] = t; k = x0 + (x1 - x0) * v; e = x0 + (x1 - x0) * t
    print('DRAG', key, 'x', x0, x1, 'y', y, 'from', v, 'to', t)
    at(k, y); time.sleep(.25); at(k, y, 2); time.sleep(.2)
    for i in range(1, 13): at(k + (e - k) * i / 12, y); time.sleep(.04)
    time.sleep(.2); at(e, y, 4); time.sleep(.2); snap('s' + key[0] + key[1] + 'x' + str(tries[key])); time.sleep(.8)
p.kill(); [print('LOG', l) for l in (open(f).read().splitlines() if os.path.exists(f) else []) if l[:2] != 'sl']; ls = lines(); tabs = [k[0] for k in got]
for k in want: print('SLIDE', k, 'want', want[k], 'got', got.get(k))
if not any(l[0] == "end" for l in ls): bad.append('not finished, last ' + str(ls[-1:] or 'nothing logged'))
for k, t in want.items():
    if k not in got or abs(got[k] - t) > .04: bad.append(f'slider {k} did not follow the mouse: want {t} got {got.get(k)}')
if [tabs.count(t) for t in ('1', '3', '7')] != [5, 1, 2]: bad.append(f'sliders found per page {[tabs.count(t) for t in ("1", "3", "7")]}, want 5 1 2')
print('SLIDE E2E FAIL: ' + '; '.join(bad) if bad else 'SLIDE E2E PASS'); sys.exit(1 if bad else 0)

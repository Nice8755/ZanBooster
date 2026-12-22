# 4.21.30 marking box: must not stall a game that records many command lists, and must move / resize with a real mouse
import ctypes, os, shutil, subprocess, sys, threading, time
from ctypes import wintypes
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
tmp = os.environ.get('RUNNER_TEMP', '.')
work = os.path.join(tmp, 'zan-pick'); rs = os.path.join(tmp, 'zan-e2e', 'ReShade64.dll'); bad = []
def hand(dd, log):
    # a separate program moves the mouse, like a person does (ReShade blocks the game itself from moving it)
    u = ctypes.windll.user32; f = os.path.join(dd, 'Zan_Box.txt'); t0 = time.time()
    while time.time() - t0 < 60 and not (os.path.exists(f) and '\nbox ' in open(f).read()): time.sleep(.2)
    h = u.FindWindowW('zanall', None); w, ht = u.GetSystemMetrics(0), u.GetSystemMetrics(1)
    def at(x, y, fl=0):
        p = wintypes.POINT(int(x), int(y)); u.ClientToScreen(h, ctypes.byref(p)); a = u.SetCursorPos(p.x, p.y)
        u.mouse_event(0x8001 | fl, (p.x * 65536 + 32768) // w, (p.y * 65536 + 32768) // ht, 0, 0)
        if fl: c = wintypes.POINT(); g = u.GetCursorPos(ctypes.byref(c)); log.append(f'MOUSE want={p.x},{p.y} at={c.x},{c.y} set={a} get={g} err={ctypes.GetLastError()} over={u.WindowFromPoint(c) == h} fg={u.GetForegroundWindow() == h}')
    def drag(x0, y0, dx, dy):
        at(x0, y0); time.sleep(.5); at(x0, y0, 2); time.sleep(.4)
        for i in range(1, 21): at(x0 + dx * i / 20, y0 + dy * i / 20); time.sleep(.06)
        time.sleep(.3); at(x0 + dx, y0 + dy, 4); time.sleep(.5)
    drag(384, 320, 60, 60); drag(int(768 * .64) + 60, int(640 * .68) + 60, -80, -80)
def run(name, env, frames, ini=''):
    dd = os.path.join(work, name); shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd); shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n' + ini + '[ZAN]\r\nWorld=1\r\n')
    log = []; th = threading.Thread(target=hand, args=(dd, log), daemon=True)
    if name == 'drag': th.start()
    try: out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), str(frames), 'nomark'], cwd=dd, capture_output=True, text=True, timeout=200, env=dict(os.environ, **env)).stdout
    except subprocess.TimeoutExpired: out = 'TIMEOUT'
    rd = lambda f: open(os.path.join(dd, f), encoding='utf-8', errors='replace').read().strip() if os.path.exists(os.path.join(dd, f)) else ''
    print('=====', name); [print('PICK ' + l) for l in log]; [print(l) for l in out.splitlines() if 'time' in l or 'STALL' in l or 'TIMEOUT' in l]
    return out, rd
out, rd = run('many-idle', {'ZAN_MANY': '1'}, 600)
out, rd = run('many', {'ZAN_MANY': '1', 'ZAN_PICKTEST': '0.86,0.03,0.98,0.17'}, 900)
p = rd('Zan_Pick.txt'); print('PICK', p); qh = next((l for l in out.splitlines() if l.startswith('E2E qhash')), '').split()[2:]
if 'STALL' in out or 'TIMEOUT' in out: bad.append('stalled while searching')
if 'phase=4' not in p or not qh or qh[5] not in p: bad.append('did not find the texture')
out, rd = run('drag', {'ZAN_PICKOPEN': '1'}, 700)
b = rd('Zan_Box.txt').splitlines(); print('\n'.join(b)); b = [l for l in b if l.startswith('box ')]
rl = rd('ReShade.log'); print('\n'.join('RS ' + l for l in rl.splitlines() if 'ERROR' in l or 'WARN' in l or 'verlay' in l))
if not b: bad.append('no box log')
else:
    x = [float(v) for v in b[-1].split()[3:7]]; want = [.36 + 60 / 768, .32 + 60 / 640, .64 - 20 / 768, .68 - 20 / 640]
    if any(abs(i - j) > .02 for i, j in zip(x, want)): bad.append(f'box did not follow the mouse: {x} want {want}')
print('PICK E2E FAIL: ' + '; '.join(bad) if bad else 'PICK E2E PASS'); sys.exit(1 if bad else 0)

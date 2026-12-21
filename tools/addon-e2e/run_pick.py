# 4.21.30 marking box: must not stall a game that records many command lists, and must move / resize with a real mouse
import os, shutil, subprocess, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
tmp = os.environ.get('RUNNER_TEMP', '.')
work = os.path.join(tmp, 'zan-pick'); rs = os.path.join(tmp, 'zan-e2e', 'ReShade64.dll'); bad = []
SMALL = ','.join(f'[Window][{n}],Pos=4,,{500 + i * 12},Size=40,,40,Collapsed=0' for i, n in enumerate(('home', 'addons', 'settings', 'statistics', 'log', 'about')))
def run(name, env, frames, ini=''):
    dd = os.path.join(work, name); shutil.rmtree(dd, ignore_errors=True); os.makedirs(dd)
    shutil.copy(os.path.join(root, 'e2e_all.exe'), dd); shutil.copy(rs, os.path.join(dd, 'd3d11.dll'))
    shutil.copy(os.path.join(root, 'app', 'assets', 'addon', 'zan.addon64'), os.path.join(dd, 'Zan.addon64'))
    open(os.path.join(dd, 'ReShade.ini'), 'w').write('[GENERAL]\r\nEffectSearchPaths=.\\\r\nPerformanceMode=1\r\n[OVERLAY]\r\nTutorialProgress=4\r\n' + ini + '[ZAN]\r\nWorld=1\r\n')
    try: out = subprocess.run([os.path.join(dd, 'e2e_all.exe'), str(frames), 'nomark'], cwd=dd, capture_output=True, text=True, timeout=200, env=dict(os.environ, **env)).stdout
    except subprocess.TimeoutExpired: out = 'TIMEOUT'
    rd = lambda f: open(os.path.join(dd, f), encoding='utf-8', errors='replace').read().strip() if os.path.exists(os.path.join(dd, f)) else ''
    print('=====', name); [print(l) for l in out.splitlines() if 'time' in l or 'STALL' in l or 'TIMEOUT' in l]
    return out, rd
out, rd = run('many-idle', {'ZAN_MANY': '1'}, 600)
out, rd = run('many', {'ZAN_MANY': '1', 'ZAN_PICKTEST': '0.86,0.03,0.98,0.17'}, 900)
p = rd('Zan_Pick.txt'); print('PICK', p); qh = next((l for l in out.splitlines() if l.startswith('E2E qhash')), '').split()[2:]
if 'STALL' in out or 'TIMEOUT' in out: bad.append('stalled while searching')
if 'phase=4' not in p or not qh or qh[5] not in p: bad.append('did not find the texture')
out, rd = run('drag', {'ZAN_PICKOPEN': '1'}, 700, 'Window=' + SMALL + ',[Window][Zan],Pos=20,,30,Size=200,,440,Collapsed=0\r\n')
b = rd('Zan_Box.txt').splitlines(); print('\n'.join(b))
if not b: bad.append('no box log')
else:
    x = [float(v) for v in b[-1].split()[3:7]]; want = [.36 + 60 / 768, .32 + 60 / 640, .64 - 20 / 768, .68 - 20 / 640]
    if any(abs(i - j) > .02 for i, j in zip(x, want)): bad.append(f'box did not follow the mouse: {x} want {want}')
print('PICK E2E FAIL: ' + '; '.join(bad) if bad else 'PICK E2E PASS'); sys.exit(1 if bad else 0)

# ใส่ฉากตรุษจีน (tools/cny-scene.glsl) ลง recovered/ui.html ระหว่าง // zs41-begin ... // zs41-end
import re,sys
g=open(sys.argv[1] if len(sys.argv)>1 else 'tools/cny-scene.glsl',encoding='utf-8').read()
p=sys.argv[2] if len(sys.argv)>2 else 'recovered/ui.html'
s=open(p,encoding='utf-8').read()
js=",\n".join("'"+l.replace('\\','\\\\').replace("'","\\'")+"'" for l in g.split('\n') if l.strip())
blk="GLS.cny=["+js+"].join('\\n');\n"
s,n=re.subn(r"(// zs41-begin[^\n]*\n).*?(// zs41-end\n)",lambda m:m.group(1)+blk+m.group(2),s,flags=re.S)
assert n==1
open(p,'w',encoding='utf-8').write(s);print('ok')

use utf8; undef $/;
my ($glsl,$ui)=@ARGV;
open F,"<:raw:encoding(UTF-8)",$glsl; my $g=<F>; close F; $g=~s/\r//g;
# split into passes
my ($help,$scene)=$g=~/^(.*?)vec3 scene\(vec2 p,vec2 uv\)\{\n(.*)$/s or die;
my %f; $help=~s{^//[^\n]*\n}{}mg;
for my $n (qw(bx lc pines gift tree cabin)){ $help=~/((?:float|vec3|vec2|void) $n\(.*?)(?=\n\/\/|\n(?:float|vec3|vec2|void) \w+\(|\z)/s or die $n; $f{$n}=$1 }
my @s=split /\/\/#PASS\n/,$scene; die scalar @s unless @s==4;
my $D='vec2 tb=vec2(.475,-.3);';
my @pre=([qw(pines lc)],[qw(bx lc pines cabin)],[qw(bx tree gift lc)]);
my @src;
for my $i (0..2){ my $h=join "\n",map{$f{$_}} sort { index($help,$f{$a})<=>index($help,$f{$b}) } @{$pre[$i]}; push @src,"$h\nvec3 lay(vec2 p,vec2 uv,vec3 col){$D\n$s[$i]return col;}" }
my $last="vec3 scene(vec2 p,vec2 uv){$D vec3 col=PRV;\n$s[3]";
sub js{ my $x=shift; join ",\n", map { my $l=$_; $l=~s/\\/\\\\/g; $l=~s/'/\\'/g; $l=~/^\/\// ? () : "'$l'" } grep {length} split /\n/,$x }
my $out="// zs39-begin ฉากคริสต์มาส 4.21.39: บ้านไม้ ต้นคริสต์มาส หิมะตก · วาดเป็นชั้น (GLX = ชั้นหลัง) เพราะรวมก้อนเดียวการ์ดจอคอมไพล์นาน 4 วิ\nvar GLX={};GLX.xmas=[".join(",\n",map{"[".js($_)."].join('\\n')"} @src)."];\nGLS.xmas=[".js($last)."].join('\\n');\n// zs39-end\n";
open F,"<:raw:encoding(UTF-8)",$ui; my $s=<F>; close F; my $c=$s=~s/\r\n/\n/g;
$s=~s/\/\/ zs39-begin.*?\/\/ zs39-end\n//s;
my $i=index($s,"// zs35-end\n"); die if $i<0; substr($s,$i+length("// zs35-end\n"),0)=$out;
sub ed{my($a,$b)=@_; return if index($s,$b)>=0; my $i=index($s,$a);die "miss $a" if $i<0;die "dup $a" if index($s,$a,$i+1)>=0;substr($s,$i,length $a)=$b}
ed("SC.sakura=SC.petal;","SC.sakura=SC.petal;SC.xmas=SC.petal;");
ed("var sh=function(t,s){var o=g.createShader(t);g.shaderSource(o,s);g.compileShader(o);if(!g.getShaderParameter(o,g.COMPILE_STATUS))throw g.getShaderInfoLog(o);return o},\nprog=function(fs){var pr=g.createProgram();g.attachShader(pr,sh(g.VERTEX_SHADER,GLV));g.attachShader(pr,sh(g.FRAGMENT_SHADER,fs));g.bindAttribLocation(pr,0,'a');g.linkProgram(pr);if(!g.getProgramParameter(pr,g.LINK_STATUS))throw g.getProgramInfoLog(pr);return pr},",
"var sh=function(t,s){var o=g.createShader(t);g.shaderSource(o,s);g.compileShader(o);return o},\n// สั่งคอมไพล์ทุกตัวก่อนแล้วค่อยถามผล การ์ดจอจะทำพร้อมกันได้\nprog=function(fs){var pr=g.createProgram();g.attachShader(pr,sh(g.VERTEX_SHADER,GLV));g.attachShader(pr,sh(g.FRAGMENT_SHADER,fs));g.bindAttribLocation(pr,0,'a');g.linkProgram(pr);return pr},");
ed("var ps=prog((C.lt?'#define LT\\n':'')+GLH+GLS[f]+'\\n'+GLM),p0=prog(GLP0),p1=prog(GLP1),p2=prog(GLP2);",
"var lx2=GLX[f],GH=lx2?GLH.replace(/(i<[35];i\\+\\+\\)\\{)s/g,'\$1if(float(i)>R.x)break;s')+'\\nuniform sampler2D S0;\\n#define PRV (pow(texture2D(S0,gl_FragCoord.xy/R).rgb,vec3(2.))*4.)\\n':GLH,cm=GLM.split('vec3 col=scene(p,uv);')[0],\npx=(lx2||[]).map(function(s){return prog(GH+s+'\\n'+cm+'vec3 col=lay(p,uv,PRV);gl_FragColor=vec4(sqrt(clamp(col*.25,0.,1.)),1.);}')}),ps=prog((C.lt?'#define LT\\n':'')+GH+GLS[f]+'\\n'+GLM),p0=prog(GLP0),p1=prog(GLP1),p2=prog(GLP2);\npx.concat([ps,p0,p1,p2]).forEach(function(pr){if(!g.getProgramParameter(pr,g.LINK_STATUS))throw g.getProgramInfoLog(pr)+g.getAttachedShaders(pr).map(function(s){return g.getShaderInfoLog(s)}).join()});");
ed("var u={};g.useProgram(ps);['R','T','E','V','LA','Z','CA','CB','CC','BG'].forEach(function(n){u[n]=g.getUniformLocation(ps,n)});var c3=function(h){return H2(h).map(function(v){return v/255})};\ng.uniform2f(u.R,w,h);g.uniform3fv(u.CA,c3(C.a));g.uniform3fv(u.CB,c3(C.b));g.uniform3fv(u.CC,c3(C.c));g.uniform3fv(u.BG,c3(C.g2));",
"var c3=function(h){return H2(h).map(function(v){return v/255})},us=px.concat([ps]).map(function(pr){var u={p:pr};g.useProgram(pr);['R','T','E','V','LA','Z','CA','CB','CC','BG','S0'].forEach(function(n){u[n]=g.getUniformLocation(pr,n)});\ng.uniform2f(u.R,w,h);g.uniform3fv(u.CA,c3(C.a));g.uniform3fv(u.CB,c3(C.b));g.uniform3fv(u.CC,c3(C.c));g.uniform3fv(u.BG,c3(C.g2));g.uniform1i(u.S0,0);return u});");
ed("d:fb(w/q/4|0,h/q/4|0)};\n","d:fb(w/q/4|0,h/q/4|0)};if(px.length){GL.F.e=fb(w,h);GL.F.f=fb(w,h)}\n");
ed("GL.g=g;GL.c=c;GL.u=u;","GL.g=g;GL.c=c;GL.u=us;");
ed("var g=G.g,u=G.u,F=G.F,","var g=G.g,F=G.F,");
ed("g.useProgram(P[0]);g.uniform1f(u.T,t);g.uniform1f(u.E,e);g.uniform1f(u.V,v);g.uniform1f(u.LA,la);g.uniform1f(u.Z,zm);to(F.s);tri();",
"G.u.forEach(function(u,i){var z=i===G.u.length-1;g.useProgram(u.p);g.uniform1f(u.T,t);g.uniform1f(u.E,e);g.uniform1f(u.V,v);g.uniform1f(u.LA,la);g.uniform1f(u.Z,zm);to(z?F.s:i%2?F.f:F.e);if(i)src(i%2?F.e:F.f,0);tri()});");
$s=~s/\n/\r\n/g if $c; open F,">:raw:encoding(UTF-8)",$ui; print F $s; close F; print "ok ",length($out),"\n";

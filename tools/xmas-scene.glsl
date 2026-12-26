float bx(vec2 p,vec2 b){vec2 d=abs(p)-b;return length(max(d,0.))+min(max(d.x,d.y),0.);}
vec3 lc(float h){return h<.45?vec3(1.,.72,.34):h<.65?vec3(1.,.16,.1):h<.8?vec3(.2,1.,.35):h<.92?vec3(.25,.55,1.):vec3(1.,.35,.75);}
// แถวต้นสนไกล: x ตัวต้น y หิมะบนกิ่ง
vec2 pines(vec2 uv,float sc,float base,float hh,float sd){vec2 o=vec2(0);float x=uv.x*sc+sd*7.3;
for(int j=-1;j<2;j++){float id=floor(x)+float(j),h=h21(vec2(id,sd));float H=hh*(.6+.55*h),t=(uv.y-base)/H;if(t<0.||t>1.)continue;float dx=(x-id-.5-(h-.5)*.7)/sc;
float tr=6.+floor(h*4.),f=fract(t*tr+.12*sin(dx*90.+h*40.));float w=(1.-t)*H*.3*(.55+.6*(1.-f))+.0035*(n2(vec2(dx*260.,uv.y*260.+h*50.))-.5);float m=ss(w+.0015,w-.0015,abs(dx));
float s=ss(.35,.95,f+.5*n2(uv*vec2(130.,90.)+h*9.)-.25)*(.6+.4*ss(.01,-.02,dx));if(m>.01){o.y=mix(o.y,s,m);o.x=max(o.x,m);}}return o;}
// กล่องของขวัญ
void gift(inout vec3 c,vec2 q,vec2 b,vec3 k,vec3 r){float d=bx(q,b);float m=ss(.0015,-.0015,d);if(m<=0.)return;vec3 g=k*(.55+.5*(q.y+b.y)/(2.*b.y))*(.8+.35*ss(b.x,-b.x,q.x));g*=.92+.08*sin(q.x*900.)*sin(q.y*900.);
g=mix(g,r*(.6+.6*ss(.006,0.,abs(q.x+.002))),ss(.0065,.005,abs(q.x)));g=mix(g,k*1.25,ss(.0015,0.,abs(q.y-b.y*.62))*.5);g*=1.-.55*ss(b.y*.62,b.y*.5,q.y)*ss(b.y*.2,b.y*.6,q.y);
float sn=ss(.0,.004,q.y-b.y+.006+.006*n2(vec2(q.x*120.,1.)));g=mix(g,vec3(.62,.72,.95)*.8,sn);c=mix(c,g,m);}
// ต้นคริสต์มาสใหญ่ q = จากโคนต้น
vec3 tree(vec2 q,vec3 col,float up){vec3 gl=vec3(0);
if(abs(q.x)<.4&&q.y>-.06&&q.y<.86){
float tk=ss(.002,-.002,abs(q.x)-.02)*step(-.03,q.y)*step(q.y,.12);col=mix(col,vec3(.09,.05,.03)*(.5+.9*n2(q*vec2(160.,14.))),tk);
for(int i=0;i<11;i++){float fi=float(i)/10.,s=1.-fi;float yl=mix(.04,.655,fi),ya=yl+mix(.2,.115,fi),w=mix(.285,.04,pow(fi,.88));
float sway=.0015*sin(T*.9+fi*5.)*fi;vec2 p=q-vec2(sway,0.);if(abs(p.x)>w*1.3||p.y>ya+.01||p.y<yl-.05)continue;
float a=p.x/w,sg=a*a*.045*(.35+s);
float tip=.5+.5*sin(a*w*88.+fi*17.);tip=tip*.6+.4*n2(vec2(p.x*70.,fi*31.));
float yb=yl+sg-tip*.026*(.45+s*.6)+.008*(n2(vec2(p.x*330.,fi*9.))-.5);
float k=clamp((ya-p.y)/(ya-yl),0.,1.4);float hw=w*(.1+.95*pow(k,.95))+.009*(n2(vec2(p.y*300.,fi*7.+sign(p.x)*3.))-.5);
float m=ss(-.0012,.0012,p.y-yb)*ss(.0012,-.0012,abs(p.x)-hw);
if(m>0.){float an=atan(p.x,ya-p.y+.02),r=length(vec2(p.x,ya-p.y));
float nd=n2(vec2(an*85.+r*40.,r*70.+fi*13.))*.55+n2(vec2(an*190.-r*90.,r*210.))*.45;float cl=fbm3(p*vec2(24.,34.)+fi*11.);
float lm=pow(clamp(k,0.,1.),1.7)*(.45+.75*cl);float sd=.62-.38*a;
vec3 g=mix(vec3(.004,.014,.012),mix(vec3(.02,.1,.055),vec3(.09,.24,.12),nd),lm*(.35+.9*nd))*(.55+sd);
g+=vec3(.30,.15,.05)*lm*nd*.32;
float sn=ss(.5,.66,cl*.62+tip*.16+nd*.2+k*.12-.02)*ss(.3,.75,k);vec3 sc=mix(vec3(.16,.24,.46),vec3(.75,.84,1.),clamp(sd*.6+cl*.5-.25+nd*.15,0.,1.));sc+=vec3(.25,.12,.03)*ss(.5,1.,k)*.6;
g=mix(g,sc,sn*.88);col=mix(col,g,m);}
// ลูกบอลแก้ว
float n=floor(w*17.)+1.,cw=2.*w/n,ci=floor((p.x+w)/cw),h=h21(vec2(ci,fi*50.+2.));vec2 oc=vec2(-w+(ci+.5+(h-.5)*.35)*cw,0.);float oa=oc.x/w;oc.y=yl+oa*oa*.045*(.35+s)+.034+.02*h;float rr=.0088+.0055*fract(h*17.);
if(h>.22&&abs(oa)<.68&&fi<.95){vec2 d=(p-oc)/rr;float l=length(d);if(l<1.15){float z=sqrt(max(0.,1.-l*l));vec3 N=vec3(d,z);vec3 bc=fract(h*7.)<.5?vec3(.75,.03,.035):fract(h*7.)<.82?vec3(.95,.56,.14):vec3(.62,.7,.85);
vec3 b=bc*(.12+.75*max(0.,dot(N,normalize(vec3(-.5,.6,.6)))));b+=bc*vec3(1.,.7,.4)*.5*pow(1.-z,2.);b+=vec3(1.,.95,.85)*pow(max(0.,dot(N,normalize(vec3(-.4,.55,.75)))),60.)*1.6;b+=vec3(1.,.6,.25)*pow(max(0.,dot(N,normalize(vec3(.5,-.35,.8)))),30.)*.5;b*=.75+.5*n2(N.xy*4.+h*9.);col=mix(col,b,ss(1.04,.94,l));}}
// สายไฟ
float ln_=floor(w*40.)+2.,lw=2.*w/ln_;for(int j=-1;j<2;j++){float li=floor((p.x+w)/lw)+float(j);if(li<0.||li>=ln_)continue;float lh=h21(vec2(li,fi*70.+5.));float lx=-w+(li+.5+(lh-.5)*.4)*lw,la=lx/w;float ly=yl+la*la*.045*(.35+s)+.012+.013*sin(li*1.35+fi*9.);
float d=length(p-vec2(lx,ly));float tw=(.45+.55*pow(.5+.5*sin(T*(1.2+lh*2.)+lh*50.),1.5))*ss(.15+fi*1.6,.55+fi*1.6,T);vec3 c=lc(fract(lh*13.));gl+=c*tw*(exp(-d*d*150000.)*2.6+exp(-d*165.)*.42+exp(-d*45.)*.07);gl+=vec3(1.,.9,.75)*exp(-d*d*400000.)*2.*tw;}
}
// ดาวยอดต้น
vec2 t=q-vec2(0.,.795);float an=atan(t.x,t.y),r=length(t);float sp=6.28318/5.,aa=abs(mod(an+sp*.5,sp)-sp*.5);float R1=.036,edge=r*cos(aa-.62832+.0)/.5;
float ra=R1*.42/ max(.12,cos(.62832-aa)*.42+sin(max(0.,.62832-aa))*1.0*.42/ .42*.55);
float on=ss(1.9,2.6,T);float fc=.55+.45*step(0.,sin(an*2.5*2.))*1.;vec3 sc=vec3(1.,.74,.28)*(.75+.55*fc);col=mix(col,sc,ss(.0015,-.0015,r-ra)*(.55+.45*on));gl+=vec3(1.,.72,.32)*on*(exp(-r*30.)*.75+exp(-r*8.)*.13+(exp(-abs(t.x)*420.-abs(t.y)*20.)+exp(-abs(t.y)*420.-abs(t.x)*20.))*.6)*(.85+.15*sin(T*2.3));
}
vec2 gc=(q-vec2(0.,.3))*vec2(1.25,.8);gl+=vec3(1.,.5,.2)*exp(-dot(gc,gc)*7.)*.12*ss(.2,2.4,T);return col+gl;}
// บ้านไม้ b = จากกลางฐานบ้าน
vec3 cabin(vec2 b,vec3 col){
vec2 sm=b-vec2(.1,.235);sm.x-=.05*sm.y+.5*sm.y*sm.y+.02*sin(sm.y*16.-T*.9);float sw=.012+.13*max(sm.y,0.);float sk=fbm(vec2(sm.x*14.,sm.y*9.-T*.35))*exp(-sm.x*sm.x/(sw*sw))*ss(0.,.02,sm.y)*ss(.3,.04,sm.y);col=mix(col,vec3(.32,.38,.55),sk*.75);
float ch=bx(b-vec2(.1,.19),vec2(.016,.045));vec2 br=vec2(b.x*90.+.5*mod(floor(b.y*130.),2.),b.y*130.);vec3 bk=vec3(.13,.07,.055)*(.6+.6*h21(floor(br)))*ss(.0,.14,fract(br.x))*ss(.0,.16,fract(br.y));col=mix(col,bk,ss(.001,-.001,ch));col=mix(col,vec3(.55,.66,.92),ss(.0015,-.0015,bx(b-vec2(.1,.238),vec2(.02,.0045))-.004));
float ax=abs(b.x),rl=.212-.78*ax;
float wall=ss(.0015,-.0015,max(ax-.15,b.y-rl))*step(-.02,b.y);if(wall>0.){float lg=b.y*62.,lf=fract(lg)-.5;vec3 w=vec3(.17,.09,.05)*(.35+.9*sqrt(max(0.,1.-3.6*lf*lf)))*(.65+.6*n2(vec2(b.x*26.,floor(lg)*7.))+.25*n2(vec2(b.x*150.,b.y*420.)));w*=.55+.6*ss(.2,.0,b.y);
w*=1.-.75*ss(.05,.0,rl-b.y);
float g=0.;for(int i=0;i<2;i++){vec2 d=b-vec2(i==0?-.092:.092,.066);g+=exp(-length(d)*24.);}w+=vec3(1.,.5,.16)*g*.24;col=mix(col,w,wall);}
for(int i=0;i<3;i++){vec2 c=i==0?vec2(-.092,.066):i==1?vec2(.092,.066):vec2(0.,.142);vec2 hs=i==2?vec2(.017,.018):vec2(.027,.028);vec2 d=b-c;float o=bx(d,hs+.005);col=mix(col,vec3(.2,.11,.06),ss(.001,-.001,o));float wi=ss(.001,-.001,bx(d,hs));
vec3 wc=vec3(1.,.56,.2)*(1.05+.35*n2(d*50.+3.)-.35*(d.y/hs.y)*.5)*(.93+.07*sin(T*5.+c.x*40.)*n2(vec2(T*3.,c.x*9.)));wc=mix(wc,vec3(.45,.12,.05),.75*ss(.35,.8,abs(d.x)/hs.x+.25*d.y/hs.y)*ss(-.2,.4,d.y/hs.y+.6));wc*=1.-.88*max(ss(.0022,.001,abs(d.x)),ss(.0022,.001,abs(d.y)));col=mix(col,wc,wi);
col=mix(col,vec3(.62,.72,.95),ss(.0015,-.0015,bx(d+vec2(0.,hs.y+.007),vec2(hs.x+.007,.002))-.0025));}
vec2 dr=b-vec2(0.,.043);col=mix(col,vec3(.21,.035,.03)*(.8+.4*n2(vec2(b.x*300.,b.y*20.)))*(.8+.35*step(.0,bx(dr,vec2(.017,.035)))),ss(.001,-.001,bx(dr,vec2(.024,.043))));
float wr=length(b-vec2(0.,.06));col=mix(col,vec3(.03,.13,.06)*(.6+n2(b*420.)),ss(.0035,.002,abs(wr-.0105)));col=mix(col,vec3(.8,.04,.03),ss(.004,.0025,length(b-vec2(0.,.0505))));
// หลังคาหิมะหนา
float ed=.2-ax,un=.006*fbm3(vec2(b.x*30.,2.));float rf=max(abs(b.y-rl-.014-un)-.017-.004*sin(b.x*40.),-ed);float rm=ss(.0015,-.0015,rf);vec3 rs=mix(vec3(.17,.25,.47),vec3(.72,.82,1.),ss(-.016,.014,b.y-rl-.012)*(.62+.38*ss(.06,-.1,b.x)));rs*=.9+.2*fbm3(b*60.);col=mix(col,rs,rm);
float ic=n2(vec2(b.x*170.,4.));float il=ss(.001,-.001,-(b.y-(rl-.004-.022*ic*ic*ic*1.5)))*step(b.y,rl)*step(ax,.2);col=mix(col,vec3(.5,.66,.95),il*.55);
float sl=ax*44.,si=floor(sl);for(int j=-1;j<2;j++){float k=si+float(j);if(k<0.||k>8.)continue;float lx=(k+.5)/44.;float hs=h21(vec2(k,sign(b.x)+3.));float d=length(vec2(ax-lx,b.y-(.212-.78*lx)+.009));float tw=.5+.5*sin(T*1.8+k*2.+sign(b.x));col+=lc(fract(hs*13.))*(.4+.6*tw)*(exp(-d*d*260000.)*2.2+exp(-d*190.)*.35);}
return col;}
vec3 scene(vec2 p,vec2 uv){
vec2 mo=vec2(-.2,.36);float md=length(uv-mo);
col=mix(vec3(.095,.14,.27),vec3(.008,.014,.045),ss(-.2,.45,uv.y));
vec2 s2=uv*85.;vec2 id=floor(s2);float sh=h21(id+5.);vec2 so=vec2(h21(id+1.),h21(id+2.))*.6-.3;col+=vec3(.85,.92,1.)*step(.955,sh)*exp(-dot(fract(s2)-.5-so,fract(s2)-.5-so)*140.)*(.35+.65*fract(sh*91.))*(.65+.35*sin(T*1.7+sh*900.))*ss(-.02,.3,uv.y);
col+=vec3(.5,.62,.95)*(exp(-md*3.2)*.17+exp(-md*11.)*.24);col=mix(col,vec3(.95,.97,1.)*(.92+.22*fbm((uv-mo)*32.)),ss(.0455,.0435,md));
float cd=fbm(uv*vec2(1.6,4.6)+vec2(T*.018,2.));col=mix(col,mix(vec3(.05,.075,.15),vec3(.42,.5,.72),exp(-md*4.5)),ss(.48,.86,cd)*.6*ss(-.12,.2,uv.y));
// ภูเขาหิมะ
float mr=.045+.17*fbm(vec2(uv.x*2.1+3.,1.))-.04+.03*sin(uv.x*4.+1.);float e1=fbm(vec2(uv.x*2.1+3.+.03,1.))-fbm(vec2(uv.x*2.1+3.,1.));float mt=ss(.002,-.002,uv.y-mr);float rk=fbm(vec2(uv.x*9.+uv.y*7.,uv.y*15.));vec3 mc=mix(vec3(.055,.085,.17),vec3(.33,.42,.66),clamp(.5-e1*9.+(rk-.5)*1.7,0.,1.));mc=mix(mc,vec3(.11,.16,.3),ss(mr,-.12,uv.y)*.85);col=mix(col,mc,mt);
// ป่าสนสามชั้น มีหมอกคั่น
vec2 f1=pines(uv,17.,-.15,.13,1.);col=mix(col,mix(vec3(.05,.085,.16),vec3(.22,.3,.5),f1.y*.8),f1.x);
col=mix(col,vec3(.13,.18,.32),.5*ss(.1,-.16,uv.y)*fbm3(vec2(uv.x*3.-T*.03,uv.y*9.)));
vec2 f2=pines(uv,9.5,-.185,.23,2.);col=mix(col,mix(vec3(.018,.036,.07),vec3(.26,.36,.6),f2.y*.8),f2.x);
// พื้นหิมะ
float gy=-.17+.028*sin(uv.x*2.6+.6)+.018*fbm3(vec2(uv.x*3.,3.));float g=gy-uv.y;
if(g>-.002){float z=.1/(max(g,0.)+.055);vec2 P=vec2(uv.x*z*2.4,z*3.4);float n0=fbm(P*1.35),nx=fbm(P*1.35+vec2(.06,0.)),ny=fbm(P*1.35+vec2(0.,.06));float li=clamp(.5+(n0-nx)*4.2+(ny-n0)*2.4,0.,1.);
vec3 sn=mix(vec3(.05,.085,.2),vec3(.36,.47,.76),li);sn*=.62+.45*ss(.34,.0,g);
vec2 w1=(uv-vec2(-.52,-.245))*vec2(1.,2.6);sn+=vec3(1.,.48,.15)*exp(-dot(w1,w1)*34.)*(.22+.5*li);
vec2 t1=(uv-tb+vec2(0.,.015))*vec2(1.,2.5);float tl=ss(.4,2.4,T);sn*=1.-.5*exp(-dot(t1,t1)*60.);sn+=(vec3(1.,.5,.2)*.55+.09*lc(n2(uv*vec2(9.,22.))))*exp(-dot(t1,t1)*9.)*(.1+.5*li)*tl;
vec2 q=uv*vec2(210.,300.);float gh=h21(floor(q)+7.);sn+=vec3(.85,.93,1.)*step(.985,gh)*exp(-dot(fract(q)-.5,fract(q)-.5)*16.)*pow(.5+.5*sin(T*2.2+gh*900.+uv.x*30.),6.)*1.3;
col=mix(col,sn,ss(-.0015,.0015,g));}
//#PASS
col=cabin((uv-vec2(-.505,-.205))*1.06,col);
// เนินหิมะบังโคนบ้าน
vec2 f3=pines(uv+vec2(.0,.0),5.2,-.235,.4,4.);float sd3=ss(-.72,-.8,uv.x)+ss(.76,.84,uv.x);col=mix(col,mix(vec3(.007,.02,.03),vec3(.34,.45,.7),f3.y*.8),f3.x*clamp(sd3,0.,1.));
float bk=-.206+.012*fbm3(vec2(uv.x*7.,8.));float bn=ss(.004,-.004,uv.y-bk)*ss(-.06,-.02,uv.y-bk)*ss(-.2,-.3,uv.x);col=mix(col,(vec3(.2,.27,.48)+vec3(.42,.2,.06)*exp(-pow((uv.x+.505)*6.,2.)))*(.75+.4*fbm3(uv*vec2(22.,50.))),bn*.96);
//#PASS
col=tree((uv-tb)*1.2,col,1.);
gift(col,uv-tb-vec2(-.115,-.012),vec2(.034,.026),vec3(.55,.025,.03),vec3(1.,.72,.25));gift(col,uv-tb-vec2(.1,-.008),vec2(.04,.03),vec3(.03,.24,.13),vec3(.9,.12,.08));gift(col,uv-tb-vec2(-.05,-.026),vec2(.026,.02),vec3(.75,.5,.18),vec3(.6,.03,.03));gift(col,uv-tb-vec2(.045,-.03),vec2(.022,.017),vec3(.12,.2,.5),vec3(.85,.88,.95));
float db=uv.y-(tb.y-.043+.012*fbm3(vec2(uv.x*16.,5.)));vec2 dt=(uv-tb)*vec2(1.,0.);col=mix(col,(vec3(.27,.35,.58)+vec3(.6,.28,.09)*ss(.4,2.4,T))*(.7+.5*fbm3(uv*vec2(30.,60.))),ss(.003,-.003,db)*ss(-.035,-.004,db)*exp(-dot(dt,dt)*28.)*.9);
// หิมะตกหลายระยะ รวมตัวเข้ากลางจอก่อนโลโก้ลง
//#PASS
float s3=ss(4.2,6.6,T);vec2 u=swirl(uv-vec2(0.,.08),s3*1.5+V*3.)+vec2(0.,.08);
for(int i=0;i<5;i++){float fi=float(i),sc=30.-fi*5.8;vec2 s=u*sc+vec2(T*(.35+.12*fi)+.5*sin(T*.5+fi*2.),T*(2.3-fi*.12));vec2 k=floor(s),f=fract(s)-.5;float h=h21(k+fi*17.);if(h<.27){vec2 o=(vec2(h21(k+1.),h21(k+2.))-.5)*.55+.1*vec2(sin(T*1.6+h*40.),0.);float r=(.055+.05*fract(h*31.))*(1.+fi*.22),sf=.45+fi*.12;float m=1.-ss(r*(1.-sf),r,length(f-o));vec3 wm=mix(vec3(.72,.82,1.),vec3(1.,.8,.55),exp(-dot(uv-tb-vec2(0.,.3),uv-tb-vec2(0.,.3))*9.));col+=wm*m*(.75-fi*.11);}}
vec4 b1=bok(u,2.6,vec2(T*.05,T*.24),.17,.35,.22,31.);col+=vec3(.7,.8,1.)*b1.w*.1;
col+=vec3(.55,.68,1.)*exp(-dot(p,p)*14.)*(.02+E*.2);return col;}

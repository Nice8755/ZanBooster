vec3 fwc(float h){return h<.3?vec3(1.,.28,.12):h<.55?vec3(1.,.75,.3):h<.72?vec3(1.,.42,.6):h<.86?vec3(.55,1.,.5):vec3(.6,.75,1.);}
vec4 burst(vec2 uv,vec2 c,float t0,float h,float N,float sz){float a=T-t0;if(a<-1.||a>3.4)return vec4(0);vec3 o=vec3(0);
if(a<0.){vec2 rp=c-vec2(.02*sin(h*9.),.55*(-a));vec2 d=uv-rp;float tl=max(0.,d.y)*0.;vec2 e=d*vec2(1.,.22);o+=vec3(1.,.75,.4)*(exp(-dot(d,d)*60000.)*1.5+exp(-dot(e,e)*9000.)*step(d.y,0.)*.5*ss(-.12,0.,d.y));return vec4(o,0.);}
vec2 d=uv-c;d.y+=.05*a*a;float r=length(d),an=atan(d.y,d.x);float sec=6.2832/N;float id=floor(an/sec);float hh=h21(vec2(id,h*7.));float ac=(id+.5)*sec+(hh-.5)*sec*.5;
float rr=sz*(.8+.3*hh)*(1.-exp(-a*2.4));vec2 dir=vec2(cos(ac),sin(ac));float al=dot(d,dir);float pr=abs(dot(d,vec2(-dir.y,dir.x)));
float fade=exp(-a*1.05)*(a>1.4?.6+.4*step(.5,h21(vec2(id,floor(T*18.)))):1.);vec3 cl=mix(fwc(h),vec3(1.,.95,.85),exp(-a*3.));
float hd=length(d-dir*rr);o+=cl*exp(-hd*hd*(9000./(1.+a)))*1.6*fade;
float tr=ss(rr*.45,rr,al)*step(al,rr);o+=cl*tr*exp(-pr*pr*(14000./(1.+a*.6)))*.55*fade*exp(-a*.6);
o+=cl*exp(-r*r*(30./(.15+sz)))*exp(-a*2.2)*.35;float fl=exp(-a*4.)*.6;return vec4(o,fl);}
vec4 hall(vec2 u,float xc,float w,float y0,float hh,float bh,vec3 lit){float q=abs(u.x-xc)/w;if(q>1.2)return vec4(0);float up=.03*pow(ss(.6,1.15,q),2.);float top=y0+hh*pow(max(1.-q,0.),1.6)*.85+hh*.15*step(q,.3)+up;float bot=y0-.016+up*1.3;
if(u.y<top&&u.y>bot&&q<1.15){float tile=.75+.25*abs(sin((u.x-xc)*260.));float rim=ss(bot+.008,bot,u.y);vec3 c=vec3(.05,.02,.022)*tile+lit*.9*(.5+.5*fbm(u*vec2(30.,6.)))+vec3(.9,.6,.3)*rim*.25;c+=vec3(1.,.7,.4)*.08*ss(top-.006,top,u.y);return vec4(c,1.);}
if(u.y<=bot&&u.y>y0-bh&&q<.8){float px=(u.x-xc)/w*5.;float pil=ss(.38,.43,abs(fract(px)-.5));vec3 c=mix(vec3(.05,.015,.015),vec3(.42,.05,.04),pil)*(.6+.4*fbm(u*20.));
float lat=1.-pil;float lw=ss(bot-.01,bot-.03,u.y)*ss(y0-bh,y0-bh+.02,u.y);vec2 g=fract(u*vec2(150.,150.));float gr=.55+.45*step(.25,min(g.x,g.y));float hh2=h21(vec2(floor(px),xc));c+=vec3(1.,.42,.14)*lat*lw*gr*(.35+.5*hh2)*(.9+.1*sin(T*4.+hh2*30.));
float sh=ss(bot,bot-.025,u.y);c*=.55+.45*sh;c+=lit*.3;return vec4(c,1.);}
return vec4(0);}
vec3 lant(vec2 u,vec2 c,float k,inout float m){float sw=.12*sin(T*1.1+k*2.3);vec2 d=u-c;d=mat2(cos(sw),-sin(sw),sin(sw),cos(sw))*d;vec2 e=d/vec2(.034,.028);float r=length(e);vec3 o=vec3(0);
if(r<1.){float z=sqrt(1.-r*r);float rib=.75+.25*abs(cos(e.x*4.7));o=mix(CC*.9,vec3(1.,.55,.25),pow(z,2.)*.8)*(.5+.9*z)*rib*1.6;m=1.;}
float cap=step(abs(d.x),.016)*step(abs(abs(d.y)-.03),.006);if(cap>0.){o=CB*.9*(.7+.3*d.x/.016);m=1.;}
float ts=exp(-d.x*d.x*12000.)*ss(-.035,-.045,d.y)*ss(-.1,-.06,d.y);o+=CB*.8*ts;m=max(m,ts*.9);
o+=vec3(1.,.35,.1)*exp(-dot(d,d)*160.)*.18;return o;}
vec3 scene(vec2 p,vec2 uv){
vec3 col=mix(vec3(.07,.018,.03),vec3(.012,.012,.035),ss(-.3,.5,uv.y));
vec2 s2=uv*85.;vec2 sid=floor(s2);float sh=h21(sid+5.);col+=vec3(1.,.9,.85)*step(.99,sh)*exp(-length(fract(s2)-.5)*12.)*(.5+.5*sin(T*2.+sh*50.))*ss(.05,.4,uv.y)*.7;
vec3 fw=vec3(0);float fl=0.;vec2 flp=vec2(0);
for(int i=0;i<7;i++){float fi=float(i);float h=h21(vec2(fi,3.7));vec2 c=vec2((h21(vec2(fi,1.3))-.5)*1.5,.18+.24*h21(vec2(fi,2.1)));float t0=.9+fi*1.05+.3*h;
vec4 b=burst(uv,c,t0,h,34.,.2+.08*h);vec4 b2=burst(uv,c,t0+.08,fract(h+.37),20.,.11+.04*h);fw+=b.rgb+b2.rgb*.8;fl+=b.a;flp+=c*b.a;}
flp/=max(fl,.001);
float sm=fbm(uv*vec2(2.5,3.)+vec2(T*.03,-T*.02));col+=mix(vec3(.25,.08,.06),vec3(.6,.35,.2),fl)*sm*sm*(.15+fl*.9)*ss(-.1,.5,uv.y);
col+=fw;
for(int i=0;i<2;i++){float fi=float(i);vec2 q=uv*(9.+fi*6.)+vec2(fi*3.,-T*(.12+fi*.05));vec2 id=floor(q),g=fract(q)-.5;float h=h21(id+fi*11.);if(h<.16){vec2 o=(vec2(h21(id+1.),h21(id+2.))-.5)*.5+vec2(.05*sin(T*.7+h*30.),0.);vec2 d=(g-o)*vec2(1.,.8);float k=1.-fi*.35;col+=vec3(1.,.5,.15)*(exp(-dot(d,d)*(900.+fi*600.))*1.1+exp(-dot(d,d)*40.)*.08)*k*(.8+.2*sin(T*5.+h*40.))*ss(-.15,.2,uv.y);}}
float hz=-.22+.04*fbm3(vec2(uv.x*3.,2.));col=mix(col,vec3(.03,.012,.02)+vec3(.5,.15,.08)*.05*fl,ss(hz+.003,hz-.003,uv.y)*.9);
vec3 lit=vec3(.9,.45,.25)*.06+vec3(.9,.7,.5)*fl*.18;
vec4 bd=vec4(0);
vec4 h1=hall(uv,-.66,.3,-.24,.06,.2,lit);vec4 h2=hall(uv,-.66,.22,-.13,.05,.09,lit);vec4 h3=hall(uv,-.66,.15,-.03,.045,.08,lit);
vec4 h4=hall(uv,.7,.34,-.26,.07,.2,lit);vec4 h5=hall(uv,.7,.22,-.14,.05,.1,lit);vec4 h6=hall(uv,0.,.5,-.33,.05,.1,lit);
bd=h6;bd=mix(bd,h1,h1.a);bd=mix(bd,h4,h4.a);bd=mix(bd,h2,h2.a);bd=mix(bd,h5,h5.a);bd=mix(bd,h3,h3.a);col=mix(col,bd.rgb,bd.a);

float gy=-.38;if(uv.y<gy+.02){float gm=ss(gy+.02,gy-.01,uv.y);col=mix(col,vec3(.03,.012,.015)+vec3(.9,.35,.15)*.12*exp(-(gy-uv.y)*6.)*fbm(uv*vec2(6.,20.))+fw*.15,gm);}
float lm=0.;vec3 lc=vec3(0);
for(int j=0;j<2;j++){float sd=j==0?-1.:1.;for(int i=0;i<4;i++){float fi=float(i);float tt=fi/3.;float x=sd*(1.02-fi*.2);float y=.47-.1*sin(tt*3.1416*.9+.2);float m=0.;vec2 lp=vec2(x,y-.07);vec3 o=lant((uv-lp)/1.35+lp,lp,fi+sd*3.,m);lc=mix(lc,o,m);lm=max(lm,m);col+=vec3(1.,.3,.1)*exp(-length(uv-lp)*7.)*.07;
}
}
col=mix(col,lc,lm);
vec2 u=swirl(uv-vec2(0,.08),V*3.)+vec2(0,.08);for(int i=0;i<2;i++){float fi=float(i);vec2 ps=u*(16.+fi*9.)+vec2(T*.05,T*(.18+fi*.08));vec2 id2=floor(ps),g=fract(ps)-.5;float hh=h21(id2+fi*5.+70.);if(hh<.12){vec2 o=(vec2(h21(id2+1.),h21(id2+2.))-.5)*.6;float e=exp(-dot(g-o,g-o)*500.);col+=CB*e*.6*(.5+.5*sin(T*4.+hh*40.));}}
col+=mix(CB,vec3(1),.4)*exp(-dot(p,p)*12.)*(.05+E*.3);return col;}

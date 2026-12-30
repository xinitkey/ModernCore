// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::gfx {
#if !defined(MC_HAS_PRECOMPILED_SHADERS)
static const char kSkyHlsl[] = R"HLSL(
cbuffer SkyFrame : register(b11) {
	float4 rayStart;
	float4 rayStepX;
	float4 rayStepY;
	float4 heading;
};

float2 spin(float2 p, float a)
{
	float s = sin(a), c = cos(a);
	return float2(c*p.x-s*p.y, s*p.x+c*p.y);
}
float hash21(float2 p)
{
	float3 q = frac(float3(p.x,p.y,p.x) * float3(.1031,.1030,.0973));
	q += dot(q, q.yzx + 33.33);
	return frac((q.x+q.y)*q.z);
}
float grain(float2 p)
{
	float2 cell = floor(p), f = frac(p);
	f *= f*(3.0-2.0*f);
	return lerp(lerp(hash21(cell), hash21(cell+float2(1,0)), f.x),
	            lerp(hash21(cell+float2(0,1)),hash21(cell+float2(1,1)),f.x),f.y);
}
float fractal(float2 p)
{
	float total = 0.0, weight = .515;
	[unroll] for (int i=0; i<5; i++) {
		total += weight * grain(p);
		p = float2(1.64*p.x-1.23*p.y, 1.23*p.x+1.64*p.y)+7.8;
		weight *= .5;
	}
	return total;
}
float bell(float a, float falloff) { return exp2(-falloff*abs(a)); }
float soft(float d) { return 1.0-smoothstep(-.002,.002,d); }
float wire(float d) { return bell(d,430.0)+.23*bell(d,64.0); }
float ellipse(float2 p, float2 r) { return (length(p/r)-1.0)*min(r.x,r.y); }
float flare(float2 p)
{
	float2 a = abs(p);
	return bell(length(p),42.0)+.65*bell(min(a.x,a.y),510.0)*bell(max(a.x,a.y),22.0);
}
float stars(float2 p, float time)
{
	float2 i = floor(p);
	float n = hash21(i);
	float2 v = frac(p) - .2 - .6*float2(frac(71.0*n),frac(529.0*n));
	float d = dot(v,v);
	float b = .65+.35*sin(time*(.8+n*2.2)+61.0*n);
	return b*smoothstep(.68,.98,n)*(exp2(-470.0*d)+.16*exp2(-38.0*d));
}

// One sky sphere keeps the clouds continuous when the camera crosses north or the zenith.
float3 atmosphere(float3 dir, float t, int id)
{
	float2 dome = dir.xy / (1.0+max(dir.z,0.0));
	float2 uv = spin(dome,.73*id)*(4.0+.34*id) + float2(.047*t,.008*t) + float2(2.37*id,-1.47*id);
	float v = fractal(uv);
	float n = fractal(uv*2.08 + float2(v*2.2, v-t*.04));
	float wisps = grain(uv*29.0+float2(1.8*n,t*.23));
	float h = saturate(dir.z);
	float3 zen = float3(.075,.035,.23), horizon = float3(1,.41,.29), edge = float3(1,.83,.60);
	if (id==2) { zen=float3(.12,.02,.38); horizon=float3(.25,.76,1); edge=float3(1,.53,.98); }
	if (id==3) { zen=float3(.015,.15,.20); horizon=float3(.26,.97,.77); edge=float3(1,.93,.56); }
	if (id==4) { zen=float3(.04,.022,.09); horizon=float3(1,.22,.06); edge=float3(1,.67,.24); }
	if (id==5) { zen=float3(.095,.044,.19); horizon=float3(1,.68,.37); edge=float3(1,.96,.74); }
	if (id==6) { zen=float3(.014,.009,.09); horizon=float3(.18,.35,.57); edge=float3(.2,.8,.85); }
	if (id==7) { zen=float3(.02,.014,.13); horizon=float3(.85,.24,.56); edge=float3(.44,.56,1); }
	if (id==8) { zen=float3(.17,.015,.26); horizon=float3(.99,.32,.67); edge=float3(.4,1,.97); }
	if (id==9) { zen=float3(.085,.01,.065); horizon=float3(1,.135,.1); edge=float3(1,.69,.28); }
	if (id==10) { zen=float3(.005,.019,.135); horizon=float3(.11,.61,.89); edge=float3(.88,.4,1); }
	float3 col = lerp(horizon,zen,sqrt(h));
	float cloud = .6*v+.4*n-.11*h+.017*(wisps-.5);
	float rim = bell(cloud-.5,48.0);
	float3 lit = lerp(edge,zen,.32+.63*smoothstep(.49,.73,cloud));
	float opacity = (id==6 || id==7 || id==10) ? .40 : .84;
	col = lerp(col,lit,opacity*smoothstep(.40,.57,cloud));
	col += opacity*edge*(.29*rim+.17*n*n);
	col += (.18+.82*h)*(stars(dome*105.0,t)+.77*stars(dome*49.0+91.0,t));
	return lerp(horizon,col,smoothstep(-.04,.12,dir.z));
}

float3 moth(float2 p, float t, float3 col)
{
	p = spin(p-float2(.05*sin(t*.54),.045*sin(t*1.4)),.12*sin(t*.71));
	float2 q = float2(abs(p.x),p.y);
	float2 w = q;
	w.x /= .79+.21*cos(t*2.35);
	w.y += w.x*(.075*sin(t*2.35)-.035);
	float angle = atan2(w.y,w.x+.0001);
	float upper = ellipse(spin(w-float2(.358,.157),-.43),float2(.394,.185));
	float lower = ellipse(spin(w-float2(.258,-.135),.43),float2(.263,.162));
	float d = min(upper, lower)+.006*sin(29.0*angle);
	float r = length(w);
	float veins = pow(abs(cos(13.0*angle+.85*sin(8.0*r))),14.0);
	float shine = .5+.5*cos(13.0*r+4.0*angle-2.0*t);
	float3 gold = float3(1,.69,.27);
	float3 wing = lerp(float3(.025,.038,.118),float3(.10,.91,.94),shine*.78+.12);
	wing = lerp(wing,float3(.63,.14,.64),smoothstep(.2,.65,r)*.58);
	wing *= (.47+.53*smoothstep(.0,.18,r))*(.83+.17*cos(118.0*angle));
	wing = lerp(wing,float3(.025,.014,.07),.82*veins+.16);
	wing += gold*(wire(d+.036)+.28*wire(d+.052));
	float spot = min(length(w-float2(.54,.218))-.067,length(w-float2(.315,-.173))-.051);
	wing = lerp(wing,float3(.016,.004,.074),soft(spot));
	wing += gold*(wire(spot)*1.7+wire(spot+.017)) + float3(.08,.8,1)*bell(spot+.055,86.0);
	col = lerp(col,wing,soft(d));
	col += gold*(1.3*wire(d)+.1*bell(d,17.0));
	float body = min(ellipse(q,float2(.025,.20)),length(q-float2(0,.18))-.035);
	col = lerp(col,float3(.06,.012,.1)+gold*.34*bell(q.x,180.0),soft(body));
	col += gold*(wire(body)+wire(q.x-.02-2.7*(q.y-.19)*(q.y-.19))*smoothstep(.19,.22,q.y)*soft(q.y-.40));
	return col;
}

float segment(float2 p, float2 a, float2 b)
{
	float2 v=b-a;
	return length(p-a-v*saturate(dot(p-a,v)/max(dot(v,v),.00001)));
}
float2 projectBox(float3 v, float t)
{
	v.xz=spin(v.xz,.53*t);
	v.yz=spin(v.yz,.35*t+.4);
	return v.xy/(2.85+v.z);
}
float3 prism(float2 p,float t,float3 col)
{
	p=spin(p,.14*t)*1.24;
	float d=4.0;
	[unroll] for(int i=0;i<8;++i) {
		float3 v=float3(i&1,(i>>1)&1,(i>>2)&1)*2.0-1.0;
		float2 a=projectBox(v,t);
		if ((i&1)==0) d=min(d,segment(p,a,projectBox(v*float3(-1,1,1),t)));
		if ((i&2)==0) d=min(d,segment(p,a,projectBox(v*float3(1,-1,1),t)));
		if ((i&4)==0) d=min(d,segment(p,a,projectBox(v*float3(1,1,-1),t)));
		d=min(d,segment(p,a,.44*a));
		col+=float3(.5,.85,1)*flare(p-a);
	}
	float a=atan2(p.y,p.x+.00001),r=length(p);
	float k=sin(6.0*a+1.4*t);
	col+=float3(.35,.85,1.0)*(1.1*wire(d)+.13*bell(d,25.0));
	col+=float3(1,.59,.98)*(wire(r-.61)*(.57+.39*k)+.6*wire(r-.125-.035*k)+1.75*flare(p));
	return col;
}

float3 dragon(float2 p,float t,float3 col)
{
	float3 jade=float3(.14,1,.77),lit=float3(1,.83,.31);
	p*=1.1;
	float x=p.x+.17*sin(.62*t);
	float a=5.2*x-1.25*t;
	float y=p.y-.18*sin(a)-.085*sin(2.2*x+.68*t);
	float thick=.095+.028*cos(a+.8);
	float u=y/thick;
	float row=floor(u*4.0);
	float2 cell=frac(float2(x*24.0+.5*row+t*.44,u*4.0))-.5;
	float scale=length(cell*float2(.84,1.0));
	float lamella=.5+.5*sin(24.0*x+3.8*u-1.65*t);
	float fins=abs(frac(x*16.0+t*.39)-.5)*2.0;
	float ridge=y-thick-.075*fins*fins;
	float3 body=lerp(float3(.004,.045,.10),jade,saturate(.31+.44*u+.13*lamella-.19*scale));
	body+=lit*.64*wire(y+.57*thick)+jade*.49*bell(scale-.38,37.0)+float3(.12,.09,.04)*lamella;
	float tail=smoothstep(-1.10,-.87,x)*soft(x-.47);
	col=lerp(col,float3(.025,.35,.30)+lit*wire(ridge),tail*soft(ridge)*soft(-y));
	col=lerp(col,body,tail*soft(abs(y)-thick));
	col+=tail*(lit*wire(abs(y)-thick)+jade*.4*wire(ridge));
	float b=5.2*.435-1.25*t;
	float2 h=float2(x-.435,p.y-.18*sin(b)-.085*sin(.957+.68*t));
	h=spin(h,-.38*cos(b));
	float horn=min(segment(h,float2(.01,.075),float2(-.16,.27)),segment(h,float2(-.09,.19),float2(-.2,.19)));
	horn=min(horn,segment(h,float2(-.075,.166),float2(-.075,.268)));
	horn=min(horn,segment(h,float2(.048,.083),float2(-.031,.229)));
	[unroll] for(int i=0;i<6;++i) {
		float2 tuft=spin(h+float2(.127,.078-.038*i),-.38+.16*i);
		float w=.009+.023*smoothstep(-.2,.0,tuft.x);
		float crest=ellipse(tuft-float2(.0,.023*sin(19.0*tuft.x+t*2.0)),float2(.17,w));
		col=lerp(col,float3(.012,.34,.33)+.42*jade*bell(crest,150.0),soft(crest));
		col+=.5*lit*wire(crest);
	}
	col+=lit*(wire(horn)+.38*bell(horn,45.0));
	float head=min(ellipse(h,float2(.15,.12)),ellipse(h-float2(.139,-.024),float2(.108,.062)));
	col=lerp(col,float3(.01,.125,.13)+jade*.37*saturate(h.y*8.0+.44),soft(head));
	float2 eyePos=spin(h-float2(.064,.044),.27);
	float d=ellipse(eyePos,float2(.040,.015));
	col=lerp(col,lit*1.34,soft(d));
	col+=lit*(.75*wire(head)+wire(d)+.44*flare(eyePos));
	col*=1.0-.93*soft(ellipse(eyePos,float2(.004,.014)));
	float mouth=segment(h,float2(.08,-.048),float2(.25,-.038));
	col=lerp(col,float3(.02,.028,.059),soft(mouth-.006));
	col+=.83*lit*wire(mouth-.008);
	col+=.6*lit*wire(length(h-float2(.20,.006))-.009);
	float jaw=ellipse(spin(h-float2(.142,-.095),.18),float2(.088,.026));
	col=lerp(col,.3*jade,soft(jaw));
	col+=lit*wire(jaw);
	col+=lit*wire(segment(h,float2(.21,-.046),float2(.201,-.084)));
	float whisker=h.y+.042+.13*sin(12.0*h.x+.7*sin(t));
	col+=lit*wire(whisker)*smoothstep(.16,.25,h.x)*soft(h.x-.53);
	col+=.85*lit*wire(h.y-.20*sin(9.8*(h.x-.193)-.4*sin(t)))*smoothstep(.19,.22,h.x)*soft(h.x-.61);
	return col;
}

float3 eclipse(float2 p,float t,float3 col)
{
	float r=length(p),a=atan2(p.y,p.x+.00001);
	float d=r-.308-.009*sin(.5*t);
	float3 fire=float3(1,.41,.075);
	float rays=fractal(spin(normalize(p+float2(.00001,.00002)),t*.09)*6.0-r*2.2);
	col+=fire*(.66+1.7*rays*rays)*bell(d,9.5);
	col=lerp(col,float3(.026,.012,.06)+.2*fire*bell(d,45.0),soft(d));
	col+=fire*2.3*(wire(d)+bell(d,85.0)*(.44+rays));
	col+=float3(1,.9,.6)*flare(p-.308*float2(cos(t*.46),sin(t*.46)))*2.4;
	col+=fire*(.17+.22*sin(a*8.0-t))*wire(r-.46);
	return col;
}

float3 armillary(float2 p,float t,float3 col)
{
	p*=1.23;
	float r=length(p), a=atan2(p.y,p.x+.00001);
	float3 gold=float3(1,.72,.245);
	float dial=wire(r-.423)+wire(r-.46)+.6*wire(r-.492)+.65*wire(r-.275);
	float tick=abs(sin(30.0*(a+t*.105)));
	float major=pow(abs(cos(6.0*(a+t*.105))),24.0);
	dial+=soft(.424-r)*soft(r-.441-.019*major)*(1.0-smoothstep(.035,.16,tick));
	col=lerp(col,float3(.066,.045,.11),.47*soft(r-.49));
	col+=gold*(dial+wire(length(p)-.095));
	[unroll] for (int i=0;i<3;++i) {
		float b=t*(.115+.035*i)+2.0944*i;
		float2 q=spin(p,b);
		float k=.105+.055*cos(t*.47+i);
		float2 orb=float2(.68*cos(t*.82+i*2.094),k*sin(t*.82+i*2.094));
		col+=lerp(gold,float3(.4,.95,1),.36*i)*(wire(ellipse(q,float2(.68,k)))+.58*wire(length(q-orb)-.023)+1.8*flare(q-orb));
	}
	col+=float3(1,.92,.69)*(flare(p)*1.9+bell(r,8.0)*.73);
	return col;
}

float3 aurora(float3 d,float2 p,float t,float3 col)
{
	float2 sky=d.xy/(1.0+max(d.z,0.0));
	[unroll] for(int i=0;i<3;++i) {
		float2 q=spin(sky,.56*i-.53);
		float x=q.x+.064*t+.31*i;
		float wav=.19*sin(7.0*x+.35*t)+.07*sin(16.0*x-.3*t)+.024*sin(36.0*x);
		float y=q.y-.64+.28*i+wav;
		float beam=.45+.55*grain(float2(x*93.0,t*.27));
		float curtain=exp2(-abs(y)*9.0)*smoothstep(-.015,.052,y);
		float3 light=lerp(float3(.045,1,.55),float3(.45,.21,1),saturate(y*5.2+.23*i));
		col+=light*(.83*beam*curtain+.27*bell(y,116.0));
	}
	[unroll] for (int j=0;j<4;++j) {
		float k=frac(.22*t+.27*j);
		float2 m=spin(p-float2(.84-1.8*k,.51-.72*k-.11*j+.12*sin(19.0*j)),-.38);
		col+=float3(.76,.92,1)*sin(3.14159*k)*(1.7*flare(m)+wire(m.y)*bell(m.x,13.0)*smoothstep(-.01,.009,m.x));
	}
	return col;
}

float3 saturn(float2 p,float t,float3 col)
{
	float2 q=spin(p,.31+.09*sin(.36*t));
	float r=length(q),rad=.32;
	float3 haze=float3(1,.48,.86);
	float z=sqrt(saturate(1.0-dot(q,q)/(rad*rad)));
	float3 n=float3(q/rad,z);
	float light=saturate(dot(n,float3(-.78,.44,.44)));
	float v=grain(float2(n.x*1.1+.17*t,n.y*16.0));
	float lat=n.y+.1*z+.047*v;
	float bands=.5+.23*sin(lat*24.0)+.16*sin(lat*67.0)+.1*sin(lat*148.0);
	float3 planet=lerp(float3(.25,.10,.40),float3(1,.78,.59),bands)*(.23+.95*light);
	float rr=length(q*float2(1,4.8));
	planet*=1.0-.47*soft(abs(q.y+.09*z)-.027)*light;
	planet+=float3(.43,.82,1)*pow(1.0-z,3.0)*(.33+light);
	col+=haze*.52*bell(r-rad,25.0);
	col=lerp(col,planet,soft(r-rad));
	float rings=soft(.408-rr)*soft(rr-.757)*(1.0-.94*soft(abs(rr-.56)-.014))*(.61+.18*sin(191.0*rr)+.11*sin(490.0*rr));
	float3 ice=lerp(float3(.1,.21,.54),float3(1,.76,.68),.5+.5*sin(32.0*rr));
	float vis=saturate(soft(q.y)+soft(rad-r));
	col=lerp(col,ice,vis*rings);
	col+=vis*(.75*wire(rr-.74)+.44*wire(rr-.421))*float3(.74,.88,1);
	float2 moon=p-float2(.66*cos(t*.23),.36*sin(t*.23));
	col=lerp(col,float3(.22,.10,.43)+haze*saturate(.5-moon.x*9.0+moon.y*7.0),soft(length(moon)-.052));
	return col+.6*haze*wire(length(moon)-.052);
}

float3 lotus(float2 p,float t,float3 col)
{
	p*=1.21;
	float r=length(p),a=atan2(p.y,p.x+.00001);
	[unroll] for(int i=0;i<4;++i) {
		float f=float(i), turns=7.0+3.0*f;
		float phase=turns*(a+t*(.10-.063*f)+.58*r);
		float axis=abs(frac(phase*.15915494+.5)-.5)*2.0;
		float size=(.62-.127*f)*(.92+.08*sin(t*1.36+f));
		float shape=abs(r/size-.56)+.58*axis-.49;
		float3 tint=.57+.41*cos(float3(1.1,3.4,5.8)+.9*f+3.2*r+.36*t);
		float face=.42+.43*smoothstep(-.05,.05,sin(phase))+.13*cos(19.0*r);
		col=lerp(col,face*tint,.89*soft(shape));
		col+=(.43+.54*tint)*(.78*wire(shape*.26)+.45*wire(shape*.26+.021));
	}
	return col+float3(1,.81,.45)*1.66*flare(p);
}

float3 eye(float2 p,float t,float3 col)
{
	float blink=pow(saturate(cos(.96*t+2.0)),46.0);
	p.y/=(1.0-.93*blink);
	float lid=abs(p.y)-.264+.64*p.x*p.x;
	float3 sun=float3(1,.36,.065);
	float2 iris=p-float2(.073*sin(.91*t),.032*cos(.73*t));
	float r=length(iris);
	float a=atan2(iris.y,iris.x+.00001);
	float fire=grain(float2(39.0*sin(a),12.0*cos(a)+6.0*r-.72*t));
	float threads=pow(abs(sin(121.0*a+2.0*sin(20.0*r-t))),4.0);
	float3 core=sun*(.45+fire+.44*threads)+float3(.96,.65,.17)*bell(r-.142,21.0);
	float3 veins=float3(1,.34,.07)*(.42+.46*fire+.27*threads+.18*sin(85.0*a+4.0*r-t));
	core=lerp(core,veins,smoothstep(.20,.263,r));
	core+=float3(.93,.38,.06)*wire(r-.227);
	float slit=abs(iris.x)-(.049+.011*sin(1.6*t))+1.45*iris.y*iris.y;
	core=lerp(core,float3(.048,.006,.045),soft(slit));
	core+=sun*wire(slit)+float3(1,.85,.69)*1.6*flare(iris-float2(-.059,.09));
	col+=sun*(.74*bell(lid,17.0)+.38*wire(lid-.067));
	return lerp(col,core,soft(lid))+sun*wire(lid);
}

float3 jelly(float2 p,float t,float3 col)
{
	p*=1.17;
	[unroll] for(int j=0;j<8;++j) {
		float seed=hash21(float2(float(j),31.0));
		float2 b=p-float2((j%2==0?-1.0:1.0)*(.46+.47*seed)+.025*sin(t*2.0+5.0*j),frac(t*.105+seed)*1.6-.8);
		float size=.009+.018*seed;
		col+=float3(.22,.72,1)*(.38*wire(length(b)-size)+.5*flare(b-size*float2(-.67,.67)));
	}
	p.y-=.06*sin(t*1.34);
	p.x+=.071*sin(1.01*t+3.3*p.y);
	float phase=t*1.84;
	float2 q=float2(p.x/(1.0+.11*sin(phase)),p.y-.126);
	float3 ice=float3(.25,.91,1),pink=float3(1,.31,.83);
	[unroll] for(int i=0;i<9;++i) {
		float x=float(i)*.048-.192;
		float h=-q.y;
		float dx=q.x-x-(.018+.09*saturate(h))*sin(13.0*h-phase+.97*i)-.04*h*sin(28.0*h-phase);
		float glow=.52+.48*cos(44.0*h-3.3*t+.72*i);
		col+=lerp(ice,pink,glow)*(.18+.70*glow)*wire(dx)*smoothstep(-.05,.028,h)*soft(h-.5-.095*cos(2.0*i));
	}
	float cap=ellipse(q,float2(.32,.277));
	float rim=q.y+.018*cos(67.0*q.x+t);
	float d=max(cap,-rim);
	float rib=abs(sin(11.0*atan2(q.x,q.y+.02)+.46*sin(phase)));
	float3 shell=lerp(ice,pink,saturate(.39+q.y+.16*sin(38.0*q.y+phase)));
	col=lerp(col,shell*(.53+.22*rib+.24*cos(37.0*cap-2.4*t)),soft(d)*.85);
	col+=shell*(wire(d)+.39*bell(d,24.0)+.29*soft(d)*bell(rib,9.0));
	return col;
}

float3 scene(float3 dir, float2 facing, float t, int id)
{
	float3 col=atmosphere(dir,t,id);
	float f=dot(dir.xy,facing);
	float side=dot(dir.xy,float2(facing.y,-facing.x));
	float z=f*.88295+dir.z*.46947;
	float2 p=float2(side,dir.z*.88295-f*.46947)/max(z,.10);
	if (id==6) return aurora(dir,p,t,col);
	if (z<.52) return col;
	float3 base=col;
	[branch] if (id==1) col=moth(p,t,col);
	else if (id==2) col=prism(p,t,col);
	else if (id==3) col=dragon(p,t,col);
	else if (id==4) col=eclipse(p,t,col);
	else if (id==5) col=armillary(p,t,col);
	else if (id==7) col=saturn(p,t,col);
	else if (id==8) col=lotus(p,t,col);
	else if (id==9) col=eye(p,t,col);
	else if (id==10) col=jelly(p,t,col);
	return lerp(base,col,smoothstep(.52,.76,z));
}

[earlydepthstencil]
float4 PsSky(float4 pos : SV_POSITION) : SV_TARGET
{
	float3 dir=normalize(rayStart.xyz+pos.x*rayStepX.xyz+pos.y*rayStepY.xyz);
	float opacity=smoothstep(-.04,.115,dir.z)*smoothstep(.0,.48,rayStart.w);
	float3 rgb=scene(dir,heading.xy,rayStart.w,int(rayStepX.w));
	return float4(saturate(rgb),opacity);
}
)HLSL";
#else
static const char kSkyHlsl[] = "";
#endif
} // namespace mc::gfx

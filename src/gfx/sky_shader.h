// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include "../core/sky.h"

#include <string>

namespace mc::gfx {

// Keep the separate raw strings below the MSVC literal limit. Shader generation,
// runtime fallback and the reflection tests all assemble this exact source.
inline std::string SkySource()
{
	std::string src;
	src.reserve(49152);
	src += R"HLSL(
cbuffer SkyFrame : register(b11) {
	float4 rayStart;
	float4 rayStepX;
	float4 rayStepY;
	float4 heading;
};
Texture3D<float4> skyVolume : register(t0);
Texture2D<float4> skyDragon : register(t1);
SamplerState skySampler : register(s0);

float4 field(float3 q) { return skyVolume.SampleLevel(skySampler,q,0.0); }
float sq(float x) { return x*x; }
float bell(float x,float rate) { return exp2(-abs(x)*rate); }
float disk(float d) { return 1.0-smoothstep(-.00145,.00145,d); }
float band(float d,float halfWidth) { return disk(abs(d)-halfWidth); }
float2 spin(float2 p,float a)
{
	float c=cos(a),s=sin(a);
	return float2(c*p.x-s*p.y,s*p.x+c*p.y);
}
float hash21(float2 p)
{
	float3 q=frac(float3(p.x,p.y,p.x)*float3(.1031,.1030,.0973));
	q+=dot(q,q.yzx+33.33);
	return frac((q.x+q.y)*q.z);
}
float segment(float2 p,float2 a,float2 b)
{
	float2 v=b-a;
	return length(p-a-v*saturate(dot(p-a,v)/max(dot(v,v),.000001)));
}
float ellipse(float2 p,float2 r) { return (length(p/r)-1.0)*min(r.x,r.y); }
float sparkle(float2 p)
{
	float d=dot(p,p);
	return .76*exp2(-d*13500.)+.19*bell(sqrt(d),38.)+
	       .35*bell(min(abs(p.x),abs(p.y)),730.)*bell(max(abs(p.x),abs(p.y)),37.);
}
float3 stars(float2 p,float t)
{
	float2 g=floor(p);
	float h=hash21(g);
	float2 u=frac(p)-.12-.76*frac(float2(71.,529.)*h);
	float s=dot(u,u);
	float b=.82+.18*sin(t*(.8+h*1.4)+h*41.);
	float3 temp=lerp(float3(.48,.72,1.),float3(1.,.76,.55),frac(h*31.3));
	return temp*b*smoothstep(.71,1.,h)*(exp2(-s*540.)+.14*exp2(-s*42.));
}
float3 palette(float hue)
{
	return .53+.47*cos(float3(0,4.18879,2.0944)+hue);
}
float3 bronze(float n,float light,float patina)
{
	float rim=pow(saturate(1.-abs(n)),.5);
	float spec=bell(n-light,12.)+.35*bell(n+.38,7.);
	float3 base=lerp(float3(.18,.061,.028),float3(.95,.56,.19),saturate(.5+.45*n+.15*light));
	return base*(.92+.16*patina)+float3(1.,.89,.62)*(.78*spec+.3*rim);
}
float3 starCloud(float3 d,float t)
{
	float2 uv=d.xy/(1.+max(d.z,0.));
	float3 v=float3(uv*1.55,1.43);
	float4 a=field(v);
	float dust=field(v*3.8+a.r*.28).r;
	float b=d.x*.78+d.y*.35-d.z*.48+.05+.17*(a.g-.5);
	float strip=exp2(-7.0*abs(b));
	float3 galaxy=lerp(float3(.07,.17,.44),float3(.92,.52,.36),saturate(dust+.26*a.g-.2));
	galaxy*=strip*smoothstep(.25,.76,a.r*.5+dust*.5);
	galaxy*=.95-.87*bell(b+.029+dust*.067,21.);
	return galaxy+stars(uv*50.,t)*.88+stars(uv*103.+5.,t)*.46+stars(uv*172.-2.,t)*(.16+strip*.34);
}

struct Air {
	float3 zenith;
	float3 horizon;
	float3 sun;
	float3 shade;
	float3 light;
	float night;
};
Air skyAir(int id,float2 facing)
{
	Air a;
	a.zenith=float3(.095,.22,.43);
	a.horizon=float3(1.,.64,.41);
	a.light=float3(1.,.74,.51);
	a.shade=float3(.19,.14,.26);
	a.night=.09;
	float2 sunDir=spin(facing,.62);
	float altitude=.2;
	if(id==2) {
		a.zenith=float3(.066,.055,.24); a.horizon=float3(.85,.45,.74);
		a.shade=float3(.09,.053,.21); a.light=float3(.56,.78,1.); a.night=.52;
		sunDir=spin(facing,-.74); altitude=.34;
	} else if(id==3) {
		a.zenith=float3(.053,.145,.186); a.horizon=float3(.88,.765,.58);
		a.shade=float3(.082,.148,.194); a.light=float3(1.,.85,.62);
		altitude=.51; sunDir=spin(facing,.67);
	} else if(id==4 || id==9) {
		a.zenith=float3(.013,.016,.053); a.horizon=float3(.83,.225,.094);
		a.shade=float3(.088,.018,.045); a.light=float3(1.,.37,.09);
		sunDir=facing; altitude=.5317; a.night=.37;
		if(id==9) { a.horizon=float3(.89,.079,.035); a.light=float3(1.,.19,.053); }
	} else if(id==5) {
		a.zenith=float3(.035,.061,.16); a.horizon=float3(.94,.6,.28);
		a.shade=float3(.105,.102,.19); a.light=float3(1.,.83,.53); a.night=.46;
		altitude=.095; sunDir=spin(facing,-.56);
	} else if(id==6 || id==7 || id==10) {
		a.zenith=float3(.006,.012,.047); a.horizon=float3(.14,.34,.46);
		a.shade=float3(.012,.028,.074); a.light=float3(.26,.49,.68); a.night=1.;
		if(id==7) { a.horizon=float3(.74,.29,.43); a.light=float3(.87,.33,.47); }
		if(id==10) { a.horizon=float3(.055,.38,.58); a.light=float3(.09,.55,.83); }
	} else if(id==8) {
		a.zenith=float3(.16,.068,.32); a.horizon=float3(.99,.66,.66);
		a.shade=float3(.18,.078,.29); a.light=float3(1.,.6,.46);
		a.night=.32; altitude=.29;
	}
	a.sun=normalize(float3(sunDir,altitude));
	return a;
}

float3 atmosphere(float3 d,Air air,int id,float t)
{
	float height=max(d.z,0.);
	float mu=saturate(dot(d,air.sun));
	float3 sky=lerp(air.horizon,air.zenith,1.-exp2(-height*5.4));
	float3 solar=air.light*(1.-air.night);
	sky+=solar*(.075*pow(mu,3.)+.427*pow(mu,33.)+.46*pow(mu,355.)+1.75*smoothstep(.99959,.99984,mu));
	if(air.night>.19) sky+=starCloud(d,t)*air.night*smoothstep(.01,.45,height);
	float2 dome=d.xy/(.12+height);
	float4 curl=field(float3(.37*dome,.11)+float3(.01*t,0,0));
	float wisps=field(float3(dome*float2(.38,1.5),.73)+curl.rgb*.047+float3(0,.012*t,0)).r;
	sky+=air.light*.16*smoothstep(.56,.86,wisps)*smoothstep(.06,.27,height);

	// March through a shallow spherical cloud layer. Each step probes density toward the
	// key light, then integrates extinction from front to back using Beer-Lambert.
	float path=rsqrt(.055+height*height);
	float seed=float(id);
	float3 wind=frac(float3(.7141,.3231,.5113)*seed)+float3(.017*t,-.006*t,.004*t);
	float3 ray=float3(spin(d.xy,1.70*seed),d.z);
	float3 sunRay=float3(spin(air.sun.xy,1.70*seed),air.sun.z);
	float altitude=.44+.122*frac(seed*.618);
	float3 start=ray*(altitude*path)+wind;
	float3 stepVec=ray*(.0274*path);
	float4 flow=field(start*.65+float3(.002*t,.009*t,.016*t));
	start+=(flow.rgb-.5)*.093;
	float3 scatter=float3(0,0,0);
	float through=1.;
	float overcast=(id==4 || id==9)?.032:0.;
	float cover=.49+.108*air.night-overcast+.06*height+.13*(flow.a-.5);
	if(id==6 || id==7 || id==10) cover+=.043;
	if(id==3) cover-=.044;
	float3 ambient=air.shade+.094*sky;
	float3 lit=air.light*(.72+.53*pow(mu,11.));
	[loop] for(int i=0;i<9;++i) {
		float u=(float(i)+.5)/9.;
		float3 s=start+stepVec*float(i);
		float4 q=field(s);
		float profile=.135*sq(2.0*u-1.0);
		float local=q.r+.15*(q.g-.42)-cover-profile;
		if(local>-.052) {
			float4 e=field(s*3.8+float3(0,0,.043*t)+q.aaa*.114);
			float density=saturate((local+.081*(e.g-.5)+.089*(e.b-.5))*6.8);
			float4 l=field(s+.067*sunRay);
			float shadow=saturate((l.r+.14*(l.g-.42)-cover-profile)*5.8);
			float direct=exp2(-3.7*shadow-.88*density);
			float powder=(.32+.6*u)+.5*bell(local,21.);
			float alpha=1.-exp2(-density*1.11*path);
			scatter+=through*alpha*(ambient*(.73+.6*u)+lit*(direct*powder+.09*u));
			through*=1.-alpha;
			if(through<.016) break;
		}
	}
	float haze=exp2(-height*12.);
	return lerp(sky*through+scatter,air.horizon,.83*haze);
}
)HLSL";
	src += R"HLSL(
float3 eclipse(float2 p,float t,float3 sky)
{
	float r=length(p);
	float2 u=p/max(.0001,r);
	float a=atan2(u.y,u.x+.00001);
	float2 m=p-float2(.061*sin(.57*t),.023*cos(.51*t));
	float limb=length(m)-.303;
	float d=r-.294;
	float3 hot=float3(1.,.62,.23), pearl=float3(1.,.94,.68);
	float3 s=float3(spin(u,.038*t),r-.038*t);
	float4 curl=field(s*.63);
	float4 plasma=field(s*2.86+curl.rgb*.24);
	float4 loops=field(float3(spin(u,.05*sin(33.*d-.91*t))*2.2,d*5.-.041*t)+plasma.rgb*.18);
	float spicules=field(float3(u*8.,r-.06*t)).b;
	float stream=saturate(.28+curl.r*.74+.22*sin(5.*a-.29*t)-.29*plasma.a);
	float corona=exp2(-max(0.,d)*(6.8+13.*(1.-stream)));
	sky+=hot*corona*(.33+stream*stream+.72*plasma.g+.45*spicules);
	float prominences=bell(loops.g-.42,23.)*saturate(2.6*curl.g-.59);
	sky+=float3(1.,.23,.031)*prominences*bell(d,23.)*2.34;
	float rad=.007*(loops.g-.42)+.003*(plasma.g-.4);
	sky+=hot*bell(d+rad,101.)*(.61+1.95*spicules);
	sky+=pearl*2.1*bell(d+rad,406.);
	float3 moon=float3(.012,.009,.021)+float3(.027,.017,.021)*field(float3(m*1.52,.54)).r;
	sky=lerp(sky,moon,disk(limb));
	float2 bead=m-.303*float2(cos(t*.62+.32),sin(t*.62+.32));
	float shine=pow(saturate(.5+.5*sin(.75*t+.9)),4.);
	sky+=pearl*(.16*bell(limb,92.)+shine*(3.2*sparkle(bead*.46)+.42*bell(length(bead),12.)
		+.55*bell(bead.y,396.)*bell(bead.x,5.)));
	return sky;
}

float3 aurora(float3 d,float2 p,float t,float3 sky,float front)
{
	float2 polar=d.xy/(max(d.z,0.)+.29);
	float3 glow=float3(0.,0.,0.);
	[loop] for(int j=0;j<3;++j) {
		float fj=float(j);
		float2 u=spin(polar,.43*fj-.51);
		float x=u.x+.113*t+.69*fj;
		float z=u.y-.93+.42*fj;
		float4 a=field(float3(x*.52,.12*fj,t*.018));
		float4 b=field(float3(x*1.7+a.r*.24,.34*fj,.032*t));
		float arch=.24*sin(4.8*x+.38*t)+.36*(a.r-.49)+.14*(b.r-.49);
		float wave=arch+.051*sin(x*16.-.61*t+.27*fj);
		float height=wave-z;
		float threads=field(float3(5.5*x+height*.22,b.a*.28,t*.074)).b;
		float column=smoothstep(-.018,.044,height)*exp2(-abs(height)*5.8);
		float intensity=(.35+.78*a.g)*(.27+1.46*threads*threads)*(.51+.35*sin(.78*t+fj*4.1)+.29*b.r);
		float3 tint=lerp(float3(.026,.96,.58),float3(.34,.12,.91),smoothstep(.01,.46,height+.052*fj));
		glow+=intensity*tint*(1.41*column+.44*bell(height,58.)+.13*bell(height,7.));
	}
	sky+=glow*smoothstep(.0,.26,d.z);
	[unroll] for(int m=0;m<3;++m) {
		float k=frac(t*(.130+.03*m)+.32*m);
		float2 v=spin(p-float2(.93-2.07*k,.59-.83*k-.22*m+.118*sin(17.*m)),-.38);
		float trail=bell(v.y,611.)*bell(v.x,9.)*smoothstep(-.002,.013,v.x);
		sky+=float3(.65,.84,1.)*smoothstep(.22,.61,front)*sq(sin(3.141593*k))*(sparkle(v)*1.7+trail*1.16);
	}
	return sky;
}

float3 saturn(float2 p,float t,float3 sky)
{
	float2 q=spin(p,.255+.108*sin(t*.47));
	float r=length(q);
	const float rad=.298;
	float3 light=normalize(float3(-.88,.42,.34));
	float tilt=.246+.097*sin(.54*t),cs=sqrt(1.-tilt*tilt);
	float3 axis=float3(0,cs,tilt);
	float3 ringP=float3(q,-q.y*cs/tilt);
	float rr=length(ringP);
	float3 haze=float3(1.,.53,.28);
	sky+=float3(.49,.46,1.)*.27*bell(r-rad,23.);
	float z=sqrt(saturate(1.-dot(q,q)/(rad*rad)));
	float3 n=float3(q/rad,z);
	float lat=dot(n,axis);
	float3 coord=float3(q.x*2.+.059*t,lat*1.3,z*.39);
	float4 storm=field(coord);
	float f=lat+.026*(storm.r-.5)+.007*(storm.g-.5);
	float4 fine=field(float3(.31*n.x+.12*t,f*3.44,.125*z));
	float belt=.54+.168*cos(19.*f+.4)+.1*cos(51.*f)+.063*sin(135.*f)+.33*(fine.a-.5);
	float3 gas=lerp(float3(.43,.22,.16),float3(1.,.914,.724),saturate(belt));
	gas=lerp(gas,float3(.25,.33,.45),smoothstep(.61,.96,abs(lat))*.72);
	float lambert=dot(n,light);
	float visibility=smoothstep(-.18,.25,lambert);
	float shade=.72*sqrt(saturate(lambert))+.29*visibility;
	float lineT=-rad*lat/dot(axis,light);
	float shadeR=length(n*rad+light*lineT);
	float shadow=smoothstep(.33,.41,shadeR)*(1.-smoothstep(.63,.73,shadeR))*step(.0,lineT);
	float3 planet=gas*(.068+shade*(1.-.59*shadow))+float3(.035,.041,.109);
	planet+=float3(.55,.71,1.)*pow(saturate(1.-z),3.)*(.16+.9*visibility);
	sky=lerp(sky,planet,disk(r-rad));

	// The near arc occults the planet. The far arc vanishes behind it and in its umbra.
	float cut=1.-.98*band(rr-.554,.009)-.74*band(rr-.642,.0035)-.45*band(rr-.453,.002);
	float bands=field(float3(3.5*rr,.31,.82)).g;
	float opacity=(.53+.17*sin(178.*rr)+.31*bands+.085*sin(624.*rr))*cut;
	opacity*=smoothstep(.333,.404,rr)*(1.-smoothstep(.668,.69,rr));
	float axial=dot(ringP,light);
	float occlusion=smoothstep(.26,.303,length(ringP-light*axial));
	float sun=lerp(occlusion,1.,step(0.,axial));
	float visible=1.-disk(r-rad)*step(ringP.z,rad*z);
	float3 dust=lerp(float3(.57,.47,.42),float3(1.,.897,.786),.55+.39*sin(58.*rr));
	sky=lerp(sky,dust*(.12+.98*sun)+float3(.028,.047,.117),saturate(visible*opacity));
	float orbit=.426*t+.24;
	float2 moon=q-float2(.741*cos(orbit),.288*sin(orbit));
	float3 mn=float3(moon/.047,sqrt(saturate(1.-dot(moon,moon)/.002209)));
	float relief=field(mn*.88).r;
	float3 body=float3(.09,.055,.107)+float3(.86,.75,.69)*saturate(dot(mn,light))*(.61+.64*relief);
	return lerp(sky,body,disk(length(moon)-.047));
}

float3 eye(float2 p,float t,float3 sky)
{
	float blink=pow(saturate(cos(.96*t+2.)),48.);
	float openAmount=1.-.95*blink;
	p.y/=.96*openAmount;
	float lid=abs(p.y)-.252+.66*p.x*p.x;
	float2 gaze=float2(.12*tanh(2.7*sin(1.16*t)),.035*cos(t*1.53));
	float2 v=p-gaze;
	float r=length(v);
	float2 u=v/max(.0001,r);
	float3 sun=float3(1.,.31,.048);
	float2 radial=spin(u,.026*sin(36.*r-1.38*t));
	float4 noise=field(float3(radial*.94,r*3.1-.052*t));
	float4 fiber=field(float3(radial*6.5,r*.87+.24*noise.r));
	float4 veins=field(float3(radial*2.5+r*.28,r*4.44-.076*t));
	float energy=.32+.82*fiber.g+.63*veins.r+.43*bell(veins.a-.46,18.);
	float iris=.52+.71*bell(r-.122,16.)+.21*sin(42.*r+noise.a*6.);
	float3 gold=float3(1.,.66,.13);
	float3 flame=lerp(float3(.51,.038,.011),gold,saturate(.21+fiber.b+.62*(veins.g-.5)));
	float3 core=flame*energy*iris;
	core*=1.-.63*smoothstep(.177,.244,r);
	core+=gold*.48*bell(r-.19-.023*noise.r,97.);
	float3 outer=float3(.39,.045,.022)*(.53+veins.g)+sun*bell(veins.b-.46,28.)*.42;
	core=lerp(core,outer,smoothstep(.221,.235,r));
	float slit=abs(v.x)-(.045+.011*sin(1.65*t))+1.33*v.y*v.y+.003*(fiber.r-.5);
	core=lerp(core,float3(.021,.004,.014),disk(slit));
	core+=gold*(.77*bell(slit,274.)+.44*bell(slit,61.));
	float2 h=spin(p-float2(-.063,.088)-.23*gaze,-.32);
	core+=float3(1.,.82,.52)*(.81*exp2(-dot(h,h)*752.)+.65*disk(ellipse(h,float2(.039,.009)))+sparkle(h));
	float disturbed=lid+.028*(noise.g-.43);
	float arc=bell(disturbed,31.)+bell(disturbed+.005,180.);
	sky+=sun*(.44*bell(disturbed,8.)+.72*arc)*(.37+.72*veins.a);
	return lerp(sky,core,disk(lid)) + sun*bell(lid,190.);
}
)HLSL";
	src += R"HLSL(
// A pair of independently flexing fore- and hindwings. Project the membrane
// toward the viewer about the thorax and evaluate the scale pattern in rest space.
float3 moth(float2 p,float t,float3 sky)
{
	p=spin(p-float2(.139*sin(.91*t),.059*sin(t*1.74)),.177*sin(1.21*t))*(1.08+.094*cos(t*1.47));
	float side=p.x<0.?-1.:1.;
	float x=abs(p.x);
	float beat=4.81*t+.58*sin(1.91*t)+.075*side;
	float angle=.58+.52*cos(beat+.37*smoothstep(-.09,.11,p.y));
	float perspective=1./max(.22,cos(angle)+.27*x*sin(angle));
	float2 q=float2(x*perspective,p.y*(1.-perspective*x*.24*sin(angle)));
	q.y+=q.x*(.062*sin(beat)-.038)+.019*sin(5.*q.x-2.*beat)*q.x;
	float a=atan2(q.y,q.x+.0001);
	float r=length(q);
	float2 f=spin(q-float2(.371,.171),-.49);
	f.y+=.074*f.x+.63*f.x*f.x;
	float upper=ellipse(f,float2(.416,.174-.033*sin(6.*f.x)));
	float2 h=spin(q-float2(.252,-.131),.49);
	float lower=ellipse(h,float2(.265,.185));
	float scallop=.008*sin(38.*a+.8*sin(16.*a));
	float d=min(upper,lower)+scallop;
	float3 bronzeEdge=float3(.81,.46,.18);
	float3 black=float3(.027,.015,.034);
	float3 gold=float3(1.,.775,.388);
	float4 dust=field(float3(q*9.4,1.73));
	float fibers=sin(135.*a+8.*cos(16.*r)+4.*dust.r);
	float vane=13.8*a+.93*sin(5.8*r+.5)+.16*sin(7.*a);
	float veins=abs(sin(vane))*r;
	float iridescence=.5+.5*cos(6.44*r+2.6*a+4.2*angle+1.32*dust.g);
	float3 pigment=lerp(float3(.039,.105,.29),float3(.11,.92,.93),iridescence);
	pigment=lerp(pigment,float3(.584,.13,.42),smoothstep(.39,.75,r)*.8);
	pigment*=.63+.24*dust.b+.094*fibers+.33*pow(saturate(cos(angle+.22*side)),3.);
	pigment*=.27+.78*smoothstep(.036,.205,r);
	float3 wing=lerp(pigment,black,1.-smoothstep(.012,.032,veins));
	wing=lerp(wing,black,smoothstep(-.078,-.042,d));
	wing+=bronzeEdge*.53*bell(veins-.022,226.);
	float dots=length(float2(d+.023,frac(10.*a+.41)-.5)*float2(1.,.063));
	wing+=gold*.93*disk(dots-.0075);
	float eyeSpot=min(length(spin(q-float2(.515,.207),.42)*float2(.93,1.06))-.079,
		length(q-float2(.309,-.173))-.058);
	wing=lerp(wing,black,disk(eyeSpot));
	wing+=gold*(.92*band(eyeSpot+.007,.006)+.39*band(eyeSpot+.019,.003));
	wing+=float3(.11,.68,1.)*bell(eyeSpot+.037,132.);
	wing=lerp(wing,black,disk(abs(lower-upper)-.008)*disk(lower));
	wing+=gold*.71*bell(d+.004,185.);
	sky=lerp(sky,wing,disk(d));
	sky+=gold*.086*bell(d,26.);
	float body=min(ellipse(p+float2(0,.041),float2(.033,.174)),length(p-float2(0,.109))-.033);
	float3 velvet=black+bronzeEdge*(.31*bell(p.x+.013,126.)+.19*sq(sin(p.y*93.)));
	sky=lerp(sky,velvet,disk(body));
	float ant=abs(x-.015-1.63*sq(p.y-.094))-.0022;
	sky=lerp(sky,black,disk(ant)*disk(abs(p.y-.24)-.124));
	sky+=gold*(.36*bell(body,278.)+disk(length(float2(x-.132,p.y-.362))-.008));
	return sky;
}

)HLSL";
	src += R"HLSL(
float4 dragonSkin(float2 uv,float lod)
{
	return skyDragon.SampleLevel(skySampler,uv,lod);
}

// The rig is in units of the texture height. The spine recedes from skull to
// tail, with the forelegs on opposite sides of the chest in camera space.
float3 dragonSurface(float2 q,float t)
{
	float head=smoothstep(.012,.332,q.x+.46*q.y);
	float tail=1.-smoothstep(-.59,-.24,q.x);
	float leg=1.-smoothstep(-.365,-.137,q.y);
	float nearLeg=leg*smoothstep(-.56,-.29,q.x)*(1.-smoothstep(-.21,.028,q.x));
	float farLeg=leg*smoothstep(.018,.17,q.x);
	float arch=sin(1.55*t-4.2*q.x);
	float wave=sin(2.12*t-7.1*q.x);
	float z=.18*q.x+.101*head-.21*tail+.066*arch+.165*nearLeg-.14*farLeg;
	float2 neck=q-float2(.279,.136);
	float2 v=q+(spin(neck,.153*sin(t*1.37)+.044*sin(2.51*t))-neck)*head;
	v.y+=.046*arch+.087*wave*tail;
	v.x+=.033*tail*cos(1.81*t-5.7*q.x);
	float2 pivot=q-float2(-.302,-.185);
	v+=nearLeg*(spin(pivot,.246*sin(1.67*t+.5))-pivot);
	pivot=q-float2(.139,-.101);
	v+=farLeg*(spin(pivot,.213*sin(1.67*t+3.2))-pivot);
	float breath=.5+.5*sin(2.14*t);
	v.y-=.014*breath*(1.-head)*(1.-tail);
	float jaw=smoothstep(.429,.56,q.x)*(1.-smoothstep(-.013,.025,q.y+(q.x-.49)*.492-.042));
	v.y-=.016*breath*jaw;
	// Small yaw and pitch retain the silhouette while the paws cross in depth.
	float2 lateral=spin(float2(v.x,z),.15*sin(.77*t));
	float2 vertical=spin(float2(v.y,lateral.y),.094*cos(1.03*t));
	return float3(lateral.x,vertical.x,vertical.y);
}

// Advect hot gas and cooler soot at different speeds. The leading and trailing
// edges travel down the jet so the plume detaches when the jaw closes.
float3 dragonBreath(float3 sky,float2 v,float seconds,float t)
{
	if(seconds<2.15 || seconds>6.72 || v.x<-.31 || v.x>1.48 || abs(v.y)>.74) return sky;
	float3 base=sky;
	float falloff=smoothstep(-.31,-.013,v.x)*(1.-smoothstep(1.23,1.48,v.x))*(1.-smoothstep(.47,.74,abs(v.y)));
	float x=max(v.x,0.);
	float age=seconds-2.56-.97*x;
	float jet=smoothstep(-.18,.11,age)*(1.-smoothstep(1.18,1.51,age));
	float wake=smoothstep(.11,.58,age)*(1.-smoothstep(1.35,2.59,age));
	float width=.026+x*.22;
	float3 wind=float3(1.23*x-1.48*t,v.y*1.91,.123*t);
	float4 curl=field(wind*.69);
	float4 eddy=field(wind*2.01+curl.agr*.26);
	float4 coal=field(wind*4.18+eddy.rgb*.21);
	float rise=x*x*.24;
	float y=v.y-rise-(curl.r-.5)*width*1.34-.13*width*sin(18.*x-21.*t);
	float soot=bell(y-.11*wake,5.)*wake*smoothstep(.05,.74,x)*(1.-smoothstep(.77,1.31,x));
	float3 smoke=lerp(float3(.182,.147,.117),float3(.54,.49,.45),eddy.r);
	sky=lerp(sky,smoke,soot*smoothstep(.14,.71,curl.a+coal.b*.19));
	float4 flame=field(float3(.76*x-t*1.43,y*4.13,.31*t)+.134*eddy.rgb);
	float spread=.37*curl.a+.49*eddy.r+.41*coal.b+.58*flame.a;
	float branch=abs(y/width-.65*sin(6.1*x-8.7*t+3.8*curl.r));
	float lengthFade=1.-smoothstep(.39,1.22,x);
	float core=1.06-abs(y)/width-.44*x;
	float fingers=.64-branch+sin(14.*x-16.*t)*.19;
	float heat=(max(core,fingers)+1.84*(spread-.95)+.28*(.51-coal.g))*jet;
	heat*=1.-smoothstep(.47+.34*eddy.g,1.11+.16*flame.b,x);
	heat+=jet*bell(y,34.)*(1.-smoothstep(.09,.49,x))*.61;
	heat*=smoothstep(-.029,.027,v.x);
	float3 gas=lerp(float3(.681,.061,.012),float3(1.49,.412,.052),smoothstep(.0,.58,heat));
	gas=lerp(gas,float3(2.51,1.73,.83),smoothstep(.49,1.31,heat));
	sky=lerp(sky,gas,smoothstep(.014,.28,heat));
	sky+=float3(1.,.26,.038)*jet*bell(y,9.)*lengthFade*.38;
	[loop] for(int j=0;j<14;++j) {
		float f=float(j);
		float k=frac(t*(.96+.056*f)+.357*f);
		float a=.32*sin(f*29.1)+.27*k;
		float2 ember=spin(v-float2(k*cos(a),k*sin(a)),-a);
		float streak=bell(ember.x,67.)*bell(ember.y,454.)*sq(sin(k*3.14159));
		sky+=float3(1.45,.61,.118)*streak*max(jet,wake);
	}
	return lerp(base,sky,falloff);
}

float4 dragonTexel(float2 q,float lod)
{
	float2 uv=float2(.5+q.x/1.5,.5-q.y);
	if(any(uv<=0.) || any(uv>=1.)) return float4(0,0,0,0);
	return dragonSkin(uv,lod);
}

float jawEdge(float2 q)
{
	float x=q.x-.467;
	return q.y-.041+x*(.71-.941*x);
}

float3 dragon(float2 p,float t,float3 sky,float pixelWidth)
{
	float cycle=t*.74799825;
	float seconds=8.4*frac(t/8.4);
	float gather=smoothstep(1.58,2.9,seconds)*(1.-smoothstep(4.17,5.76,seconds));
	float openJaw=smoothstep(2.02,2.75,seconds)*(1.-smoothstep(3.98,4.69,seconds));
	float fire=smoothstep(2.48,2.73,seconds)*(1.-smoothstep(3.82,4.23,seconds));
	float pulse=exp2(-sq((frac(t*.119+.411)-.5)*24.));
	float3 sun=float3(1.,.81,.51);
	float3 storm=float3(.65,.81,1.);
	float2 bearing=float2(.208*sin(cycle-.61)-.098-.434*gather,.084*sin(cycle*2.-.61)-.059+.066*gather);
	float range=1.307+.153*cos(cycle+1.81)+.155*gather;
	float bank=.123*sin(cycle*2.-.98)-.054+.058*gather;
	float2 eyeRay=spin(p-bearing,-bank)*range;
	sky+=storm*pulse*.215*bell(p.x+.53,2.7);
	float3 muzzle=dragonSurface(float2(.641,-.094),t);
	float2 nozzle=muzzle.xy/(1.-.34*muzzle.z);
	float2 jet=spin(eyeRay-nozzle,.237+.076*sin(t*4.)+.029*sin(t*8.));
	sky=dragonBreath(sky,jet,seconds,t);
	if(abs(eyeRay.x)>1.1 || abs(eyeRay.y)>.85) return sky;

	float2 q=eyeRay;
	[unroll] for(int i=0;i<5;++i) {
		float3 s=dragonSurface(q,t);
		q+=eyeRay*(1.-.34*s.z)-s.xy;
	}
	float3 surface=dragonSurface(q,t);
	float lod=clamp(log2(pixelWidth*1024.*range*(1.-.34*surface.z))-.33,0.,3.);
	float4 skin=dragonTexel(q,lod);
	if(q.x>.457 && q.y<.054) {
		float2 hinge=float2(.468,.041);
		float2 jaw=spin(q-hinge,.325*openJaw)+hinge;
		float split=smoothstep(.466,.489,q.x);
		float gapEdge=jawEdge(q)+.0041*sin(q.x*225.)+.0018*sin(q.x*351.);
		float lip=1.-smoothstep(-.005,.001,gapEdge);
		float4 lower=dragonTexel(jaw,lod);
		float gap=lip*smoothstep(-.004,.004,jawEdge(jaw));
		float enamel=lower.a*(1.-smoothstep(-.002,.002,jawEdge(jaw)));
		float4 sparks=field(float3(q*6.83+float2(-2.1*t,0.),.5*t));
		float glow=smoothstep(.487,.694,q.x)*(.21+.84*sparks.g+.36*sparks.r);
		float3 throat=float3(.119,.027,.019)+float3(1.63,.61,.09)*fire*glow;
		throat+=float3(1.,.57,.18)*fire*glow*bell(jawEdge(q)+.024,63.);
		float inner=gap*(1.-smoothstep(.607,.686,q.x));
		float4 mouth=lerp(float4(throat*inner,inner),lower,enamel);
		skin=lerp(skin,mouth,split*lip*openJaw);
	}
	if(skin.a<.001) return sky;

	// Pin the eyelids and the catchlight to the orbit on the skull.
	float2 eyePos=spin(q-float2(.527,.148),.50);
	float blink=exp2(-sq((frac(t*.192+.146)-.5)*64.));
	float eyeMask=disk(ellipse(eyePos,float2(.020,.010)));
	float3 c=skin.rgb/max(skin.a,.001);
	float4 scud=field(float3(.74*p+float2(.031*t,.071),.022*t));
	float amber=smoothstep(.33,.76,scud.r);
	float striation=field(float3(p.x-.213*p.y+.046*t,.12*p.y,.27)).r;
	float3 key=lerp(float3(.68,.81,.92),float3(1.37,1.18,.93),amber);
	float gloss=smoothstep(.41,.84,c.r);
	c*=key*(.82+.38*striation);
	c+=sun*gloss*(.11+.22*amber)+storm*pulse*(.082+.76*gloss);
	c+=float3(1.,.48,.085)*eyeMask*(.12+.37*smoothstep(.15,.52,c.r));
	c=lerp(c,float3(.143,.12,.096),eyeMask*blink);
	c+=sun*(1.-blink)*.71*exp2(-dot(eyePos+.004,eyePos+.004)*218000.);

	// Sunlit fog covers the distant tail first, passing in front of the chest.
	float dist=1.-smoothstep(-.48,.26,surface.z);
	float mist=field(float3(1.48*p+float2(.062*t,.017*t),.037*t)+scud.rgb*.16).r;
	float veil=smoothstep(.48,.91,mist+.15*dist-.25*surface.z-.18*p.y);
	float3 fog=lerp(float3(.33,.46,.49),float3(.88,.8,.65),striation);
	float hot=fire*(.78+.22*sin(31.*t));
	float flameLight=bell(length(q-float2(.636,-.07)),5.1);
	c+=float3(1.,.207,.029)*hot*flameLight*(.83+gloss);
	c=lerp(c,fog,.043+.235*dist*dist);
	c=lerp(c,sky*.88+fog*.12,.68*veil);
	return lerp(sky,c,skin.a);
}

)HLSL";
	src += R"HLSL(
float3 jelly(float2 p,float t,float3 sky)
{
	float wave=2.68*t;
	float sink=sin(wave-.48);
	p.y-=.092*sink-.032*cos(.83*t);
	p.x+=.141*sin(t*1.02+p.y*2.5);
	float2 q=float2(p.x/(1.+.142*sin(wave)),(p.y-.115)*(1.+.1*sin(wave)));
	float3 ice=float3(.13,.78,1.),pink=float3(1.,.23,.66);
	float cap=ellipse(q,float2(.331,.276));
	float rim=q.y+.014*cos(71.*q.x+wave)+.006*cos(149.*q.x);
	float d=max(cap,-rim);
	float z=sqrt(saturate(1.-dot(q/float2(.331,.276),q/float2(.331,.276))));
	float3 n=float3(q.x/.331,q.y/.276,z);
	float4 flecks=field(1.6*n+.069*t);
	float radial=atan2(q.x,z*.33+.0001);
	float stripe=sin(17.*radial+.76*sin(q.y*19.+wave));
	float3 shell=lerp(ice,pink,.45+.19*stripe+.29*n.y);
	sky+=ice*.073*bell(d,8.);
	if(abs(q.x)<.49 && q.y<.09) {
		[loop] for(int i=0;i<17;++i) {
			float k=float(i);
			float base=(k-8.)*.031;
			float h=-q.y;
			float amp=.011+.074*saturate(h);
			float x=q.x-base-amp*sin(11.*h-wave+.84*k)-.022*sin(22.*h-1.42*wave+.51*k);
			float ext=.295+.276*sq(sin(.78*k+1.1));
			float fade=smoothstep(-.056,.023,h)*(1.-smoothstep(ext-.13,ext,h));
			float pulse=sq(.5+.5*cos(47.*h-4.*t+.72*k));
			float width=.0015+.008*sq(cos(.6*k))*sq(.5+.5*sin(56.*h+t));
			float3 c=lerp(ice,pink,.48+.45*sin(k*.92));
			sky+=fade*c*(.31+.61*pulse)*(.7*band(x,width)+.28*bell(x,68.));
		}
	}
	float fres=pow(saturate(1.-z),2.);
	float3 tissue=shell*(.19+.57*fres+.31*bell(stripe,4.)+.18*flecks.a);
	tissue+=pink*(.64*bell(n.y-.38-.091*stripe,19.)+.27*bell(q.x,11.));
	tissue+=ice*1.13*smoothstep(.72,.847,flecks.b);
	tissue+=float3(.77,.96,1.)*.88*pow(saturate(dot(n,normalize(float3(-.42,.57,.67)))),27.);
	sky=lerp(sky,sky*.51+tissue,disk(d));
	sky+=shell*(1.1*bell(d,321.)+.44*bell(d,65.));
	float2 cells=p*4.+float2(.21*sin(t*.86),-.29*t);
	float seed=hash21(floor(cells));
	float2 m=frac(cells)-.19-.61*float2(seed,frac(seed*17.01));
	float bubble=length(m)-.052*sq(seed);
	sky+=ice*(.34*bell(bubble,87.)+.55*sparkle(m*.32))*seed*seed;
	return sky;
}
)HLSL";
	src += R"HLSL(
float3 tumble(float3 p,float t)
{
	p.xy=spin(p.xy,.262*t+.35);
	p.yz=spin(p.yz,.483*t);
	p.xz=spin(p.xz,.64*t);
	return p;
}
float3 prism(float2 p,float t,float3 sky)
{
	float3 ray=tumble(normalize(float3(p,1.)),t);
	float3 origin=tumble(float3(0.,0.,-2.86),t);
	float nearD=-20.,farD=20.,second=-20.;
	float3 N=float3(0.,0.,1.),back=N;
	// Clip a camera ray against the planes of a rotating, bevel-cut crystal.
	[unroll] for (int i=0;i<8;++i) {
		float3 n=normalize(float3(float(i&1),float((i>>1)&1),float((i>>2)&1))*2.-1.);
		float facing=dot(n,ray);
		float hit=(.812-dot(n,origin))/(abs(facing)<.00001?.00001:facing);
		if(facing<-.00001) {
			if(hit>nearD) { second=nearD; nearD=hit; N=n; }
			else second=max(second,hit);
		} else if(facing>.00001 && hit<farD) { farD=hit; back=n; }
	}
	float a=atan2(p.y,p.x+.00001),r=length(p);
	float3 blue=float3(.26,.78,1.),pink=float3(.91,.32,1.);
	float3 arc=lerp(blue,pink,saturate(.5+.47*sin(3.*a-t)));
	sky+=arc*(.61*bell(r-.541,495.)+.18*bell(r-.524,175.)+.34*bell(r-.431,14.));
	float2 star=p-.541*float2(cos(t*.73),sin(t*.73));
	sky+=arc*1.37*sparkle(star);
	if(nearD>farD) return sky;
	float3 front=origin+ray*nearD,exitP=origin+ray*farD;
	float3 delta=exitP-front;
	float3 facet=abs(front);
	float edge=min(facet.x,min(facet.y,facet.z));
	float fres=pow(saturate(1.+dot(ray,N)),3.);
	float3 refracted=refract(ray,N,.66);
	float3 reflected=reflect(refracted,back);
	float caustic=sin(6.*front.y-4.3*front.x+3.*delta.z+1.7*t);
	float3 tint=palette(dot(exitP,reflected)*4.+refracted.x*4.+.94*t);
	float3 body=lerp(sky*.41,tint,.36+.18*caustic)+blue*.22*field(exitP*.56).r;
	float3 split=palette(6.*edge-.6*t+5.*delta.y);
	float bevel=bell(edge,57.)+.34*bell(edge-.09,98.)+.13*bell(second-nearD,8.);
	body+=split*bevel+arc*.45*fres;
	float facets=min(abs(exitP.x),min(abs(exitP.y),abs(exitP.z)));
	body+=blue*(.64*bell(facets,55.)+.39*bell(facets-.14,110.));
	float spec=dot(reflect(ray,N),tumble(normalize(float3(-.71,.59,-.47)),t));
	body+=float3(.77,.96,1.)*(1.66*pow(saturate(spec),43.)+.78*bell(edge,221.));
	body+=sparkle(p)*1.8+pink*.29*bell(length(p),6.);
	return lerp(sky,body,smoothstep(0.,.019,farD-nearD));
}

float3 armillary(float2 p,float t,float3 sky)
{
	float3 gold=float3(1.,.74,.32);
	float r=length(p),a=atan2(p.y,p.x+.000001);
	float4 tarnish=field(float3(p*6.,1.));
	float3 ink=float3(.045,.027,.051);
	float3 col=lerp(sky,ink,.46*disk(r-.43));
	float sun=sin(a+1.74);
	float notch=abs(sin(30.*(a+.093*t)));
	float major=pow(abs(cos(6.*(a+.093*t))),31.);
	float d=min(abs(r-.427)-.011,abs(r-.36)-.004);
	col=lerp(col,bronze(sin(153.*r),sun,tarnish.a),disk(d));
	col+=gold*(.63*bell(d,382.)+.33*bell(r-.455,402.));
	float ticks=band(r-.392,.011+.012*major)*(1.-smoothstep(.042,.154,notch));
	col=lerp(col,gold*(.71+.29*major),ticks);
	float2 mark=float2(r-.324,sin(6.*(a+.093*t))*.049);
	col+=gold*.8*bell(abs(mark.x)+abs(mark.y)-.014,453.);
	float nearest=-2.;
	[unroll] for(int i=0;i<3;++i) {
		float k=float(i);
		float R=.577-.074*k;
		float tilt=.34+.21*sin(.69*t+k);
		float b=t*(.182+.066*k)+2.0944*k;
		float2 q=spin(p,b);
		float2 u=float2(q.x,q.y/tilt);
		float len=length(u);
		float rot=atan2(u.y,u.x+.00001);
		float thick=.006+.0009*k;
		float dist=(len-R)*tilt/max(.19,length(float2(tilt*cos(rot),sin(rot))));
		float z=u.y*sqrt(1.-tilt*tilt);
		float radial=dist/thick;
		float2 axis=spin(float2(cos(rot),sin(rot)/tilt),-b);
		float light=dot(normalize(axis),float2(-.72,.69));
		float pulse=pow(saturate(cos(31.*rot-1.12*t)),21.);
		float3 alloy=bronze(clamp(radial,-1.,1.),light,tarnish.b)*(.78+.35*z+.19*pulse);
		if(z>nearest && abs(dist)<thick+.004) {
			col=lerp(col,alloy,band(dist,thick));
			col+=gold*.14*bell(abs(dist)-thick,206.);
			nearest=z;
		}
		float f=t*(.61+.162*k)+k*2.094;
		float2 orb=float2(R*cos(f),tilt*R*sin(f));
		float2 m=(q-orb)/(.031+.009*k);
		float depth=R*sin(f)*sqrt(1.-tilt*tilt);
		float3 normal=float3(m,sqrt(saturate(1.-dot(m,m))));
		float3 stone=lerp(float3(.13,.64,.71),float3(1.,.58,.16),k*.48);
		float diffuse=saturate(dot(normal,normalize(float3(spin(float2(-.73,.59),b),.44))));
		if(depth+.06>nearest) {
			col=lerp(col,stone*(.18+.93*diffuse)+pow(diffuse,11.),disk((length(m)-1.)*.048));
			col+=stone*.49*sparkle(q-orb);
		}
	}
	float2 hands=spin(p,t*.43);
	float2 slow=spin(p,t*.036+1.51);
	float pair=min(segment(hands,float2(0.,0.),float2(0.,.299)),segment(slow,float2(0.,0.),float2(0.,.209)));
	col=lerp(col,gold*.93,disk(pair-.003));
	float sunTex=field(float3(p*11.,t*.061)).g;
	col=lerp(col,lerp(float3(.77,.23,.049),float3(1.,.88,.42),sunTex),disk(r-.077));
	col+=gold*(.91*bell(r-.078,96.)+.33*bell(r-.083,10.));
	return col;
}

float3 lotus(float2 p,float t,float3 sky)
{
	float r=length(p),a=atan2(p.y,p.x+.00001);
	float3 light=normalize(float3(-.51,.73,.64));
	float3 col=sky;
	[branch] if(r<.66) { // the longest petal ends at .56
	[unroll] for(int i=0;i<5;++i) {
		float f=float(i);
		float petals=12.-f;
		float phase=petals*(a+(.154-.049*f)*t+.38*f+.17*sin(t*.92+f*.38)+.51*r);
		float u=frac(phase*.159154943+.5)*2.-1.;
		float expansion=.857+.173*sin(1.42*t-.92*f);
		float size=(.546-.091*f)*expansion;
		float v=r/size;
		float profile=pow(saturate(4.*v*(1.-v)),.87);
		float cut=(abs(u)-profile*.964)*(.14*size)+max(0.,r-size);
		float edge=1.-smoothstep(-.002,.002,cut);
		float crease=u/max(.045,profile);
		float3 n=normalize(float3(spin(float2(1.32*v-.53,clamp(crease,-1.,1.)*.74-.43*sign(u)),a),1.));
		float diff=saturate(dot(n,light));
		float spec=pow(saturate(dot(n,normalize(float3(-.31,.37,1.)))),49.);
		float filaments=pow(abs(cos(55.*u+14.*v+sin(14.*v))),16.);
		float veins=bell(abs(u)-.76*frac(v*7.),73.);
		float3 tip=lerp(float3(.952,.27,.59),float3(.29,.95,.97),.5+.5*sin(.51*t+f*.56+2.23*v));
		float3 base=lerp(float3(.083,.017,.179),tip,sqrt(saturate(v)));
		float3 silk=base*(.36+.66*diff+.11*filaments+.15*veins)+.52*spec;
		silk+=float3(.95,.59,.31)*(.54*bell(cut,308.)+.41*bell(u,60.));
		silk*=1.-.51*bell(v-.16,4.);
		col=lerp(col,silk,edge*.967);
	}
	float2 dust=float2(48.*a-2.06*t,182.*r);
	col+=float3(1.,.66,.23)*(.64*bell(r-.052+.013*sin(dust.x),175.)+sparkle(p));
	}
	return col;
}
)HLSL";
	src += R"HLSL(
float3 scene(float3 dir,float2 facing,float t,int id,float pixelWidth)
{
	Air air=skyAir(id,facing);
	float3 base=atmosphere(dir,air,id,t);
	float f=dot(dir.xy,facing);
	float side=dot(dir.xy,float2(facing.y,-facing.x));
	float z=f*.88295+dir.z*.46947;
	float2 p=float2(side,dir.z*.88295-f*.46947)/max(z,.10);
	float3 col=base;
	if (id==6) col=aurora(dir,p,t,col,z);
	else if (z>.52) {
		[branch] if (id==1) col=moth(p,t,col);
		else if (id==2) col=prism(p,t,col);
		else if (id==3) col=dragon(p,t,col,pixelWidth);
		else if (id==4) col=eclipse(p,t,col);
		else if (id==5) col=armillary(p,t,col);
		else if (id==7) col=saturn(p,t,col);
		else if (id==8) col=lotus(p,t,col);
		else if (id==9) col=eye(p,t,col);
		else if (id==10) col=jelly(p,t,col);
		col=lerp(base,col,smoothstep(.52,.76,z));
	}
	// Wisps in front of the silhouettes, thinning towards the zenith.
	float3 st=float3(dir.xy/(.19+max(dir.z,0.)),.1*id)+float3(t*.026,t*.008,0.);
	float4 veil=field(st*.48);
	float opacity=smoothstep(.54,.83,veil.r+.25*(field(st*1.8+veil.g*.12).r-.5));
	col=lerp(col,base+.088*air.light,opacity*.48*(1.-smoothstep(.0,.66,dir.z)));
	float3 high=max(col-.76,0.);
	return saturate(min(col,.76)+.24*(1.-exp2(-high*6.01)));
}

float4 skyPixel(float2 pos,int id)
{
	float3 dir=normalize(rayStart.xyz+pos.x*rayStepX.xyz+pos.y*rayStepY.xyz);
	float opacity=smoothstep(-.04,.115,dir.z)*smoothstep(.0,.48,rayStart.w);
	float4 color=float4(0,0,0,0);
	[branch] if(opacity>0.) // nothing to work out below the horizon
		color=float4(scene(dir,heading.xy,rayStart.w,id,length(rayStepX.xyz)),opacity);
	return color;
}
)HLSL";
	// One shader for each scene. A single one with all of them is seven times as long, and every pixel pays for it.
	for (int id = 1; id <= sky::kCount; ++id) {
		const std::string n = std::to_string(id);
		src += "[earlydepthstencil] float4 PsSky" + n + "(float4 pos : SV_POSITION) : SV_TARGET { return skyPixel(pos.xy," + n + "); }\n";
	}
	return src;
}
} // namespace mc::gfx

// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::gfx {

// Opaque world only. Geometry, sky, transparent effects and HUD retain their own pass order.
inline constexpr char kLightShader[] = R"HLSL(
cbuffer LightFrame : register(b0) {
	float4 viewRight, viewUp, viewForward, cameraOrigin;
	float4 projection, depthRange, dimensions;
	float4 sunVector, sunRadiance, skyTint, ambientLight;
	float4 haloAt[8];  // the nearest lamps
	float4 haloRgb[8]; // w = 0 ends the list
};
struct Emitter { float4 posInvR2; float4 rgbSpot; float4 dir; };
cbuffer WorldLightCB : register(b5) {
	float4 grid;
	uint4 cells[256];
	Emitter lights[128];
};
Texture2D<float4> sceneColor : register(t0);
Texture2D<float> sceneZ : register(t1);
Texture2DMS<float> sceneZMs : register(t2);
Texture2D<float4> glow : register(t3);
Texture2D<float4> softBounce : register(t10); // half the size, see PsModernSoft
Texture2D<float4> softAir : register(t11);    // x = the part of the air in the sun, y = beams, z = metres
Texture2D<float3> softLamps : register(t12);  // what the lamps throw on a surface
Texture2D<float3> softHaze : register(t13);   // what they light in the air
SamplerState linearClamp : register(s0);

float luminance(float3 rgb) { return dot(rgb,float3(.2126,.7152,.0722)); }
// The game brightens the finished picture once more (its colour filter), after this light: by up to two and a half times.
// What is white here would be burnt out there, so whatever is bright has to leave room for it. Squared, as light is counted here.
float3 laterGain() { float3 g=float3(viewRight.w,viewUp.w,viewForward.w); return g*g; }
// The sky, the far distance and everything else this light leaves alone: the same picture, but nothing in it ends up beyond white.
float3 leaveRoom(float3 c,float3 gain) { return c*rsqrt(1.+luminance(c*c)*1.2*max(gain-1.,0.)); }
// Separate bright sources before blurring, otherwise dark walls bleed into lamp halos.
// Four bilinear samples cover one 4x4 footprint. Normalized coordinates handle odd sizes.
float3 brightSource(float2 uv)
{
	float3 c=sceneColor.SampleLevel(linearClamp,uv,0.).rgb;
	float peak=max(c.r,max(c.g,c.b));
	return c*c*smoothstep(.71,.986,peak)*(.35+.65*smoothstep(.085,.49,luminance(c*c)));
}
float4 PsModernGlow(float4 p:SV_POSITION):SV_TARGET
{
	float2 uv=p.xy/ceil(dimensions.xy*.25);
	float2 d=dimensions.zw;
	float3 c=brightSource(uv+d)+brightSource(uv-d)+brightSource(uv+float2(d.x,-d.y))+brightSource(uv+float2(-d.x,d.y));
	return float4(.25*c,1.);
}
// The same picture spread out, four times smaller too: one sample of it is enough for a pixel.
float4 PsModernSpread(float4 p:SV_POSITION):SV_TARGET
{
	float2 uv=p.xy/ceil(dimensions.xy*.25);
	float2 d=dimensions.zw*max(4.75,.0068*dimensions.y);
	float3 sum=glow.SampleLevel(linearClamp,uv,0.).rgb*4.;
	[unroll] for(int i=0;i<4;++i) {
		float2 a=float2((i&1)!=0?1.:-1.,(i&2)!=0?1.:-1.)*d;
		sum+=2.*glow.SampleLevel(linearClamp,uv+a*.72,0.).rgb;
		sum+=glow.SampleLevel(linearClamp,uv+float2(a.x-a.y,a.x+a.y)*.81,0.).rgb;
	}
	return float4(sum*.0625,1.);
}
float3 unitVector(float3 v) { return v*rsqrt(max(dot(v,v),1.e-10)); }
float3 toWorld(float3 v) { return v.x*viewRight.xyz+v.y*viewUp.xyz+v.z*viewForward.xyz; }
float3 toView(float3 v) { return float3(dot(viewRight.xyz,v),dot(viewUp.xyz,v),dot(viewForward.xyz,v)); }
float3 viewRay(float2 pixel)
{
	float2 ndc=(pixel*dimensions.zw-.5)*float2(2.,-2.);
	return float3((ndc-projection.zw)*projection.xy,1.);
}
float2 projectPoint(float3 v)
{
	float2 ndc=v.xy/(projection.xy*max(.001,v.z))+projection.zw;
	return (ndc*float2(.5,-.5)+.5)*dimensions.xy;
}
bool inFrame(float2 p)
{
	return all(p>=.5) && all(p<dimensions.xy-.5);
}
float rawZ(int2 p,bool ms)
{
	return ms ? sceneZMs.Load(p,0) : sceneZ.Load(int3(p,0));
}
float linearDepth(float z)
{
	return z>1.e-6 ? min(10000.,depthRange.x/max(z+depthRange.y,1.e-6)) : 10000.;
}
float linearZ(int2 p,bool ms)
{
	return linearDepth(rawZ(p,ms));
}
float3 readLight(int2 p)
{
	float3 c=sceneColor.Load(int3(p,0)).rgb;
	return c*c;
}
float3 neighbour(float2 p, bool ms)
{
	return viewRay(p)*linearZ(int2(p),ms);
}
float3 normalAt(float2 p,float3 center,bool ms)
{
	// The shorter depth difference avoids bridging a foreground edge to the sky.
	float3 a=neighbour(p+float2(1,0),ms)-center;
	float3 b=center-neighbour(p-float2(1,0),ms);
	float3 c=neighbour(p+float2(0,1),ms)-center;
	float3 d=center-neighbour(p-float2(0,1),ms);
	float3 n=cross(abs(a.z)<abs(b.z)?a:b,abs(c.z)<abs(d.z)?c:d);
	return unitVector(dot(n,center)>0. ? -n:n);
}

// Ray distance grows quadratically so the nearest footsteps and kerbs get the most samples.
float visibility(float3 pos,float3 n,float3 light,float reach,bool ms)
{
	float bias=.026+.0016*pos.z;
	float3 origin=pos+n*bias;
	float occ=0.;
	// Screen-locked interleaving avoids a stack of hard copies of the same silhouette.
	float phase=frac(52.982*frac(dot(floor(projectPoint(pos)),float2(.06711,.00584))));
	[unroll] for(int i=0;i<7;++i) {
		float u=(float(i)+.21+.72*phase)/7.;
		float3 probe=origin+light*(reach*u*u+bias);
		float2 px=projectPoint(probe);
		if(probe.z>.14 && inFrame(px)) {
			float delta=probe.z-linearZ(int2(px),ms);
			float hit=smoothstep(.38*bias,1.62*bias,delta)*(1.-smoothstep(.13+bias,.42+.27*u+bias,delta));
			occ+=hit*(1.-.65*u*u);
		}
	}
	return exp2(-occ*1.334);
}

// Use the captured scene colour as incident radiance, rejecting light behind the receiver.
// Integrate clear depth along the projected ray. Buildings and tree crowns break up the shaft.
float shafts(float2 pixel,float3 l,float3 eye,float z,bool ms)
{
	float alignSun=dot(l,-eye);
	if(l.z<=.15 || alignSun<=.65 || sunVector.w<.16) return 0.;
	float2 toSun=projectPoint(l)-pixel;
	float exposure=0.;
	float phase=frac(52.982*frac(dot(pixel,float2(.06711,.00584))));
	[unroll] for(int k=0;k<9;++k) {
		float t=(float(k)+phase)/9.;
		float2 q=pixel+toSun*t;
		if(inFrame(q)) exposure+=step(9999.,linearZ(int2(q),ms))*(1.-.45*t);
	}
	return exposure*.143*sunVector.w*smoothstep(.65,1.,alignSun)*smoothstep(.5,45.,z)*(.036+.163*pow(saturate(alignSun),14.));
}
float4 gatherBounce(float2 pixel,float3 pos,float3 n,bool ms)
{
	float radius=clamp(1.27*dimensions.y/(abs(projection.y)*pos.z),3.,.074*dimensions.y);
	float4 radiance=float4(0.,0.,0.,0.);
	float2 offset=float2(.86,.51);
	[unroll] for(int j=0;j<6;++j) {
		float2 px=floor(pixel+offset*(.24+.14*j)*radius)+.5;
		if(inFrame(px)) {
			float3 d=neighbour(px,ms)-pos;
			float r2=dot(d,d);
			float cosine=saturate(dot(n,d)*rsqrt(max(.001,r2))-.032);
			float w=cosine*saturate(1.-r2*.081)/(1.+r2*.64);
			radiance+=float4(readLight(int2(px)),1.)*w;
		}
		offset=float2(-.7374*offset.x-.6755*offset.y,.6755*offset.x-.7374*offset.y);
	}
	return radiance*.1667;
}

)HLSL"
// The shadows of the sun: maps of the city drawn from where the sun stands, see retained_sun.cpp and SunShadowCb.
R"HLSL(
struct SunMapPlace { float4 right,up,away,centre; };
cbuffer SunShadowCB : register(b1) {
	SunMapPlace sunMap[3];
	float4 sunWay;  // xyz = the way the light travels, w = how strong the shadows are
	float4 sunMisc; // x = where they end, y = something moves, z = lamps have shadows, w = it is the moon
	float4 lampAt[4];  // w = how much of the shadow is shown
	uint4 lampIndex;   // in the list of lights
	float4 lampMoves;  // something moves under it
	float4 lampMap;    // x = metres to parts of the picture one metre below the lamp, depth = y + z / metres, w = nearest metre
	float4 rain;       // x = how wet the asphalt is, its depth = y + z / metres
};
Texture2D<float> sunMapNear   : register(t4);
Texture2D<float> sunMapFar    : register(t5);
Texture2D<float> sunMapMoving : register(t6);
Texture2DArray<float> lampStill  : register(t7);
Texture2DArray<float> lampMoving : register(t8);
Texture2D<float> roadDepth : register(t9);
SamplerComparisonState sunCompare : register(s1);
SamplerState sunPoint : register(s2);

// Points of a sunflower: the same room for each of them, whatever their number.
float2 sunSpiral(int i,float count,float turn)
{
	float a=2.39996323*float(i)+turn;
	float2 d; sincos(a,d.y,d.x);
	return d*sqrt((float(i)+.5)/count);
}
float3 sunPlace(int k,float3 rel)
{
	return float3(dot(rel,sunMap[k].right.xyz),dot(rel,sunMap[k].up.xyz),dot(rel,sunMap[k].away.xyz))+.5;
}
float sunEdge(float3 q) { return 2.*max(abs(q.x-.5),abs(q.y-.5)); }
float sunMapLight(Texture2D<float> map,int k,float3 q,float turn,float widest)
{
	float inv=sunMap[k].right.w,texel=sunMap[k].centre.w,metres=sunMap[k].up.w;
	// How far the thing in front is: a pole near the ground gives a sharp edge, a roof far above a soft one.
	float gap=0.,found=0.;
	[unroll] for(int i=0;i<6;++i) {
		// Closer together in the middle, or a thin post slips through.
		float a=2.39996323*float(i)+turn;
		float4 d=q.z-map.GatherRed(sunPoint,q.xy+float2(cos(a),sin(a))*((float(i)+.4)/6.*widest*inv));
		float4 hit=step(.04/metres,d);
		gap+=dot(d,hit); found+=dot(hit,1.);
	}
	if(found<.5) return 1.;
	if(found>23.5) return 0.; // everything around is in the shadow, no edge to soften
	gap=gap/found*metres;
	// Half a degree of sun, a bit more than the real one: the maps are not fine enough for less.
	float r=clamp(gap*.011,1.15*texel,widest);
	float sum=0.;
	[unroll] for(int j=0;j<16;++j)
		sum+=map.SampleCmpLevelZero(sunCompare,q.xy+sunSpiral(j,16.,turn)*r*inv,q.z);
	return sum*.0625;
}
// 1 = in the sun, 0 = in the shadow.
float sunShadow(float3 world,float3 normal,float nl,float z,float2 pixel)
{
	[branch] if(sunWay.w<=0. || z>=sunMisc.x) return 1.;
	float turn=2.39996323*frac(52.9829189*frac(dot(floor(pixel),float2(.06711056,.00583715)))); // one step of the spiral is enough
	float slope=1.+1.6*sqrt(saturate(1.-nl*nl));
	float3 q=sunPlace(0,world-sunMap[0].centre.xyz+normal*(sunMap[0].centre.w*slope)-sunWay.xyz*.02);
	float edge=sunEdge(q),lit=1.;
	[branch] if(edge<.97) lit=sunMapLight(sunMapNear,0,q,turn,.4);
	[branch] if(edge>.85) {
		q=sunPlace(1,world-sunMap[1].centre.xyz+normal*(sunMap[1].centre.w*slope)-sunWay.xyz*.05);
		float outside=sunEdge(q),wide=1.;
		[branch] if(outside<.985) wide=lerp(sunMapLight(sunMapFar,1,q,turn,.7),1.,smoothstep(.93,.985,outside));
		lit=lerp(lit,wide,smoothstep(.85,.97,edge));
	}
	[branch] if(sunMisc.y>0. && lit>.004) {
		q=sunPlace(2,world-sunMap[2].centre.xyz+normal*(sunMap[2].centre.w*slope)-sunWay.xyz*.02);
		edge=sunEdge(q);
		[branch] if(edge<.98) lit=min(lit,lerp(sunMapLight(sunMapMoving,2,q,turn,.25),1.,smoothstep(.86,.98,edge)));
	}
	return lerp(lit,1.,smoothstep(.72*sunMisc.x,sunMisc.x,z));
}
// The same for a lamp: its map looks straight down, see lamps.h.
float lampTaps(Texture2DArray<float> map,float k,float2 uv,float below,float texel,float turn)
{
	float d=lampMap.y+lampMap.z/max(below-.05,lampMap.w);
	float inv=.5*lampMap.x/below;
	float gap=0.,found=0.;
	[unroll] for(int i=0;i<4;++i) {
		float4 z=map.GatherRed(sunPoint,float3(uv+sunSpiral(i,4.,turn)*.3*inv,k));
		float4 hit=step(z,d-.0003);
		gap+=dot(lampMap.z/min(z-lampMap.y,-1.e-4),hit); found+=dot(hit,1.);
	}
	if(found<.5) return 1.;
	gap/=found;
	float r=max(clamp(.17*(below-gap)/max(gap,.5),.02,.45)*inv,1.2*texel);
	float sum=0.;
	[unroll] for(int j=0;j<8;++j) sum+=map.SampleCmpLevelZero(sunCompare,float3(uv+sunSpiral(j,8.,turn)*r,k),d);
	return sum*.125;
}
float lampShadow(uint idx,float3 world,float3 normal,float2 pixel)
{
	bool4 mine=lampIndex==idx;
	[branch] if(!any(mine)) return 1.;
	uint k=mine.x?0u:mine.y?1u:mine.z?2u:3u;
	float3 rel=world+normal*.04-lampAt[k].xyz;
	float below=-rel.z;
	[branch] if(lampAt[k].w<=0. || below<=lampMap.w) return 1.;
	float2 uv=rel.xy*lampMap.x/below*float2(.5,-.5);
	float edge=2.*max(abs(uv.x),abs(uv.y));
	[branch] if(edge>=.99) return 1.;
	float turn=2.39996323*frac(52.9829189*frac(dot(floor(pixel),float2(.06711056,.00583715)))); // one step of the spiral is enough
	float lit=lampTaps(lampStill,float(k),uv+.5,below,1./1024.,turn);
	[branch] if(lit>.004 && lampMoves[k]>0.) lit=min(lit,lampTaps(lampMoving,float(k),uv+.5,below,1./768.,turn));
	return lerp(1.,lit,lampAt[k].w*(1.-smoothstep(.86,.99,edge)));
}
// How much of the air between the eye and a place is in the sun.
float sunAir(float3 eyePos,float3 ray,float z,float2 pixel)
{
	float phase=frac(52.9829189*frac(dot(floor(pixel),float2(.06711056,.00583715))));
	float reach=min(z,90.),sum=0.;
	[unroll] for(int i=0;i<8;++i) {
		float3 q=sunPlace(1,eyePos+ray*(reach*(float(i)+phase)*.125)-sunMap[1].centre.xyz);
		sum+=sunEdge(q)<.98 ? sunMapFar.SampleCmpLevelZero(sunCompare,q.xy,q.z) : 1.;
	}
	return sum*.125;
}
)HLSL"
R"HLSL(
// What the lamps throw on a surface, whatever its colour is. No highlights: the city is matte.
float3 lampLight(float3 pos,float3 n,float2 pixel,bool ms)
{
	if(grid.z<=0. || grid.w<=0.) return float3(0.,0.,0.);
	float3 wn=toWorld(n);
	float3 worldPos=toWorld(pos)+cameraOrigin.xyz;
	float2 cell=(worldPos.xy-grid.xy)*grid.zw;
	if(any(cell<0.) || any(cell>=16.)) return float3(0.,0.,0.);
	uint4 masks=cells[uint(cell.y)*16u+uint(cell.x)];
	float3 sum=float3(0.,0.,0.);
	float strongest=0.;
	float3 keyDir=float3(0.,0.,0.);
	float keyDistance=0.;
	float3 keyTerm=float3(0.,0.,0.);
	bool keyMapped=false;
	[loop] for(uint word=0u;word<4u;++word) {
		uint bits=masks[word];
		[loop] while(bits!=0u) {
			uint idx=32u*word+uint(firstbitlow(bits));
			bits&=bits-1u;
			float4 source=lights[idx].posInvR2;
			float3 delta=source.xyz-worldPos;
			float r2=dot(delta,delta);
			float falloff=saturate(1.-r2*source.w);
			float3 worldL=unitVector(delta);
			float nl=saturate(dot(wn,worldL));
			if(falloff*nl<=0.) continue;
			float4 color=lights[idx].rgbSpot;
			float cone=color.w>0. ? smoothstep(.50,.98,-dot(worldL,lights[idx].dir.xyz)) : 1.;
			// Measured against the reach of the lamp: one on a post of seven metres has to light the road below it.
			float3 term=max(color.rgb,0.)*(falloff*falloff*cone*lerp(1.,3.,ambientLight.w)*nl/(1.+6.5*r2*source.w));
			float power=luminance(term);
			bool mapped=false;
			[branch] if(sunMisc.z>0. && power>.004) {
				float open=lampShadow(idx,worldPos,wn,pixel);
				mapped=any(lampIndex==idx);
				term*=open; power*=open;
			}
			if(power>strongest) {
				keyTerm=term; keyMapped=mapped; keyDir=worldL; strongest=power; keyDistance=sqrt(r2);
			}
			sum+=term;
		}
	}
	[branch] if(strongest>.02 && !keyMapped) sum-=keyTerm*.75*(1.-visibility(pos,n,toView(keyDir),min(keyDistance,2.8),ms));
	return sum;
}
float arc(float x)
{
	float a=abs(x),t=min(a,1.)/max(a,1.),s=t*t;
	float r=t*(.99997726+s*(-.33262347+s*(.19354346+s*(-.11643287+s*(.05265332-s*.01172120)))));
	r=a>1.?1.57079633-r:r;
	return x<0.?-r:r;
}
// Light in the air around a lamp: 1 / distance^2 along the ray of the eye in closed form, cut off softly.
float3 lampAir(float3 ray,float reach)
{
	float3 sum=float3(0.,0.,0.);
	[loop] for(int i=0;i<8;++i) {
		if(haloRgb[i].w<=0.) break;
		float3 o=cameraOrigin.xyz-haloAt[i].xyz;
		float b=dot(o,ray),c2=max(dot(o,o)-b*b,0.)+.09;
		float side=saturate(1.-c2*.0085);
		[branch] if(side>0.) {
			float inv=rsqrt(c2);
			sum+=haloRgb[i].rgb*((arc((reach+b)*inv)-arc(b*inv))*inv*side*side);
		}
	}
	return sum;
}
// The long streaks that lamps leave on wet asphalt. They come from far away, so this does not ask for the reach of a lamp.
float3 lampStreaks(float3 world,float3 wn,float3 away)
{
	float3 sum=float3(0.,0.,0.);
	[loop] for(int i=0;i<8;++i) {
		if(haloRgb[i].w<=0.) break;
		float3 delta=haloAt[i].xyz-world;
		float r2=dot(delta,delta);
		float3 L=delta*rsqrt(r2);
		float3 h=unitVector(L+away);
		float f=.04+.96*pow(1.-saturate(dot(h,away)),5.);
		sum+=haloRgb[i].rgb*(pow(saturate(dot(wn,h)),150.)*6.3*f*saturate(3.*dot(wn,L))*60./(20.+r2));
	}
	return sum;
}
// Wet asphalt is a dull mirror. Follows the reflected ray through the picture.
float4 wetMirror(float3 pos,float3 n,float3 dir,bool ms)
{
	float3 origin=pos+n*(.03+.002*pos.z);
	float from=.05;
	[loop] for(int j=1;j<=14;++j) {
		float u=float(j)/14.;
		float to=.12+u*u*(10.+1.1*pos.z);
		float3 probe=origin+dir*to;
		float2 px=projectPoint(probe);
		if(probe.z<.15 || !inFrame(px)) break;
		float delta=probe.z-linearZ(int2(px),ms);
		if(delta>0. && delta<.3+1.3*(to-from)) {
			float lo=from,hi=to;
			[unroll] for(int k=0;k<4;++k) {
				float mid=.5*(lo+hi);
				probe=origin+dir*mid;
				if(probe.z>linearZ(int2(projectPoint(probe)),ms)) hi=mid; else lo=mid;
			}
			px=projectPoint(origin+dir*hi);
			float2 uv=px*dimensions.zw;
			float2 edge=min(uv,1.-uv);
			float3 c=readLight(int2(px))+1.6*glow.SampleLevel(linearClamp,uv,0.).rgb;
			return float4(c,saturate(min(edge.x,edge.y)*8.)*(1.-u*u*u));
		}
		from=to;
	}
	return float4(0.,0.,0.,0.);
}
// 1 where the picture shows asphalt: there the asphalt, drawn alone, has the same depth. See retained_roads.cpp.
float asphalt(float2 pixel,float z)
{
	float4 d=roadDepth.GatherRed(sunPoint,pixel*dimensions.zw);
	float4 gap=abs(rain.z/min(d-rain.y,-1.e-5)-z);
	return step(min(min(gap.x,gap.y),min(gap.z,gap.w)),.05+.02*z);
}
float patch(float2 p)
{
	float2 i=floor(p),f=p-i;
	f=f*f*(3.-2.*f);
	float4 a=frac(float4(i,i+1.)*.1031),h;
	h=float4(a.x+a.y*57.31,a.z+a.y*57.31,a.x+a.w*57.31,a.z+a.w*57.31);
	h=frac(sin(h*12.9898+4.1)*4375.5453);
	return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}
// What changes slowly over the picture is worked out for every second pixel of every second row.
// `dark` = there may be lamps, a moon or rain. A bright dry day has a shader of its own, half as long.
struct Soft { float4 bounce,air; float3 lamps,haze; };
Soft softTerms(float2 at,bool ms,bool dark)
{
	float2 pixel=clamp(floor(at)*2.+.5,1.5,dimensions.xy-1.5);
	float z=linearZ(int2(pixel),ms);
	Soft o;
	o.bounce=float4(0.,0.,0.,0.);
	o.air=float4(1.,0.,z,0.);
	o.lamps=o.haze=float3(0.,0.,0.);
	float3 ray=viewRay(pixel);
	[branch] if(dark && ambientLight.w>0. && haloRgb[0].w>0.) o.haze=lampAir(toWorld(unitVector(ray)),min(z*length(ray),90.));
	[branch] if(z>.15 && z<depthRange.z) {
		float3 p=ray*z;
		float3 eye=unitVector(-p);
		float3 n=normalAt(pixel,p,ms);
		bool moonlit=dark && sunMisc.w>0.;
		o.bounce=gatherBounce(pixel,p,n,ms);
		o.air.y=shafts(pixel,toView(moonlit?-sunWay.xyz:sunVector.xyz),eye,z,ms);
		[branch] if(!moonlit && sunWay.w>0. && sunVector.w*(1.-.78*ambientLight.w)>.02)
			o.air.x=sunAir(cameraOrigin.xyz,toWorld(-eye),z,pixel);
		if(dark) o.lamps=lampLight(p,n,pixel,ms);
	}
	return o;
}
void PsModernSoft(float4 p:SV_POSITION,out float4 a:SV_TARGET0,out float4 b:SV_TARGET1) { Soft o=softTerms(p.xy,false,false); a=o.bounce; b=o.air; }
void PsModernSoftMs(float4 p:SV_POSITION,out float4 a:SV_TARGET0,out float4 b:SV_TARGET1) { Soft o=softTerms(p.xy,true,false); a=o.bounce; b=o.air; }
void PsModernSoftDark(float4 p:SV_POSITION,out float4 a:SV_TARGET0,out float4 b:SV_TARGET1,out float4 c:SV_TARGET2,out float4 d:SV_TARGET3)
{
	Soft o=softTerms(p.xy,false,true);
	a=o.bounce; b=o.air; c=float4(o.lamps,1.); d=float4(o.haze,1.);
}
void PsModernSoftDarkMs(float4 p:SV_POSITION,out float4 a:SV_TARGET0,out float4 b:SV_TARGET1,out float4 c:SV_TARGET2,out float4 d:SV_TARGET3)
{
	Soft o=softTerms(p.xy,true,true);
	a=o.bounce; b=o.air; c=float4(o.lamps,1.); d=float4(o.haze,1.);
}
// Takes the four halves around a pixel. At the edge of a thing only those that lie on it count.
Soft softAt(float2 pixel,float z,bool dark)
{
	float2 size=ceil(dimensions.xy*.5);
	float2 at=(pixel-.5)*.5;
	float2 uv=(at+.5)*rcp(size);
	float4 gap=abs(softAir.GatherBlue(linearClamp,uv)-z);
	Soft o;
	o.lamps=o.haze=float3(0.,0.,0.);
	[branch] if(all(gap<.05+z*(.04+.0015*min(z,100.)))) {
		o.bounce=softBounce.SampleLevel(linearClamp,uv,0.);
		o.air=softAir.SampleLevel(linearClamp,uv,0.);
		if(dark) { o.lamps=softLamps.SampleLevel(linearClamp,uv,0.); o.haze=softHaze.SampleLevel(linearClamp,uv,0.); }
	} else {
		float2 base=floor(at),part=at-base;
		float total=0.;
		o.bounce=o.air=float4(0.,0.,0.,0.);
		[unroll] for(int i=0;i<4;++i) {
			float2 side=float2(i&1,i>>1);
			int3 texel=int3(min(base+side,size-1.),0);
			float4 air=softAir.Load(texel);
			float2 close=lerp(1.-part,part,side);
			float w=(close.x*close.y+.02)/(.03*z+abs(air.z-z));
			o.bounce+=w*softBounce.Load(texel); o.air+=w*air; total+=w;
			if(dark) { o.lamps+=w*softLamps.Load(texel); o.haze+=w*softHaze.Load(texel); }
		}
		total=1./total;
		o.bounce*=total; o.air*=total; o.lamps*=total; o.haze*=total;
	}
	return o;
}
float4 relight(float2 pixel,bool ms,bool dark)
{
	// The outermost row has no neighbours to take a normal from, so it repeats the one beside it.
	pixel=clamp(pixel,1.5,dimensions.xy-1.5);
	int2 ip=int2(pixel);
	// Reuse sample zero for both the surface depth and the MSAA edge test.
	float rev=rawZ(ip,ms);
	float z=linearDepth(rev);
	float night=dark?ambientLight.w:0.;
	bool lamps=dark && night>0. && haloRgb[0].w>0.;
	float haze=.019*night;
	float3 gain=laterGain();
	bool airOnly=z<=.15 || z>=depthRange.z;
	if(ms && !airOnly) {
		// Preserve mixed-coverage MSAA silhouettes and samples straddling the sky.
		uint width,height,count;
		sceneZMs.GetDimensions(width,height,count);
		[loop] for(uint sampleId=1;sampleId<count;++sampleId)
			if(abs(rev-sceneZMs.Load(ip,sampleId))>max(1.e-6,rev*.018)) { airOnly=true; break; }
	}
	[branch] if(airOnly) {
		// The sky and the edges of things keep their colour, only the light of the lamps in front of them is added.
		float3 c=leaveRoom(sceneColor.Load(int3(ip,0)).rgb,gain);
		// No discard in here: behind a loop some drivers write black instead.
		[branch] if(lamps) {
			float3 air=haze*softAt(pixel,z,true).haze;
			c=max(air.r,max(air.g,air.b))<.0004?c:sqrt(c*c+air);
		}
		return float4(c,1.);
	}
	float3 p=viewRay(pixel)*z;
	float3 eye=unitVector(-p);
	float3 n=normalAt(pixel,p,ms);
	float3 wn=toWorld(n);
	float3 src=sceneColor.Load(int3(ip,0)).rgb;
	float3 diffuse=src*src;
	// Rain darkens the asphalt and only the asphalt.
	float wet=0.;
	[branch] if(dark && rain.x>0. && wn.z>.9 && z<75.) wet=rain.x*asphalt(pixel,z)*(1.-smoothstep(45.,75.,z));
	diffuse*=1.-.34*wet;
	float brightness=luminance(diffuse);
	float skyWeight=saturate(.51+.48*wn.z);
	float3 fill=lerp(float3(.925,.955,1.),skyTint.rgb,skyTint.w);
	float3 hemi=lerp(float3(.56,.413,.32),fill,skyWeight);
	bool moonlit=dark && sunMisc.w>0.;
	float moon=moonlit?sunWay.w:0.;
	float3 l=toView(moonlit?-sunWay.xyz:sunVector.xyz);
	// Leaves and grass: matte, and the sun shines through them, so their light wraps around.
	float leaf=smoothstep(.06,.30,(src.g-max(src.r,src.b))/max(src.g,.05));
	float nl=saturate(lerp(dot(l,n),.34+.6*dot(l,n),leaf*sunWay.w));
	float direct=nl*(moonlit?moon:sunVector.w);
	float shade=1.;
	float real=sunWay.w;
	[branch] if(direct>.01 && real>0.) shade=lerp(1.,sunShadow(toWorld(p)+cameraOrigin.xyz,wn,nl,z,pixel),real);
	// The short ray only stands in until the maps are there: next to them it would dot the thin shadows.
	[branch] if(real<.99 && shade>.02 && direct>.01 && z<80.) shade=min(shade,lerp(visibility(p,n,l,min(4.,.85+z*.17),ms),1.,real));
	// Let warm grazing sunlight separate from cool skylight at dawn and sunset.
	real-=moon;
	direct=moonlit?0.:direct;
	float grazing=1.-smoothstep(.04,.54,sunVector.z);
	float3 solarTint=lerp(float3(1.04,.965,.86),float3(1.32,.80,.47),grazing);
	float3 sunlight=lerp(solarTint,sunRadiance.rgb,.47);
	Soft soft=softAt(pixel,z,dark);
	float4 bounce=soft.bounce;
	float3 lit=diffuse*(.737+.172*hemi+.118*ambientLight.rgb);
	float daylight=sunVector.w*(1.-.78*night);
	// The light of flat ground in the full sun, for the curve below.
	float open=max(.55,sunVector.z)*luminance(sunlight);
	float most=.737+.172*luminance(fill)+.118*luminance(ambientLight.rgb)+(moonlit?0.:.699*open*sunVector.w);
	lit*=lerp(float3(1.,1.,1.),float3(.837,.90,.991),daylight*(1.-nl*shade));
	lit*=(1.-.45*bounce.a)*(1.-.48*daylight*sqrt(nl)*(1.-shade));
	lit+=diffuse*sunlight*direct*shade*.699;
	// With the maps the light of the sky and the light of the sun are two things: a shadow keeps the first and loses the second.
	[branch] if(real>0.) {
		float3 dome=lerp(float3(.49,.455,.43),lerp(float3(.50,.60,.76),fill*.68,skyTint.w*.55),skyWeight);
		dome*=1.+.4*brightness*brightness; // snow lights its own shadows
		float3 split=diffuse*(.88*dome*(1.-.5*bounce.a)+sunlight*(1.85*nl*shade));
		lit=lerp(lit,split,real);
		most=lerp(most,.88*luminance(dome)+1.85*open,real);
	}
	// By night the same with the moon: the sky of the chosen picture colours everything, the moon draws the shadows.
	[branch] if(moon>0.) {
		float3 dome=lerp(float3(.47,.46,.48),lerp(float3(.55,.63,.78),fill*(.77/luminance(fill)),saturate(1.35*skyTint.w)),skyWeight);
		float3 beam=lerp(float3(.74,.86,1.06),fill*(.86/luminance(fill)),saturate(.9*skyTint.w));
		lit=lerp(lit,diffuse*(.92*dome*(1.-.5*bounce.a)+1.5*beam*nl*shade),moon);
		most=lerp(most,.92*luminance(dome)+1.11*luminance(beam),moon);
	}
	lit+=hemi*(.012-.008*night)*skyWeight*(.16+.84*saturate(brightness*5.));
	lit+=bounce.rgb*(src+.074)*.89;
	// The picture was lit once already: snow is almost white in it, and twice the light would leave nothing but white.
	// The brighter a surface, the less it gains. Sun and shadow lose the same, so the shadow stays as deep as it was.
	// Each colour on its own: a filter that makes everything orange must not turn the snow into sand.
	// A grey road is left almost as it is: only what is really bright has to give way.
	lit/=1.+brightness*brightness/(brightness+.06)*max(most*lerp(luminance(gain).xxx,gain,.85)*lerp(1.4,1.2,night)-1.,0.);

	// No roughness buffer exists in D3D9. Keep the approximation deliberately weak on matte surfaces.
	float contrast=max(src.r,max(src.g,src.b))-min(src.r,min(src.g,src.b));
	float gloss=saturate(.084+.31*brightness+.25*contrast+.183*night)*(1.-.8*leaf)*(1.-smoothstep(.45,.8,wn.z)); // the ground is matte
	float3 halfDir=unitVector(l+eye);
	float highlight=pow(saturate(dot(n,halfDir)),18.+72.*gloss);
	lit+=sunlight*highlight*(.061+.51*gloss)*direct*shade/gain;
	// The night colours of the game are already dark. A lamp brings the surface back, a plain grey would lie on it like fog.
	lit+=soft.lamps*(diffuse*(.66+2.6*night)+lerp(.066,.014,night));
	[branch] if(wet>.01) {
		float3 world=toWorld(p)+cameraOrigin.xyz;
		float pool=smoothstep(.47,.62,.68*patch(world.xy*.33)+.32*patch(world.xy*1.37));
		float3 flat=unitVector(lerp(wn,float3(0.,0.,1.),pool)),m=toView(flat);
		float mirror=wet*lerp(.4,1.,pool)*(.03+.97*pow(1.-saturate(dot(m,eye)),5.));
		float4 seen=wetMirror(p,m,reflect(-eye,m),ms);
		lit=lerp(lit,lerp(fill*lerp(.55,.045,night),seen.rgb,seen.a),mirror);
		lit+=wet*lerp(.5,1.,pool)*lampStreaks(world,flat,toWorld(eye));
	}
	lit+=glow.SampleLevel(linearClamp,pixel*dimensions.zw,0.).rgb*(.031+.19*night)*(1.-smoothstep(.26,.83,brightness));
	float mist=daylight*(1.-exp2(-z*.016))*(.27+.73*saturate(dot(l,-eye)));
	float3 dust=lerp(fill,sunlight,.61)*.39/gain;
	float3 beams=sunlight*soft.air.y/gain;
	[branch] if(real>0. && daylight>.02) {
		// Haze glows only where the sun reaches it. Between houses and under trees that is what draws the beams.
		float air=soft.air.x;
		dust*=lerp(1.,.42+.82*air,real);
		beams*=lerp(1.,air,real);
	}
	lit=lerp(lit,dust,mist*.15);
	lit+=beams;
	// Compress excess energy only in the shoulder. Preserve emissive surfaces and the game's fog.
	float3 shown=lit*gain;
	float peak=max(shown.r,max(shown.g,shown.b));
	float shoulder=max(0.,peak-.78);
	lit*=(peak-shoulder+.22*shoulder/(.22+shoulder))/max(.00001,peak);
	float fade=1.-smoothstep(.61*depthRange.z,depthRange.z,z);
	// By night a bright spot is a lamp or a window. By day it is a white wall, and a shadow falls on that too.
	// White ground is snow at any hour: left as it was, it would be one white sheet without a shape or a shadow.
	float wall=1.-smoothstep(.45,.8,wn.z);
	fade*=1.-lerp(.86,.35,real)*wall*smoothstep(lerp(.61,.90,real),.995,brightness);
	// A lit window on a wall is far below white, and moonlight must not put it out. Snow on the ground is no lamp.
	fade*=1.-.9*night*smoothstep(.34,.62,brightness)*wall;
	float3 seenColor=lerp(leaveRoom(src,gain),sqrt(max(lit,0.)),fade);
	// The air is in front of everything, and it must meet the air before the sky without a seam.
	[branch] if(lamps) seenColor=sqrt(seenColor*seenColor+haze*soft.haze);
	return float4(seenColor,1.);
}

float4 PsModernLight(float4 p:SV_POSITION):SV_TARGET { return relight(p.xy,false,false); }
float4 PsModernLightMs(float4 p:SV_POSITION):SV_TARGET { return relight(p.xy,true,false); }
float4 PsModernLightDark(float4 p:SV_POSITION):SV_TARGET { return relight(p.xy,false,true); }
float4 PsModernLightDarkMs(float4 p:SV_POSITION):SV_TARGET { return relight(p.xy,true,true); }
)HLSL";
} // namespace mc::gfx

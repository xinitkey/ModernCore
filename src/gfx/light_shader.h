// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::gfx {

// Opaque world only. Geometry, sky, transparent effects and HUD retain their own pass order.
inline constexpr char kLightShader[] = R"HLSL(
cbuffer LightFrame : register(b0) {
	float4 viewRight, viewUp, viewForward, cameraOrigin;
	float4 projection, depthRange, dimensions;
	float4 sunVector, sunRadiance, skyTint, ambientLight;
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
SamplerState linearClamp : register(s0);

float luminance(float3 rgb) { return dot(rgb,float3(.2126,.7152,.0722)); }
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
float3 softGlow(float2 pixel)
{
	float2 uv=pixel*dimensions.zw;
	float2 d=dimensions.zw*max(4.75,.0068*dimensions.y);
	float3 sum=glow.SampleLevel(linearClamp,uv,0.).rgb*4.;
	[unroll] for(int i=0;i<4;++i) {
		float2 a=float2((i&1)!=0?1.:-1.,(i&2)!=0?1.:-1.)*d;
		sum+=2.*glow.SampleLevel(linearClamp,uv+a*.72,0.).rgb;
		sum+=glow.SampleLevel(linearClamp,uv+float2(a.x-a.y,a.x+a.y)*.81,0.).rgb;
	}
	return sum*.0625;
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
float linearZ(int2 p,bool ms)
{
	float z=ms ? sceneZMs.Load(p,0) : sceneZ.Load(int3(p,0));
	return z>1.e-6 ? min(10000.,depthRange.x/max(z+depthRange.y,1.e-6)) : 10000.;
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
	[unroll] for(int i=0;i<10;++i) {
		float u=(float(i)+.21+.72*phase)*.1;
		float3 probe=origin+light*(reach*u*u+bias);
		float2 px=projectPoint(probe);
		if(probe.z>.14 && inFrame(px)) {
			float delta=probe.z-linearZ(int2(px),ms);
			float hit=smoothstep(.38*bias,1.62*bias,delta)*(1.-smoothstep(.13+bias,.42+.27*u+bias,delta));
			occ+=hit*(1.-.65*u*u);
		}
	}
	return exp2(-occ*.934);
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
	[unroll] for(int j=0;j<8;++j) {
		float2 px=floor(pixel+offset*(.24+.1*j)*radius)+.5;
		if(inFrame(px)) {
			float3 d=neighbour(px,ms)-pos;
			float r2=dot(d,d);
			float cosine=saturate(dot(n,d)*rsqrt(max(.001,r2))-.032);
			float w=cosine*saturate(1.-r2*.081)/(1.+r2*.64);
			radiance+=float4(readLight(int2(px)),1.)*w;
		}
		offset=float2(-.7374*offset.x-.6755*offset.y,.6755*offset.x-.7374*offset.y);
	}
	return radiance*.125;
}

float3 localLighting(float3 pos,float3 n,float3 eye,float3 diffuse,float gloss,bool ms)
{
	if(grid.z<=0. || grid.w<=0.) return float3(0.,0.,0.);
	float3 worldPos=toWorld(pos)+cameraOrigin.xyz;
	float2 cell=(worldPos.xy-grid.xy)*grid.zw;
	if(any(cell<0.) || any(cell>=16.)) return float3(0.,0.,0.);
	uint4 masks=cells[uint(cell.y)*16u+uint(cell.x)];
	float3 sum=float3(0.,0.,0.);
	float strongest=0.;
	// The night colours of the game are already dark. A lamp brings the surface back, a plain grey would lie on it like fog.
	float3 body=diffuse*(.66+2.6*ambientLight.w)+lerp(.066,.014,ambientLight.w);
	float3 keyDir=float3(0.,0.,0.);
	float keyDistance=0.;
	float3 keyTerm=float3(0.,0.,0.);
	[loop] for(uint word=0u;word<4u;++word) {
		uint bits=masks[word];
		[loop] while(bits!=0u) {
			uint idx=32u*word+uint(firstbitlow(bits));
			bits&=bits-1u;
			float4 source=lights[idx].posInvR2;
			float3 delta=source.xyz-worldPos;
			float r2=dot(delta,delta);
			float falloff=saturate(1.-r2*source.w);
			if(falloff<=0.) continue;
			float3 worldL=unitVector(delta);
			float3 L=toView(worldL);
			float nl=saturate(dot(n,L));
			if(nl<=0.) continue;
			float4 color=lights[idx].rgbSpot;
			float cone=color.w>0. ? smoothstep(.50,.98,-dot(worldL,lights[idx].dir.xyz)) : 1.;
			float attenuation=falloff*falloff*cone/(1.+.172*r2);
			float highlight=pow(saturate(dot(n,unitVector(eye+L))),12.+68.*gloss);
			// Right beside a lamp the reflection of a point would be a round spot: a real lamp has a size.
			highlight*=r2/(r2+.7);
			float3 term=max(color.rgb,0.)*attenuation*nl*(body+1.6*gloss*highlight);
			float power=luminance(term);
			if(power>strongest) {
				keyTerm=term; keyDir=L; strongest=power; keyDistance=sqrt(r2);
			}
			sum+=term;
		}
	}
	[branch] if(strongest>.013) sum-=keyTerm*.75*(1.-visibility(pos,n,keyDir,min(keyDistance,2.8),ms));
	return sum;
}

float3 reflectedLight(float3 pos,float3 n,float3 dir,float3 environment,bool ms)
{
	float3 origin=pos+n*(.064+.0021*pos.z);
	float3 result=environment;
	// Sample the actual sky when the reflected direction is on screen and unobstructed.
	float2 skyPx=projectPoint(dir);
	if(dir.z>.1 && inFrame(skyPx) && linearZ(int2(skyPx),ms)>9999.) {
		float2 border=min(skyPx*dimensions.zw,1.-skyPx*dimensions.zw);
		result=lerp(result,readLight(int2(skyPx)),.58*saturate(min(border.x,border.y)*9.));
	}
	float prev=-.1;
	[loop] for(int j=1;j<=10;++j) {
		float u=float(j)*.1;
		float3 probe=origin+dir*(.11+u*u*(6.+.22*pos.z));
		float2 px=projectPoint(probe);
		if(probe.z<.15 || !inFrame(px)) break;
		float delta=probe.z-linearZ(int2(px),ms);
		if(delta>.02 && prev<.02 && delta<.29+u*1.2) {
			float2 edge=min(px*dimensions.zw,1.-px*dimensions.zw);
			float confidence=saturate(min(edge.x,edge.y)*10.)*(1.-u*u);
			result=lerp(result,readLight(int2(px)),confidence);
			break;
		}
		prev=delta;
	}
	return result;
}

)HLSL"
// The shadows of the sun: maps of the city drawn from where the sun stands, see retained_sun.cpp and SunShadowCb.
R"HLSL(
struct SunMapPlace { float4 right,up,away,centre; };
cbuffer SunShadowCB : register(b1) {
	SunMapPlace sunMap[3];
	float4 sunWay;  // xyz = the way the light travels, w = how strong the shadows are
	float4 sunMisc; // x = where they end, y = something moves
};
Texture2D<float> sunMapNear   : register(t4);
Texture2D<float> sunMapFar    : register(t5);
Texture2D<float> sunMapMoving : register(t6);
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
	gap=gap/found*metres;
	// Half a degree of sun, a bit more than the real one: the maps are not fine enough for less.
	float r=clamp(gap*.011,1.15*texel,widest);
	float sum=0.;
	[unroll] for(int j=0;j<12;++j)
		sum+=map.SampleCmpLevelZero(sunCompare,q.xy+sunSpiral(j,12.,turn)*r*inv,q.z);
	return sum/12.;
}
// 1 = in the sun, 0 = in the shadow.
float sunShadow(float3 world,float3 normal,float nl,float z,float2 pixel)
{
	[branch] if(sunWay.w<=0. || z>=sunMisc.x) return 1.;
	float turn=6.2832*frac(52.9829189*frac(dot(floor(pixel),float2(.06711056,.00583715))));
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
float4 relight(float2 pixel,bool ms)
{
	int2 ip=int2(pixel);
	float z=linearZ(ip,ms);
	if(z<=.15 || z>=depthRange.z || any(pixel<1.) || any(pixel>=dimensions.xy-1.)) discard;
	if(ms) {
		// Preserve mixed-coverage MSAA silhouettes and samples straddling the sky.
		uint width,height,count;
		sceneZMs.GetDimensions(width,height,count);
		float rev=sceneZMs.Load(ip,0);
		[loop] for(uint sampleId=1;sampleId<count;++sampleId)
			if(abs(rev-sceneZMs.Load(ip,sampleId))>max(1.e-6,rev*.018)) discard;
	}
	float3 p=viewRay(pixel)*z;
	float3 eye=unitVector(-p);
	float3 n=normalAt(pixel,p,ms);
	float3 wn=toWorld(n);
	float3 src=sceneColor.Load(int3(ip,0)).rgb;
	float3 diffuse=src*src;
	float brightness=luminance(diffuse);
	float facing=saturate(dot(n,eye));
	float skyWeight=saturate(.51+.48*wn.z);
	float night=ambientLight.w;
	float3 fill=lerp(float3(.925,.955,1.),skyTint.rgb,skyTint.w);
	float3 hemi=lerp(float3(.56,.413,.32),fill,skyWeight);
	float3 l=toView(sunVector.xyz);
	// Leaves and grass: matte, and the sun shines through them, so their light wraps around.
	float leaf=smoothstep(.06,.30,(src.g-max(src.r,src.b))/max(src.g,.05));
	float nl=saturate(lerp(dot(l,n),.34+.6*dot(l,n),leaf*sunWay.w));
	float direct=nl*sunVector.w;
	float shade=1.;
	float real=sunWay.w;
	[branch] if(direct>.01 && real>0.) shade=lerp(1.,sunShadow(toWorld(p)+cameraOrigin.xyz,wn,nl,z,pixel),real);
	// The maps know the large shadows, so the short ray is left with the nearest ones: a kerb, a shoe, a door handle.
	float touch=lerp(80.,26.,real);
	[branch] if(shade>.02 && direct>.01 && z<touch) shade=min(shade,lerp(visibility(p,n,l,min(4.,.85+z*.17),ms),1.,real*smoothstep(.6*touch,touch,z)));
	// Let warm grazing sunlight separate from cool skylight at dawn and sunset.
	float grazing=1.-smoothstep(.04,.54,sunVector.z);
	float3 solarTint=lerp(float3(1.04,.965,.86),float3(1.32,.80,.47),grazing);
	float3 sunlight=lerp(solarTint,sunRadiance.rgb,.47);
	float4 bounce=gatherBounce(pixel,p,n,ms);
	float3 lit=diffuse*(.737+.172*hemi+.118*ambientLight.rgb);
	float daylight=sunVector.w*(1.-.78*night);
	lit*=lerp(float3(1.,1.,1.),float3(.837,.90,.991),daylight*(1.-nl*shade));
	lit*=(1.-.45*bounce.a)*(1.-.48*daylight*sqrt(nl)*(1.-shade));
	lit+=diffuse*sunlight*direct*shade*.699;
	// With the maps the light of the sky and the light of the sun are two things: a shadow keeps the first and loses the second.
	[branch] if(real>0.) {
		float3 dome=lerp(float3(.49,.455,.43),lerp(float3(.50,.60,.76),fill*.68,skyTint.w*.55),skyWeight);
		float3 split=diffuse*(.88*dome*(1.-.5*bounce.a)+sunlight*(1.85*nl*shade));
		lit=lerp(lit,split,real);
	}
	lit+=hemi*(.012-.008*night)*skyWeight*(.16+.84*saturate(brightness*5.));
	lit+=bounce.rgb*(src+.074)*.89;

	// No roughness buffer exists in D3D9. Keep the approximation deliberately weak on matte surfaces.
	float contrast=max(src.r,max(src.g,src.b))-min(src.r,min(src.g,src.b));
	float gloss=saturate(.084+.31*brightness+.25*contrast+.183*night)*(1.-.8*leaf);
	float fresnel=pow(1.-facing,5.);
	float3 halfDir=unitVector(l+eye);
	float highlight=pow(saturate(dot(n,halfDir)),18.+72.*gloss);
	lit+=sunlight*highlight*(.061+.51*gloss)*direct*shade;
	lit+=localLighting(p,n,eye,diffuse,gloss,ms);
	float3 r=reflect(-eye,n);
	float skyView=saturate(toWorld(r).z*1.31);
	float reflection=(.019+.238*fresnel)*gloss;
	[branch] if(reflection>.009 && z<74.) {
		float3 env=fill*skyView*(.34-.19*night);
		float3 reflected=reflectedLight(p,n,r,env,ms);
		lit+=reflection*reflected;
	}
	lit+=softGlow(pixel)*(.031+.19*night)*(1.-smoothstep(.26,.83,brightness));
	float mist=daylight*(1.-exp2(-z*.016))*(.27+.73*saturate(dot(l,-eye)));
	float3 haze=lerp(fill,sunlight,.61)*.39;
	float3 beams=sunlight*shafts(pixel,l,eye,z,ms);
	[branch] if(real>0. && daylight>.02) {
		// Haze glows only where the sun reaches it. Between houses and under trees that is what draws the beams.
		float air=sunAir(cameraOrigin.xyz,toWorld(-eye),z,pixel);
		haze*=lerp(1.,.42+.82*air,real);
		beams*=lerp(1.,air,real);
	}
	lit=lerp(lit,haze,mist*.15);
	lit+=beams;
	// Compress excess energy only in the shoulder. Preserve emissive surfaces and the game's fog.
	float peak=max(lit.r,max(lit.g,lit.b));
	float shoulder=max(0.,peak-.74);
	lit*=(peak-shoulder+.26*shoulder/(.26+shoulder))/max(.00001,peak);
	float fade=1.-smoothstep(.61*depthRange.z,depthRange.z,z);
	// By night a bright spot is a lamp or a window. By day it is a white wall, and a shadow falls on that too.
	fade*=1.-.86*smoothstep(lerp(.61,.90,real),.995,brightness);
	return float4(lerp(src,sqrt(max(lit,0.)),fade),1.);
}

float4 PsModernLight(float4 p:SV_POSITION):SV_TARGET { return relight(p.xy,false); }
float4 PsModernLightMs(float4 p:SV_POSITION):SV_TARGET { return relight(p.xy,true); }
)HLSL";
} // namespace mc::gfx

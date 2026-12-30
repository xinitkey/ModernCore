// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <string>

namespace mc::gfx {

// Each entry point has a constant id. FXC strips the other skies from its bytecode.
inline void AppendPanoramas(std::string &src)
{
	src += R"HLSL(
float3 sphereNormal(float2 q)
{
	return float3(q,sqrt(saturate(1.-dot(q,q))));
}
float stoneNoise(float3 v)
{
	float4 s=field(v);
	float4 e=field(v*3.81+s.rgb*.041);
	return .53*s.r+.19*s.g+.19*e.r+.09*e.b;
}
float hazeBand(float2 p,float t)
{
	float4 f=field(float3(p*float2(.48,1.67)+float2(t*.014,0.),.61));
	return f.r+.23*(field(float3(p*2.1+f.gb*.14,.02*t)).b-.5);
}
float rainTracks(float2 p,float t)
{
	float2 q=float2(p.x-.24*p.y,p.y);
	float column=floor(q.x*242.);
	float seed=hash21(float2(column,.34));
	float2 uv=float2(q.x*242.,q.y*7.2+t*(4.+2.8*seed)+9.*seed);
	float a=hash21(floor(uv));
	float2 v=frac(uv)-float2(.29+.42*seed,.50);
	return smoothstep(.79,.99,a)*bell(v.x,6.)*bell(v.y,10.);
}

// Return strokes illuminate the nearby cloud base before fading out.
float3 tempest(float2 p,float t,float3 sky)
{
	float f=t*.244+.11;
	float phase=frac(f);
	float drift=hash21(float2(floor(f),.214));
	float strike=.141+.82*exp2(-sq((phase-.37)*11.))+.24*exp2(-sq((phase-.47)*21.));
	float2 q=p-float2(.58*(drift-.5),.046);
	float h=saturate(.51-q.y);
	float arc=.0;
	[loop] for(int i=0;i<6;++i) {
		float k=float(i);
		float start=.108*k;
		float a=field(float3(.79*h,.29,drift)).r;
		float b=field(float3(3.2*h,.21,drift)).g;
		float dx=q.x+.27*(a-.49)+.059*(b-.52)+.087*sin(9.*h+5.*drift);
		float branchSlope=(frac(.5*k)<.1?-1.:1.)*(.51+.13*k);
		dx+=max(0.,h-start)*branchSlope*min(k,1.)+.006*sin(171.*h+drift);
		float gate=smoothstep(.016,.12,h)*(1.-smoothstep(.77,.96,h));
		if(i>0) gate*=smoothstep(start,start+.016,h)*(1.-smoothstep(start+.04,start+.35,h))*.38;
		arc+=gate*(1.75*bell(dx,432.)+.537*bell(dx,73.)+.13*bell(dx,16.));
	}
	float fog=hazeBand(p,t);
	float light=bell(length(q*float2(1.,.61)),4.);
	float3 ice=float3(.56,.739,1.);
	float3 col=sky*float3(.31,.43,.67)+ice*(light*strike*(fog+.34)+arc*strike);
	return col+ice*(.28+.41*strike)*rainTracks(p,t);
}

float3 moonlight(float2 p,float t,float3 sky)
{
	float2 q=(p-float2(.08*sin(.12*t),.062))/.339;
	float3 n=sphereNormal(q);
	float3 sun=normalize(float3(-.82,.38,.27+.21*sin(.18*t)));
	float3 v=n;
	v.xz=spin(v.xz,.048*t);
	float4 maria=field(v*.38);
	float4 dust=field(v*1.647+.043*maria.rgb);
	float albedo=.719-.279*smoothstep(.466,.63,maria.r)+.32*(dust.r-.5)+.138*(dust.g-.46);
	float shade=.0;
	[loop] for(int j=0;j<3;++j) {
		float2 u=v.xy*(3.78+8.07*float(j))+float2(.39,.21)*float(j);
		float2 tile=floor(u);
		float k=hash21(tile);
		float2 delta=frac(u)-.5+.314*(float2(hash21(tile+.32),k)-.5);
		float d=length(delta)-.204*k-.015+.021*(dust.g-.47);
		float rim=bell(d,48.);
		shade+=(-.086*disk(d)+rim*(.103+dot(delta,sun.xy)*1.26))*smoothstep(.56,.93,k);
	}
	float lit=dot(n,sun)+shade*.35;
	float3 c=(albedo+shade)*float3(1.,.99,.934)*(.13+.94*sqrt(saturate(lit)));
	c+=float3(.051,.108,.172)*(.94+.21*maria.r);
	float border=length(q)-1.;
	sky+=float3(.34,.51,.79)*(.42*bell(border,4.)+.18*bell(border,29.))*saturate(.56+lit);
	c=lerp(sky,c,disk(border));
	float mist=smoothstep(.46,.72,hazeBand(p*1.6,t))*smoothstep(-.046,.32,-p.y);
	return lerp(c,float3(.41,.57,.757),mist*.49);
}

float3 volcano(float2 p,float t,float3 sky)
{
	float2 q=p+float2(.115,.116);
	float3 fire=float3(1.34,.279,.043);
	float4 rock=field(float3(q*1.1,.534));
	float ash=0.,hot=0.,trans=1.;
	[loop] for(int j=0;j<13;++j) {
		float z=float(j)*.044-.264;
		float h=q.y+.03;
		float width=.072+.36*max(h,0.);
		float3 v=float3(q.x-.59*h*h,h-.089*t,z);
		float away=length(float2(v.x,z));
		[branch] if(h<-.037 || away-width>.124) continue; // no smoke here whatever the noise says
		float4 a=field(v*.73);
		float4 b=field(v*2.147+a.rgb*.138);
		float d=away+.157*(a.r-.54)+.075*(b.g-.52);
		float opacity=saturate((width-d)*17.)*smoothstep(-.037,.061,h);
		hot+=trans*opacity*(.31+1.9*b.r)*bell(h,11.);
		ash+=trans*opacity*(.11+.39*b.r+.19*a.g);
		trans*=1.-opacity;
		[branch] if(trans<.01) break;
	}
	sky=sky*trans+float3(.627,.453,.497)*ash+fire*hot;
	float x=abs(q.x);
	float y=q.y+.62*max(x-.058,0.)-.071*(rock.g-.38);
	float4 basalt=field(float3(q*2.46,.43));
	float4 fissures=field(float3(q*5.18+.16*basalt.gb,.08*t));
	float radial=q.x/max(.046,-q.y+.046)+.19*(rock.r-.5)+.061*basalt.a;
	float vein=abs(sin(11.*radial+4.17*rock.g+.93*fissures.r));
	float3 mountain=float3(.159,.091,.123)*(.14+.68*rock.r+.43*basalt.g+.29*fissures.b);
	mountain+=fire*(bell(vein,12.)+.42*bell(vein,3.))*bell(q.y,5.)*bell(x,3.4);
	mountain+=fire*bell(y,71.)*bell(x,12.)*1.91;
	sky=lerp(sky,mountain,disk(y));
	float glow=bell(length(q*float2(.82,1.12)),9.);
	sky+=fire*glow*(.71+.19*sin(4.1*t));
	[unroll] for(int j=0;j<26;++j) {
		float k=float(j);
		float age=frac(.47*t+k*.614);
		float2 ember=q-float2(.62*age*sin(31.*k),age*(1.11+.35*cos(51.*k)-1.83*age));
		sky+=fire*bell(length(ember),311.)*(1.-age);
	}
	return sky;
}

// Near and far images of the accretion disk are bent in opposite directions.
float3 abyss(float2 p,float t,float3 sky)
{
	float2 q=spin(p,.17+.067*sin(.24*t));
	float r=max(length(q),.0001);
	float2 u=q/r;
	float3 hot=float3(1.,.467,.19);
	float3 col=sky*(1.-smoothstep(.0,.74,.49-r));
	[unroll] for(int i=0;i<2;++i) {
		float s=i==0?1.:-1.;
		float bend=.281*exp2(-sq(4.12*q.x))*(i==0?1.:-.69);
		float y=(q.y-bend)/(.108+.081*abs(q.x));
		float radial=length(float2(q.x,y));
		float angle=atan2(y,q.x+.0001);
		float3 uv=float3(cos(angle),sin(angle),radial);
		uv.xy=spin(uv.xy,-.47*t/(.32+radial)+radial*4.);
		float4 torus=field(float3(uv.xy*.284,radial*1.68));
		float trail=.48+.43*torus.g+.161*sin(109.*radial+9.*torus.r);
		float w=bell(radial-.41,6.3)*smoothstep(.14,.32,radial);
		float boost=saturate(.58-.53*u.x);
		float3 tint=lerp(float3(.77,.143,.039),float3(1.34,.95,.621),boost);
		col+=tint*w*trail*(.78+1.39*boost)*(1.01+.16*s);
	}
	float4 m=field(float3(spin(u,.42*t)*.29,r*2.16));
	float mask=r-.192;
	col=lerp(float3(.004,.003,.009),col,smoothstep(-.004,.005,mask));
	col+=hot*(.31*bell(mask,19.)+.88*bell(mask-.008,260.))*(.47+m.g);
	float width=.032+.061*abs(q.x);
	float4 nearGas=field(float3(q.x*.412-.09*t,q.y*4.,.2));
	float plane=bell(q.y+.028+.027*nearGas.r,1.56/width);
	return col+(hot+float3(.051,.174,.14))*plane*(.71+nearGas.g)*bell(q.x,1.58);
}

// The different scales are sampled obliquely. This keeps strata continuous
// from one face to the next and avoids a vertical repetition below each peak.
float ridgeHeight(float x,float depth,float salt)
{
	float3 v=float3(.61*x,depth+.24*x,salt);
	float4 a=field(v);
	float b=field(v*2.74+.03*a.bgr).r;
	float c=field(v*6.43).r;
	return .52*a.r+.275*b+.126*c+.051*a.b+.13*abs(.5-a.a);
}
float3 heights(float2 p,float t,float3 sky,int id)
{
	bool north=id==14;
	bool dunes=id==22;
	float3 fog=north?float3(.715,.82,.95):(dunes?float3(.988,.683,.394):float3(.863,.48,.325));
	float3 stone=north?float3(.102,.169,.295):(dunes?float3(.613,.277,.113):float3(.058,.076,.136));
	float3 col=sky;
	[loop] for(int i=0;i<5;++i) {
		float k=float(i);
		float x=p.x+.245*k;
		float d=.417+.115*k;
		float y=ridgeHeight(x,d,.28);
		float summit=x+.15-.074*sin(4.3*k);
		float mountain=.48*(y-.46)+max(.342-abs(summit)*.97,0.)-.117*k;
		float duneAngle=3.28*x+1.67*k+.481*sin(4.3*x+k);
		if(dunes) mountain=.126*sin(duneAngle)+.023*cos(7.1*x+.41*k)-.104*k-.071;
		if(id==30) mountain=.56*(y-.48)+.29*abs(p.x)-.392*exp2(-sq(p.x*2.62))-.078*k+.072;
		float h=p.y-mountain;
		[branch] if(h>.36) continue; // far above this ridge, not even its mist is left
		float2 face=float2(p.x-.69*sign(summit)*p.y,p.y*.59);
		float4 strata=field(float3(face*.91,d));
		float4 rock=field(float3(face*3.11,d)+strata.rgb*.118);
		float4 scree=field(float3(p*8.42,.29)+rock.rgb*.07);
		float ravine=.48*strata.a+.34*rock.r+.18*scree.b;
		float slope=1.-smoothstep(-.117,.045,summit+.35*(ravine-.45));
		float light=saturate(.61*slope+.18+.73*(rock.a-.51)+.65*(strata.r-.5)+.54*(scree.r-.5));
		float3 cliff=stone*(.42+light*.85);
		if(north) {
			float cap=smoothstep(.01,.14,p.y+.64*(ravine-.5)+.32*(scree.g-.42)-.056*k+.065);
			float3 snow=lerp(float3(.319,.453,.69),float3(1.,.937,.848),light);
			cliff=lerp(cliff,snow,cap);
			cliff*=.59+.719*ravine+.16*scree.g;
		}
		if(dunes) {
			float duneFace=cos(duneAngle)+.254*cos(7.1*x+.41*k)+h*2.42;
			float sunward=smoothstep(-.18,.48,duneFace);
			float ripple=sin(516.*h+15.*rock.r+8.*strata.r);
			cliff=lerp(float3(.349,.149,.112),float3(1.,.681,.326),sunward);
			cliff*=.88+.018*ripple+.081*rock.r+.12*scree.g;
			cliff+=float3(.98,.547,.28)*bell(h,197.)*.62;
		}
		if(id==30) {
			float f=frac(p.x*157.+k)-.5;
			float tree=(1.-2.*abs(f))*.037*hash21(float2(floor(p.x*157.),k));
			h-=tree;
			cliff+=float3(.073,.148,.148)*ravine;
			cliff*=.71+.416*rock.a;
		}
		float mist=hazeBand(p*1.7+float2(k,0.),t);
		float air=saturate(.539-.133*k+.236*(mist-.47)-.36*h);
		col=lerp(col,lerp(cliff,fog,air),disk(h));
		col+=fog*.096*bell(h,22.)*smoothstep(.26,.69,mist);
	}
	if(id==30) {
		float water=smoothstep(.317,.369,-p.y);
		float4 ripples=field(float3(.61*p.x,17.*p.y+.216*t,.23));
		float sheen=bell(p.x-.241+.21*(ripples.b-.5),9.);
		float3 lake=lerp(float3(.088,.129,.197),fog,(.22+.83*sheen)*ripples.a);
		col=lerp(col,lake,water);
		[loop] for(int j=0;j<12;++j) {
			float f=float(j);
			float2 b=p-float2(.59*sin(.139*t)-.29+.039*f,.19+.064*sin(.71*f)+.013*f);
			float h=b.y-.008*sin(4.*t-.86*f)*sin(127.*abs(b.x));
			col*=1.-.78*band(h,.0013)*disk(abs(b.x)-.018);
		}
	}
	if(dunes) col=lerp(col,fog,.32*smoothstep(.341,.731,hazeBand(p*.69,t*2.3)));
	return col;
}
)HLSL";
	src += R"HLSL(
float3 islandUniverse(float2 p,float t,float3 sky)
{
	float2 q=spin(p,.319+.047*sin(.21*t));
	q.y*=1.88;
	float r=length(q);
	float2 spiral=spin(q,log(r+.15)*3.76+.122*t);
	float4 dust=field(float3(spiral*.93,.17));
	float4 gas=field(float3(spiral*3.1+dust.bg*.11,.128));
	float a=atan2(spiral.y,spiral.x+.0001);
	float arms=saturate(.43+.39*sin(3.*a+dust.r*3.)+.38*(gas.g-.46));
	float mass=bell(r,3.39)*(.58+1.83*arms)*(.42+gas.g);
	float dustLane=bell(dust.a-.36,9.)*bell(r-.26,4.);
	float3 nebula=lerp(float3(.194,.336,.96),float3(.97,.361,.65),gas.r);
	float3 col=sky+nebula*(.68+gas.a)*mass;
	col+=stars(spiral*82.,t)*(mass+.12)*1.58;
	col*=1.-.62*dustLane;
	float3 core=float3(1.,.778,.531);
	return col+core*(1.34*bell(r,8.)+1.68*bell(length(p),24.));
}

float3 twister(float2 p,float t,float3 sky)
{
	float h=saturate(.53+p.y);
	float x=p.x-.091*sin(4.*h+.69*t)-.181*(h-.41);
	float width=.038+.247*h*h*h+.162*smoothstep(.62,.96,h);
	float3 col=sky;
	float opacity=0.;
	float3 smoke=float3(0.,0.,0.);
	[loop] for(int i=0;i<15;++i) {
		float z=.4-.052*float(i);
		float2 q=spin(float2(x,z),6.1*h-1.4*t);
		float4 u=field(float3(q*.72,h-.138*t));
		float4 v=field(float3(q*2.39,u.r*.21+h-.27*t));
		float d=length(q)+.126*(u.g-.39)+.063*(v.r-.5)-width;
		float a=saturate(-d*16.)*(1.-opacity)*smoothstep(.011,.141,h);
		float light=saturate(.29-.42*x/width+v.g*.37+.18*u.r);
		smoke+=lerp(float3(.031,.043,.051),float3(.469,.538,.556),light*light)*a;
		opacity+=a;
	}
	col=col*(1.-opacity)+smoke;
	float dust=smoothstep(.325,.745,hazeBand(p,t*2.))*bell(h-.186,7.);
	col=lerp(col,float3(.562,.442,.356),dust);
	[loop] for(int j=0;j<12;++j) {
		float k=float(j);
		float angle=t*(1.51+.06*k)+4.76*k;
		float2 d=spin(p-float2(.39*sin(angle),-.154+.104*sin(2.72*k)+.054*cos(angle)),angle*1.62);
		col*=1.-.713*disk(ellipse(d,float2(.013,.004)));
	}
	return col+float3(.18,.199,.211)*rainTracks(p,t);
}

// Spherical coastlines with high-frequency relief. Distances are in radians,
// longitude wraps on the far side so the terrain can turn through a full day.
float shore(float3 axis,float noise)
{
	float lon=atan2(axis.x,axis.z+.00001);
	float2 ll=float2(lon,asin(clamp(axis.y,-1.,1.)));
	float d=ellipse(spin(ll-float2(.13,.315),.1),float2(.479,.277));
	d=min(d,ellipse(spin(ll-float2(.43,-.081),-.28),float2(.26,.517)));
	d=min(d,ellipse(spin(ll-float2(.681,.053),-.51),float2(.171,.114)));
	d=min(d,ellipse(spin(ll-float2(.793,.385),.563),float2(.223,.127)));
	d=min(d,ellipse(spin(ll-float2(.372,.903),-.29),float2(.533,.196)));
	d=min(d,ellipse(ll-float2(1.475,.897),float2(1.187,.43)));
	d=min(d,ellipse(spin(ll-float2(1.371,.446),.31),float2(.161,.302)));
	d=min(d,ellipse(ll-float2(1.87,.472),float2(.359,.249)));
	d=min(d,ellipse(spin(ll-float2(2.342,-.439),-.28),float2(.345,.243)));
	d=min(d,ellipse(spin(ll-float2(-1.051,-.191),.68),float2(.301,.444)));
	d=min(d,ellipse(spin(ll-float2(-1.17,-.594),-.19),float2(.125,.363)));
	d=min(d,ellipse(spin(ll-float2(-1.72,.749),-.31),float2(.558,.491)));
	d=min(d,ellipse(spin(ll-float2(-1.519,.306),.8),float2(.247,.079)));
	d=min(d,ellipse(ll-float2(-.681,1.227),float2(.284,.199)));
	d=min(d,1.21+ll.y);
	return .569-d+noise;
}
float3 world(float2 p,float t,float3 sky,int id)
{
	bool red=id==27;
	float radius=red?.318:.39;
	float2 q=(p-float2(.043*sin(.183*t),red?.021:-.063))/radius;
	float r=length(q);
	float3 n=sphereNormal(q);
	float3 lightDir=normalize(float3(-.79,.38,.21+.24*cos(.214*t)));
	float ndl=dot(n,lightDir);
	float3 axis=n;
	axis.xy=spin(n.xy,red?-.18:.413);
	axis.xz=spin(axis.xz,.084*t+.107);
	float4 continents=field(axis*.348+.169);
	float4 land=field(axis*1.27+continents.gbr*.131);
	float4 rock=field(axis*4.2+land.rgb*.046);
	float height=.621*continents.r+.23*continents.g+.27*land.r+.097*rock.g;
	if(!red) height=shore(axis,.169*(land.r-.51)+.116*(rock.g-.47)+.14*(continents.a-.5));
	float ice=smoothstep(.877,.991,abs(axis.y)+.19*(land.g-.41));
	float green=saturate(1.82*land.r-.4+.29*(rock.g-.55)-.51*abs(axis.y));
	green*=1.-.94*bell(abs(axis.y)-.376,11.);
	float3 dirt=lerp(float3(.749,.579,.339),float3(.089,.278,.149),green)*(.712+.58*rock.r);
	float3 ocean=lerp(float3(.008,.058,.172),float3(.029,.418,.481),smoothstep(.479,.576,height));
	ocean+=float3(.86,.875,.942)*pow(saturate(dot(n,normalize(lightDir+float3(0.,0.,1.)))),86.)*.72;
	float coast=smoothstep(.551,.593,height);
	float3 body=lerp(ocean,dirt,coast);
	float3 air=float3(.135,.496,.971);
	float3 spinAir=axis;
	spinAir.xz=spin(axis.xz,.036*t+.22*sin(7.*axis.y));
	float4 weather=field(spinAir*.75);
	float4 filaments=field(spinAir*2.74+.29*weather.rgb);
	float cover=smoothstep(.518,.759,weather.r+.271*(filaments.g-.46));
	if(red) {
		float canyon=bell(axis.y-.16*sin(axis.x*6.)-.127*(rock.r-.4),53.);
		body=lerp(float3(.293,.126,.082),float3(.884,.461,.254),saturate((height-.27)*1.83));
		body*=.74+.39*rock.r-.46*canyon;
		air=float3(.984,.413,.192);
		body=lerp(body,float3(.87,.51,.319),cover*.51);
	} else {
		body=lerp(body,float3(.87,.913,1.),cover);
	}
	body=lerp(body,float3(.849,.937,.994),ice);
	float day=smoothstep(-.122,.15,ndl);
	float3 col=body*(.073+day*(.19+.942*sqrt(saturate(ndl))));
	if(!red) {
		float city=smoothstep(.62,.81,rock.b)*coast*(1.-ice)*(1.-cover)*bell(height-.583,18.);
		col+=float3(1.,.642,.258)*city*(1.-day)*1.7;
	}
	col+=air*pow(saturate(1.-n.z),2.53)*(.21+.96*day);
	sky+=air*(.269*bell(r-1.,13.)+.56*bell(r-1.,98.))*(.14+.88*saturate(ndl));
	sky=lerp(sky,col,disk(r-1.));
	if(red) {
		[unroll] for(int j=0;j<2;++j) {
			float a=t*(.319+.096*j)+3.15*j;
			float2 m=(p-float2((.478+.168*j)*cos(a),.248*sin(a)+.149*j))/.043;
			float3 moon=sphereNormal(m);
			float rough=stoneNoise(moon*.48);
			float3 c=float3(.65,.437,.288)*(.12+saturate(dot(moon,lightDir)))*(.67+.57*rough);
			sky=lerp(sky,c,disk(length(m)-.89-.152*rough)*smoothstep(-.31,.11,sin(a)+r-.59));
		}
	}
	return sky;
}

float3 optics(float2 p,float t,float3 sky,int id)
{
	bool arc=id==24;
	float2 q=p;
	if(arc) q.y+=.438;
	float r=length(q);
	float radius=arc?.77:.4038;
	float d=r-radius;
	float3 spectrum=float3(bell(d-.014,68.),bell(d,68.),bell(d+.014,68.));
	float cloud=hazeBand(p,t);
	if(arc) {
		float d2=r-.926;
		float3 second=float3(bell(d2+.017,59.),bell(d2,59.),bell(d2-.017,59.));
		float ray=field(float3((p.x-p.y*.19)*.82,.2,.024*t)).r;
		float curtain=smoothstep(.33,.77,ray)*smoothstep(-.461,.21,-p.y);
		sky=lerp(sky,float3(.519,.64,.72),curtain*.53);
		sky*=1.-.164*smoothstep(.013,.069,d)*(1.-smoothstep(-.06,.01,d2));
		return sky+(.36+cloud*.59)*(spectrum*.564+second*.238)+rainTracks(p,t)*.23;
	}
	float sundog=bell(abs(q.y),17.)*bell(d-.013,31.);
	float arcHeight=abs(q.y)-radius+.39*q.x*q.x;
	float wings=bell(arcHeight,73.)*bell(q.x,4.9);
	float3 halo=lerp(float3(1.,.188,.083),float3(.074,.514,1.),smoothstep(-.018,.031,d));
	sky+=halo*bell(d,53.)*(.268+.54*sundog)*(.58+cloud);
	sky+=float3(1.,.85,.69)*(.56*wings+1.27*sundog+.13*bell(q.y,91.));
	sky+=float3(.26,.47,.827)*bell(r-.967,38.)+float3(.89,.736,.51)*.39*bell(r,6.);
	return sky+stars(p*42.+float2(0.,.71*t),t)*bell(r-.402,11.)*.271;
}

float3 cometTrail(float2 p,float t,float3 sky)
{
	float2 q=spin(p-float2(.27-.51*sin(.244*t),-.051+.118*sin(t*.373)),.382);
	float x=-q.x;
	float4 wind=field(float3(q*float2(.81,2.76)-float2(.26*t,0.),.062*t));
	float4 salt=field(float3(q*float2(2.,7.)+.2*wind.rg,.18*t));
	float width=.014+.095*max(x,0.);
	float y=q.y-.024*wind.r+.012;
	float tail=smoothstep(-.053,.031,x)*bell(x,1.78);
	float gas=bell(y,2.6/width)*tail*(.37+.79*salt.g);
	float dust=bell(y+.266*x*x+.081*x,1.29/width)*tail*(.39+wind.g);
	float3 ice=float3(.187,.689,1.);
	sky+=ice*gas*2.81+float3(.919,.527,.323)*dust*.86;
	sky+=ice*bell(length(q),13.)*1.68+float3(.88,1.,.99)*sparkle(q)*1.5;
	[loop] for(int j=0;j<18;++j) {
		float k=float(j);
		float age=frac(t*.34+k*.78);
		float2 pos=q+age*float2(.91,.143*sin(k*1.56));
		sky+=ice*bell(length(pos),321.)*(1.-age);
	}
	return sky;
}

float crystal(float2 p,float t)
{
	float2 q=spin(p,.147*t);
	float a=atan2(q.y,q.x+.00001);
	float angle=abs(frac(.5+a*.95493)-.5)*1.047198;
	float2 v=length(q)*float2(cos(angle),sin(angle));
	float d=abs(v.y)-.011;
	float x=v.x;
	[unroll] for(int i=0;i<6;++i) {
		float f=float(i);
		float start=.037+.049*f;
		float branch=segment(v,float2(start,0.),float2(start+.068,.113-.012*f));
		d=min(d,branch-.008-.003*sin(3.*f));
	}
	d=max(d,x-.381);
	d=min(d,abs(x-.11)-.008);
	float filigree=abs(frac(x*44.+v.y*14.)-.5);
	float frostLine=abs(v.y-.27*v.x-.006*sin(x*161.))-.0013;
	d=min(d,max(frostLine,x-.326));
	float glow=.62*bell(d,213.)+.144*bell(d,33.)+.31*bell(d-.017,254.)*bell(filigree,6.);
	return glow+disk(d)*(.25+.19*sin(x*98.+t*1.87));
}
float3 frost(float2 p,float t,float3 sky)
{
	float2 q=p-float2(.072*cos(t*.61),.029*sin(t*.79));
	q.x*=1.+.31*sin(.86*t);
	float a=crystal(q,t);
	sky+=float3(.29,.778,1.)*a*.74;
	sky+=float3(.759,.918,1.)*a*bell(q.y-.18*sin(t*1.1),16.);
	[unroll] for(int i=0;i<3;++i) {
		float f=float(i);
		float2 u=p*(7.+f*6.)+float2(.4*sin(.63*t+f),(.43+.31*f)*t);
		float k=hash21(floor(u));
		float2 v=frac(u)-float2(.5+.24*sin(t+k*17.),.19+.59*k);
		sky+=float3(.781,.88,1.)*smoothstep(.63,.91,k)*bell(length(v),22.+11.*f)*.91;
	}
	return sky;
}
)HLSL";
	src += R"HLSL(
float3 nova(float2 p,float t,float3 sky)
{
	float r=length(p);
	float2 u=p/max(.0001,r);
	float3 hot=float3(1.,.347,.207),blue=float3(.246,.582,1.);
	float a=atan2(u.y,u.x+.00001);
	float3 cloud=float3(0.,0.,0.);
	[loop] for(int j=0;j<9;++j) {
		float z=.42-.11*float(j);
		float3 q=float3(p,z);
		float s=length(q);
		float3 v=q/max(.001,s);
		float4 flow=field(v*.61+float3(.07*s,0.,-.028*t));
		float4 fine=field(v*1.63+flow.rgb*.21+s*.38);
		float radius=.326+.088*sin(.731*t)+.132*(flow.a-.5)+.079*(fine.g-.5);
		float shell=bell(s-radius,75.)+.58*bell(s-radius-.06,96.);
		float3 tint=lerp(hot,blue,smoothstep(.22,.74,fine.r+.191*v.z));
		cloud+=tint*(.16+flow.g)*shell;
	}
	float jet=bell(p.x+.358*p.y+.016*sin(21.*r-1.94*t),69.)*bell(r,5.);
	float flare=bell(sin(a*13.+.34*t),8.)*bell(r,11.);
	return sky+cloud+blue*(sparkle(p)*1.62+jet+flare*.39)+hot*bell(r,9.);
}

float3 binaryStar(float2 p,float t,float3 sky)
{
	float a=.369*t+.41;
	float2 plane=spin(float2(.369*cos(a),.139*sin(a)),.354);
	float3 tintA=float3(.207,.631,1.);
	float3 tintB=float3(1.,.361,.079);
	float2 path=p;
	path.y+=.069*sin(13.*p.x+1.83*t);
	float bridge=segment(path,-plane,plane);
	float4 plasma=field(float3(path*.93,.114*t));
	sky+=lerp(tintA,tintB,saturate(.5+p.x))*.379*bell(bridge,14.)*(.41+plasma.g);
	[unroll] for(int j=0;j<2;++j) {
		float side=(sin(a)>.0?1.:-1.)*(j==0?-1.:1.);
		float2 q=p-side*plane;
		float radius=side>0.?.209:.137;
		float r=length(q);
		float3 n=sphereNormal(q/radius);
		n.xz=spin(n.xz,.316*t*side);
		float4 flame=field(n*.86);
		float4 grain=field(n*2.8+.067*flame.rgb);
		float heat=.44*flame.g+.59*grain.r;
		float3 tint=side>0.?tintB:tintA;
		float d=r-radius;
		float filament=field(float3(q*2.16,t*.081)).r;
		sky+=tint*(.76*bell(d,12.)+.63*bell(d+filament*.068-.049,86.));
		float3 star=tint*(.52+heat*1.416)+tint*heat*heat*.61+heat*.091;
		sky=lerp(sky,star,disk(d));
	}
	return sky;
}

// March through a conical stack of rotating clouds with an open, sunlit eye.
float3 cyclone(float2 p,float t,float3 sky)
{
	float2 q=p-float2(.032*sin(.419*t),.059);
	float3 sum=float3(0.,0.,0.);
	float trans=1.;
	[loop] for(int i=0;i<16;++i) {
		float h=float(i)*.066667;
		float2 v=q*(.71+.53*h);
		float r=length(v);
		float2 whirl=spin(v,-t*.153-2.67*log(.21+r)+.36*h);
		float4 curl=field(float3(whirl*.79,h*.34));
		float4 fine=field(float3(whirl*2.63,h*.63)+.174*curl.rgb);
		float4 cells=field(float3(q*2.43+.12*curl.rb,h*.52+.018*t));
		float arm=sin(4.*atan2(whirl.y,whirl.x+.00001)+3.8*curl.r);
		float cover=.56*curl.r+.19*fine.g+.25*cells.g+.073*arm;
		float wall=.222-.119*h+.042*(curl.a-.5);
		float a=smoothstep(.399,.74,cover)*smoothstep(wall-.048,wall+.038,r);
		float sunlight=saturate(.47+.53*h-.33*v.x+.17*arm);
		float3 c=lerp(float3(.053,.114,.158),float3(.929,.909,.817),sunlight*sunlight);
		float density=trans*a*.726;
		c*=.36+.35*curl.a+.24*fine.b+.546*cells.r;
		sum+=density*c*(.49+.71*fine.r);
		trans-=density;
		[branch] if(trans<.01) break;
	}
	return sky*trans+sum+float3(.611,.867,1.)*.62*bell(length(q),7.);
}

float3 pillars(float2 p,float t,float3 sky)
{
	float3 sun=float3(.996,.692,.286),gas=float3(.093,.694,.741);
	float4 bg=field(float3(p*.714,.048*t));
	float3 col=sky*.514+.96*gas*bg.r*bell(p.y-.17,1.8);
	col+=sun*bell(length(p-float2(.14,.216)),3.61);
	[unroll] for(int j=0;j<4;++j) {
		float f=float(j);
		float2 q=spin(p-float2(-.531+.368*f,.093+.207*sin(4.*f)),.461-.086*f);
		float3 density=float3(0.,0.,0.);
		float trans=1.;
		[loop] for(int i=0;i<8;++i) {
			float z=.19-.054*float(i);
			float3 coord=float3(q.x,q.y-.021*t,z+f);
			float4 a=field(coord*.803);
			float width=.047+.112*saturate(-q.y*1.68)+.076*bell(q.y,9.)+.093*(a.a-.47);
			// Too far for the finest noise to bring any light here.
			[branch] if(length(float3(q.x+.055*sin(8.*q.y+f),max(0.,q.y),z))-width+.208*(a.r-.5)>.36) continue;
			float4 b=field(coord*2.29+.073*a.rgb);
			float4 dust=field(coord*5.3+.11*b.rgb);
			width+=.051*(dust.r-.49);
			float d=length(float3(q.x+.055*sin(8.*q.y+f),max(0.,q.y),z))-width;
			d+=.208*(a.r-.5)+.089*(b.r-.46);
			float alpha=smoothstep(-.039,.024,-d);
			float3 rim=lerp(sun,gas,.026+.26*a.r)*bell(d-.014,76.)*(.145+.47*b.g);
			rim+=gas*bell(d-.073,32.)*.108*dust.a;
			density+=trans*(rim+.412*alpha*float3(.633,.237,.209)*(.16+a.a));
			trans*=1.-alpha;
			[branch] if(trans<.01) break;
		}
		col=col*trans+density;
	}
	return col+stars(p*32.,t)*.61+stars(p*74.,t)*.24;
}

float3 inversion(float2 p,float t,float3 sky)
{
	float3 glow=float3(1.,.562,.249);
	float2 sunPos=float2(-.121,.038);
	float2 q=p-sunPos;
	float r=length(q);
	float3 col=sky+.36*glow*bell(r,4.);
	float a=atan2(q.y,q.x+.00001);
	float4 beams=field(float3(cos(a)*.431,sin(a)*.431,.022*t));
	col+=glow*.31*smoothstep(.29,.77,beams.r)*bell(r,2.8);
	float trans=1.;
	float3 sum=float3(0.,0.,0.);
	[loop] for(int i=0;i<15;++i) {
		float h=float(i)/15.;
		float z=1./(1.45-h);
		float3 v=float3(p.x*z+.019*t,h*1.227+.026*t,p.y*z+.018*t);
		float4 billow=field(v*.714);
		float top=-.481+.392*h+.442*(billow.r-.493);
		[branch] if(p.y-top>.18) continue; // above this layer whatever the finer noise says
		float4 anvil=field(v*2.41+billow.rgb*.09);
		top+=.176*(anvil.r-.48);
		float d=p.y-top;
		[branch] if(d>.087) continue;
		float4 edgeNoise=field(v*3.78+billow.rgb*.16);
		float alpha=.74*smoothstep(-.044,.079,-d+.084*(edgeNoise.b-.5));
		float4 upwind=field(v*.714+float3(-.024,.027,.058));
		float sunward=saturate(.53+2.91*(billow.r-upwind.r)+.64*(anvil.g-.45));
		float light=.37*h+.427*sunward+.23*anvil.r+.09*bell(d,21.);
		float3 c=lerp(float3(.093,.064,.183),float3(1.,.643,.417),light);
		c+=glow*sunward*bell(d,29.)*bell(p.x+.117,2.)*(.51+h);
		sum+=trans*alpha*c;
		trans*=1.-alpha;
		[branch] if(trans<.01) break;
	}
	return col*trans+sum;
}
float3 meteors(float2 p,float t,float3 sky)
{
	float3 col=sky;
	float2 v=spin(p,.61);
	float4 w=field(float3(v*float2(.56,1.02),.024*t));
	float milky=bell(v.y+.066+.37*(w.r-.52),6.)*w.g;
	col+=(float3(.49,.513,.853)*.78+stars(v*132.,t))*milky;
	[unroll] for(int i=0;i<22;++i) {
		float k=float(i);
		float f=frac(t*(.163+.123*hash21(float2(k,31.)))+.619*k);
		float angle=.481+.37*hash21(float2(k,7.));
		float2 start=float2(1.134-.112*k,.59-.541*hash21(float2(k,3.)));
		float2 b=spin(p-start,-angle)+float2(1.51*f-.47,0.);
		float fade=sq(sin(3.14159*f));
		float trail=smoothstep(-.002,.01,b.x)*bell(b.x,7.)*bell(b.y,351.);
		float3 tint=lerp(float3(.416,.733,1.),float3(1.,.724,.357),frac(.74*k));
		col+=tint*fade*(.43+frac(.71*k))*(1.17*trail+sparkle(b));
	}
	return col;
}
float3 panorama(int id,float2 p,float t,float3 sky)
{
	if(id==3) return tempest(p,t,sky);
	if(id==11) return moonlight(p,t,sky);
	if(id==12) return volcano(p,t,sky);
	if(id==13) return abyss(p,t,sky);
	if(id==14 || id==22 || id==30) return heights(p,t,sky,id);
	if(id==15) return islandUniverse(p,t,sky);
	if(id==16) return twister(p,t,sky);
	if(id==17 || id==27) return world(p,t,sky,id);
	if(id==18 || id==24) return optics(p,t,sky,id);
	if(id==19) return cometTrail(p,t,sky);
	if(id==20) return frost(p,t,sky);
	if(id==21) return nova(p,t,sky);
	if(id==23) return binaryStar(p,t,sky);
	if(id==25) return cyclone(p,t,sky);
	if(id==26) return pillars(p,t,sky);
	if(id==28) return inversion(p,t,sky);
	if(id==29) return meteors(p,t,sky);
	return sky;
}
)HLSL";
}
} // namespace mc::gfx

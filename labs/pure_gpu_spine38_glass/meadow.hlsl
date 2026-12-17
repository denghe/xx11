#define MIXED_RIGS
#define MAX_INFLUENCES 5
#include "spine.hlsl"

RWStructuredBuffer<float2> meshProbe : register(u1);
[numthreads(64,1,1)]
void CheckMesh(uint id:SV_DispatchThreadID) {
    if(id<vertexCount) meshProbe[id]=skin(0,vertices[clipFirst+id],(State)0);
}

struct Pixel {float4 pos:SV_Position;float3 uvh:TEXCOORD0;nointerpolation float3 tone:TEXCOORD1;};
Pixel VS(uint code:SV_VertexID){
 Instance a=instances[code>>15];
 Vertex v=vertices[code&32767];
 float2 pos=skin(a.pose,v,(State)0);
 Pixel o;
 float2 xy=a.base+pos*float2(a.flip,-1)*a.scale;
 o.pos=float4((xy*2-1)*float2(1,-1)*zoom,a.base.y,1);
 o.uvh=float3(v.uv,pos.y/430);
 float fog=1-saturate((a.base.y-.34)*1.6);
 o.tone=float3(.68*fog*fog,a.light,a.layer);
 return o;
}
// Only opaque samples can hide earlier layers. Never threshold translucent edges.
void Cover(Pixel p){
    if(atlas.SampleLevel(linearClamp,float3(p.uvh.xy,p.tone.z),0).a<1) discard;
}
[earlydepthstencil]
float4 PS(Pixel p):SV_Target{
 float4 c=atlas.SampleLevel(linearClamp,float3(p.uvh.xy,p.tone.z),0);
 if(c.a==0) discard;
 float h=saturate(p.uvh.z);
 float3 col=c.rgb*float3(1.04,1.0,.89)*p.tone.y;
 col=lerp(float3(.04,.22,.17),col,.43+.57*smoothstep(0,.72,h));
 col=lerp(col,float3(.72,.84,.46),p.tone.x);
 return float4(col*c.a,c.a);
}
float4 SkyVS(uint i:SV_VertexID,out float2 uv:TEXCOORD):SV_Position{
 uv=float2(i==1?2:0,i==2?2:0);
 return float4(uv*float2(2,-2)+float2(-1,1),0,1);
}
float puff(float2 p,float x,float y,float r){return 1-smoothstep(r-.002,r,length(p-float2(x,y)));}
float4 SkyPS(float4 pos:SV_Position,float2 uv:TEXCOORD):SV_Target{
 float2 p=(uv-.5)/zoom+.5;
 float x=p.x,y=p.y;
 float3 c=lerp(float3(.29,.71,.87),float3(1,.96,.75),smoothstep(-.1,.36,y));
 float d=length((p-float2(.73,.165))*float2(1.7778,1));
 c=lerp(c,float3(1,.93,.65),.56*exp(-9*d));
 c=lerp(c,float3(1,1,.86),1-smoothstep(.057,.059,d));
 for(uint i=0;i<5;i++){
  float2 q=float2((frac(x-elapsed*.004+i*.381)-.5)*1.7778,y-.1-.048*(i%4));
  float cloud=max(max(puff(q,0,0,.039),puff(q,.046,.008,.031)),max(puff(q,-.04,.014,.025),puff(q,.075,.019,.02)));
  c=lerp(c,float3(1,.99,.91),.81*cloud*(1-smoothstep(.024,.032,q.y)));
 }
 float hill=.294+.037*sin(11*x)+.018*sin(26*x);
 c=lerp(c,float3(.43,.72,.64),smoothstep(hill-.003,hill,y));
 hill=.341+.035*sin(13*x-2)+.017*sin(21*x);
 c=lerp(c,float3(.51,.73,.39),smoothstep(hill-.002,hill,y));
 float z=saturate((y-.35)/.65);
 float3 meadow=lerp(float3(.76,.85,.39),float3(.075,.34,.18),sqrt(z));
 meadow+=.038*sin(21*x+34*y)+.025*sin(17*x-62*y);
 return float4(lerp(c,meadow,smoothstep(.35+.019*sin(9*x),.353+.019*sin(9*x),y)),1);
}

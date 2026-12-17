struct Quad {
    float4 rect;
    uint rgb, glyph;
    float radius, opacity;
};
StructuredBuffer<Quad> quads : register(t2);
Texture2D<float> atlas : register(t4);
SamplerState linearClamp : register(s0);
struct Pixel {
    float4 pos : SV_Position;
    float2 local : TEXCOORD0;
    nointerpolation float4 color : COLOR0;
    nointerpolation float3 shape : TEXCOORD1;
    nointerpolation uint glyph : TEXCOORD2;
};
Pixel HudVS(uint vertex : SV_VertexID, uint i : SV_InstanceID) {
    Quad q=quads[i];
    Pixel p;
    p.local=float2(vertex==1 || vertex==4 || vertex==5, vertex==2 || vertex==3 || vertex==5);
    float2 xy=q.rect.xy+p.local*q.rect.zw;
    p.pos=float4(xy*float2(2./1920,-2./1080)+float2(-1,1),0,1);
    p.color=float4(float3(q.rgb>>16,(q.rgb>>8)&255,q.rgb&255)/255,q.opacity);
    p.shape=float3(q.rect.zw*.5,q.radius);
    p.glyph=q.glyph;
    return p;
}
float4 HudPS(Pixel p) : SV_Target {
    float a=p.color.a;
    if(p.glyph) {
        float2 cell=float2(p.glyph%16,p.glyph/16);
        a*=atlas.SampleLevel(linearClamp,(cell+p.local)/16,0);
    } else {
        float2 d=abs(2*p.local-1)*p.shape.xy-p.shape.xy+p.shape.z;
        a*=saturate(p.shape.z+.5-length(max(d,0)));
    }
    return float4(p.color.rgb*a,a);
}

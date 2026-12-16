cbuffer Frame : register(b0) {
    uint count, boneCount, columns, rows;
    float seconds, duration, cellWidth, cellHeight;
    float zoom;
    float2 pan;
    uint commandCount, vertexCount, raptor, morphs;
};
struct Bone {
    int parent;
    float2 pos;
    float rotation;
    float2 scale, shear;
    uint2 rotate, translate, scaling;
    uint mode;
};
struct Key {
    float time;
    float2 value;
    float4 curve;
};
struct World {
    float2 x, y, pos;
};
struct Vertex {
    float2 uv;
    uint first, n;
    uint2 tint;
};
struct Weight {
    float2 pos;
    float factor;
    uint bone;
    uint2 deform;
};
struct Command {
    uint type, bone, child, target;
    float mix, bend, offset, len;
};
StructuredBuffer<Bone> defs : register(t0);
StructuredBuffer<Key> keys : register(t1);
StructuredBuffer<Vertex> vertices : register(t2);
StructuredBuffer<World> poses : register(t3);
Texture2D atlas : register(t4);
StructuredBuffer<Command> commands : register(t5);
StructuredBuffer<Weight> weights : register(t6);
SamplerState linearClamp : register(s0);
RWStructuredBuffer<World> outputPose : register(u0);

// Spine 3.8 interpolates between ten line segments of a cubic Bezier.
float ease(float p, float4 c) {
    float result = c.x == -2 ? 0 : p;
    float2 prev = 0;
    [loop] for (int j = 1; c.x >= 0 && j <= 10; ++j) {
        float t = j * 0.1;
        float s = 1 - t;
        float2 q = 3*s*t*(s*c.xy + t*c.zw) + t*t*t;
        if (p <= q.x) {
            result = lerp(prev.y, q.y, (p-prev.x)/(q.x-prev.x));
            break;
        }
        prev = q;
    }
    return result;
}

float2 sampleTrack(uint2 range, float t, float2 fallback, bool angle) {
    float2 result = fallback;
    uint i = range.x;
    if (range.y && t >= keys[i].time) {
        uint last = i + range.y - 1;
        while (i < last) {
            if (keys[i+1].time > t) break;
            ++i;
        }
        Key a = keys[i];
        result = a.value;
        if (i < last) {
            Key b = keys[i+1];
            float2 d = b.value - a.value;
            if (angle) d.x -= 360 * floor((d.x+180)/360);
            result += d * ease((t-a.time)/(b.time-a.time), a.curve);
        }
    }
    return result;
}

float2 transform(World w, float2 p) {
    return w.x*p.x + w.y*p.y;
}

float clipTime(uint id) {
    float phase = ((id * 7919u) % 10000u) * 0.0001;
    float speed = 0.8 + (id % 41u) * 0.01;
    return frac(phase + seconds * speed / duration) * duration;
}

float cross2(float2 a, float2 b) {
    return a.x*b.y - a.y*b.x;
}

float2 toLocal(World w, float2 p) {
    float2 d = p - w.pos;
    return float2(cross2(d,w.y),cross2(w.x,d)) / cross2(w.x,w.y);
}

float angleOf(float2 v) {
    return atan2(v.y,v.x);
}

float wrap(float a) {
    return a > 180 ? a-360 : (a < -180 ? a+360 : a);
}

World compose(Bone b, float2 pos, float rotation, float2 scale, World parent) {
    World w;
    w.pos = b.parent < 0 ? pos : parent.pos + transform(parent,pos);
    if (b.mode == 2) {
        float det = abs(cross2(parent.x,parent.y));
        rotation -= degrees(angleOf(parent.x));
        parent.y = float2(-parent.x.y,parent.x.x) * (det/dot(parent.x,parent.x));
    }
    float2 s,c;
    sincos(radians(rotation + b.shear + float2(0,90)),s,c);
    w.x = float2(c.x,s.x)*scale.x;
    w.y = float2(c.y,s.y)*scale.y;
    if (b.parent >= 0 && b.mode != 1) {
        w.x = transform(parent,w.x);
        w.y = transform(parent,w.y);
    }
    return w;
}

[numthreads(64,1,1)]
void Animate(uint id : SV_DispatchThreadID) {
    if (id >= count) return;
    uint base = id * boneCount;
    float t = clipTime(id);
    for (uint i=0; i<commandCount; ++i) {
        Command op = commands[i];
        if (op.type == 4) {
            World morph = (World)0;
            float frame = sampleTrack(uint2(op.child,op.target),t,0,false).x;
            morph.x = float2(floor(frame),min(floor(frame)+1,op.target-1));
            morph.y.x = frac(frame);
            outputPose[count*boneCount + id*morphs + op.bone] = morph;
            continue;
        }
        uint addr = base + op.bone;
        Bone b = defs[op.bone];
        World parent = (World)0;
        if (b.parent >= 0) parent = outputPose[base + b.parent];
        if (op.type == 0) {
            float r = b.rotation + sampleTrack(b.rotate,t,0,true).x;
            float2 sc = b.scale * sampleTrack(b.scaling,t,1,false);
            float2 p = b.pos + sampleTrack(b.translate,t,0,false);
            outputPose[addr] = compose(b,p,r,sc,parent);
            continue;
        }
        World target = outputPose[base + op.target];
        World current = outputPose[addr];
        if (op.type == 3) {
            float offset = op.offset * sign(cross2(target.x,target.y));
            float delta = degrees(angleOf(target.x)-angleOf(current.x)) + offset;
            float s,c;
            sincos(radians(wrap(delta)*op.mix),s,c);
            current.x = c*current.x + s*float2(-current.x.y,current.x.x);
            current.y = c*current.y + s*float2(-current.y.y,current.y.x);
            outputPose[addr] = current;
            continue;
        }
        float2 pos = b.pos + sampleTrack(b.translate,t,0,false);
        float2 goal = toLocal(parent,target.pos) - pos;
        if (op.type == 1) {
            float r = b.rotation + sampleTrack(b.rotate,t,0,true).x;
            float delta = degrees(angleOf(goal)) - b.shear.x - r;
            outputPose[addr] = compose(b,pos,r+wrap(delta)*op.mix,b.scale,parent);
        } else {
            // Both exported walks use rigid, unit-scale chains and full two-bone IK.
            Bone child = defs[op.child];
            float2 joint = child.pos + sampleTrack(child.translate,t,0,false);
            float l1 = length(toLocal(parent, current.pos + transform(current,joint)) - pos);
            float l2 = op.len * child.scale.x;
            float cosine = clamp((dot(goal,goal)-l1*l1-l2*l2)/(2*l1*l2),-1,1);
            float a2 = acos(cosine)*op.bend;
            float2 axis = float2(l1+l2*cosine,l2*sin(a2));
            float a1 = atan2(cross2(axis,goal),dot(axis,goal));
            float bias = angleOf(joint);
            World solved = compose(b,pos,degrees(a1-bias),b.scale,parent);
            outputPose[addr] = solved;
            outputPose[base+op.child] = compose(child,joint,degrees(a2+bias)-child.shear.x,child.scale,solved);
        }
    }
}

float2 skin(uint id, Vertex v) {
    float2 p = 0;
    for (uint j=0; j<v.n; ++j) {
        Weight influence = weights[v.first+j];
        World w = poses[id * boneCount + influence.bone];
        float2 local = influence.pos;
        if (influence.deform.y) {
            World morph = poses[count*boneCount + id*morphs + influence.deform.y-1];
            uint2 k = influence.deform.x + uint2(morph.x);
            local += lerp(keys[k.x].value,keys[k.y].value,morph.y.x);
        }
        p += influence.factor * (transform(w,local) + w.pos);
    }
    return p;
}

// This kernel runs only during reference checks and shares the vertex shader's skinning path.
RWStructuredBuffer<float2> points : register(u1);
[numthreads(64,1,1)]
void Probe(uint2 tid : SV_DispatchThreadID) {
    if (tid.x >= vertexCount) return;
    uint id = tid.y * (count-1) / max(1u,min(count,10000u)-1);
    points[tid.y*vertexCount+tid.x] = skin(id,vertices[tid.x]);
}
struct Pixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
    float2 tint : COLOR;
};

Pixel VS(uint id : SV_InstanceID, uint index : SV_VertexID) {
    Vertex v = vertices[index];
    float t = clipTime(id);
    float2 p = skin(id,v);
    float2 cell = float2(cellWidth,cellHeight);
    float2 center = float2(id % columns, id / columns) + 0.5;
    float4 bounds = raptor ? float4(-50,460,1830,1270) : float4(20,365,680,830);
    float2 local = (p - bounds.xy) * min(cell.x/bounds.z,cell.y/bounds.w) / cell;
    Pixel o;
    o.position = float4((center + float2(local.x,-local.y)) / float2(columns,rows)
                       * float2(2,-2) + float2(-1,1),0,1);
    o.position.xy = o.position.xy * zoom + pan;
    o.uv = v.uv;
    o.tint = sampleTrack(v.tint,t,1,false);
    return o;
}

float4 PS(Pixel p) : SV_Target {
    return atlas.Sample(linearClamp,p.uv) * p.tint.xxxy;
}

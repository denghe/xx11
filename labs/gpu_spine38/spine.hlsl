cbuffer Frame : register(b0) {
    uint count, boneCount, columns, rows;
    float cycles, duration, cellWidth, cellHeight;
    float zoom;
    float2 pan;
    uint commandCount, vertexCount, clipBone, morphs, clipFirst;
    float4 bounds;
    uint clipSize, scratch;
#ifdef EVENT_PASS
    uint primaryRecords;
#else
    uint sampleBase;
#endif
    uint playback;
    float secondDuration, thirdDuration, elapsed, fade;
    float targetX, targetY;
    int targetBone;
    float switchAt, previousAt;
    uint reverse;
    float trackAlpha, firstSwitch;
    int followX;
    uint2 orderKeys;
    uint orderLayer;
    uint queueBase,queueSize,queueStart;
    float deltaTime;
    uint eventStride;
};
#ifdef EVENT_PASS
static const uint sampleBase=0;
#endif
struct Bone {
    int parent;
    float2 pos;
    float rotation;
    float2 scale, shear;
    uint2 rotate, translate, scaling, shearTrack;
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
#ifndef MIXED_RIGS
    uint2 rg, ba, visible;
    float4 setup;
    uint additive, clipped;
    uint2 alternate;
    uint colorLayer, visibilityLayer;
    uint2 darkRG,darkB;
    float3 dark;
#endif
};
struct Weight {
    float2 pos;
    float factor;
    uint bone;
#ifndef MIXED_RIGS
    uint2 deform, secondDeform;
#endif
};
struct Command {
    uint type, bone, child, target;
    float mix, bend, offset, len;
    uint2 mixKeys;
    float2 shift;
    float translateMix, scaleMix, shearMix;
    uint2 extraKeys;
    float softness, offsetScaleX, offsetScaleY, offsetShear;
    uint flags;
    int source, otherSource, save, saveChild;
    float parentLength;
    int rawShear;
    uint layer;
};
StructuredBuffer<Bone> defs : register(t0);
StructuredBuffer<Key> keys : register(t1);
StructuredBuffer<Vertex> vertices : register(t2);
StructuredBuffer<World> poses : register(t3);
#ifdef MIXED_RIGS
struct Instance {
    float2 base;
    float scale, phase, speed, light;
    uint first, bones, pose, layer;
    float duration, flip;
};
StructuredBuffer<Instance> instances : register(t5);
Texture2DArray atlas : register(t4);
#else
Texture2D atlas : register(t4);
#endif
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
    precise float2 result = fallback;
    uint i = range.x;
    if (range.y && t >= keys[i].time) {
        uint last = i + range.y - 1;
        while (i < last) {
            if (keys[i+1].time > t) break;
            ++i;
        }
        Key a = keys[i];
        result = a.value;
        if (i < last && t>a.time) {
            Key b = keys[i+1];
            float2 d = b.value - a.value;
            if (angle) d.x -= 360 * floor((d.x+180)/360);
            result += d * ease(saturate(1-(t-b.time)/(a.time-b.time)), a.curve);
        }
    }
    return result;
}

float2 transform(World w, float2 p) {
    return w.x*p.x + w.y*p.y;
}

float clipTime(uint id) {
    // Use the same operation order as the CPU at stepped keys and loop seams.
    precise float phase = ((id * 7919u) % 10000u) * 0.0001;
    precise float speed = count == 1 ? 1.0 : 0.8 + (id % 41u) * 0.01;
    precise float t = frac(phase + cycles * speed) * duration;
    return cycles < 0 ? -cycles*duration : t;
}

struct State {
    float3 times;
    float alpha;
    bool second;
};

bool transitioning() { return playback==1 || playback==4; }
float loopTime(float t,float span) {
    // Binary long division preserves the side of the loop seam used by fmodf.
    precise float value = t;
    if (span>0 && t>=span) {
        float stepSize=span;
        [loop] while (stepSize<=value*.5) stepSize*=2;
        [loop] while (stepSize>=span) {
            if (value>=stepSize) value-=stepSize;
            stepSize*=.5;
        }
    }
    return span>0 ? value : 0;
}

// Resolve track clocks independently for each instance, including both sides of a fade.
State stateAt(uint id) {
    State st = (State)0;
    if (playback==0) {
        st.times.x = clipTime(id);
    } else {
        precise float speed = count==1 ? 1 : .8+(id%41)*.01;
        precise float phase = ((id*7919u)%10000u)*.0001*4;
        precise float clock = phase+elapsed*speed;
        [branch] if(sampleBase) clock=keys[sampleBase ? sampleBase+id : 0].time;
        float2 times = clock;
        st.alpha = trackAlpha;
        if (transitioning()) {
            float interval = floor(clock*.5);
            float age = clock-interval*2;
            float prior = 2;
            st.second = (uint(interval)&1)!=0;
            if (switchAt>=0) {
                age = (elapsed-switchAt)*speed;
                precise float initial = phase+firstSwitch*speed;
                prior = previousAt>=0 ? (switchAt-previousAt)*speed : initial-2*floor(initial*.5);
                interval = 1;
                st.second = ((uint(initial*.5)&1)^reverse)!=0;
            }
            float mix = interval==0 || fade==0 ? 1 : saturate(age/fade);
            st.alpha = st.second ? mix : 1-mix;
            times = age + (st.second ? float2(prior,0) : float2(0,prior));
        }
        st.times = float3(loopTime(times.x,duration),loopTime(times.y,secondDuration),
                          loopTime(clock,thirdDuration));
    }
    return st;
}

float cross2(float2 a, float2 b) {
    return a.x*b.y - a.y*b.x;
}

float2 toLocal(World w, float2 p) {
    float2 d = p - w.pos;
    float det = cross2(w.x,w.y);
    return det != 0 ? float2(cross2(d,w.y),cross2(w.x,d)) / det : 0;
}

float angleOf(float2 v) {
    // Range reduction keeps the atan series within +/- tan(pi/8).
    float2 a = abs(v);
    float z = min(a.x,a.y)/max(1e-25,max(a.x,a.y));
    bool reduce = z>0.41421356237;
    if (reduce) z = (z-1)/(z+1);
    float p = z*z;
    float r = z*(1-p*(1.0/3-p*(1.0/5-p*(1.0/7-p*(1.0/9-p*(1.0/11-p/13))))));
    if (reduce) r += 0.7853981634;
    if (a.y>a.x) r = 1.5707963268-r;
    if (v.x<0) r = 3.1415926536-r;
    return v.y<0 ? -r : r;
}

float wrap(float a) {
    return a > 180 ? a-360 : (a < -180 ? a+360 : a);
}

float2 perp(float2 v) { return float2(-v.y,v.x); }
float2 direction(float a) { return float2(cos(a),sin(a)); }

struct LocalPose {
    float2 pos, scale, shear;
    float rotation;
};

World compose(Bone b, LocalPose p, World parent) {
    World w;
    w.pos = b.parent < 0 ? p.pos : parent.pos + transform(parent,p.pos);
    if (b.parent >= 0 && (b.mode&7) == 2) {
        float xx = dot(parent.x,parent.x);
        if (xx > 0.0001) {
            p.rotation -= degrees(angleOf(parent.x));
            parent.y = perp(parent.x) * (abs(cross2(parent.x,parent.y))/xx);
        } else {
            p.rotation -= 90-degrees(angleOf(parent.y));
            parent.x = 0;
            parent.y.x *= -1;
        }
    } else if (b.parent >= 0 && (b.mode&7) >= 3) {
        float mirror = (b.mode&7) == 3 && cross2(parent.x,parent.y)<0 ? -1 : 1;
        float2 x = transform(parent,direction(radians(p.rotation)));
        float n = length(x);
        parent.x = x * (n > 0.00001 ? 1/n : n);
        parent.y = perp(parent.x) * mirror;
        p.rotation = 0;
    }
    float xAngle=p.rotation+p.shear.x;
    float2 xAxis=direction(radians(xAngle));
    // The sign of cosf(pi/2) determines atan2 after ChainScale collapses an axis.
    if(abs(xAngle)==90) xAxis.x=-4.37113883e-8;
    w.x = xAxis*p.scale.x;
    float yAngle=p.rotation+90+p.shear.y;
    float2 yAxis=direction(radians(yAngle));
    if(abs(yAngle)==90) yAxis.x=-4.37113883e-8;
    w.y=yAxis*p.scale.y;
    if (b.parent >= 0 && (b.mode&7) != 1) {
        precise float2 parentY = parent.y;
        if ((b.mode&7)==0 && p.scale.x==0) {
            float2 a=parent.x*xAxis.x;
            float2 bTerm=parentY*xAxis.y;
            // Keep the sign through shader optimizations that canonicalize negative zero.
            w.x=float2(a.x<0 && bTerm.x<0 ? -1e-30 : 0,
                       a.y<0 && bTerm.y<0 ? -1e-30 : 0);
        } else w.x = transform(parent,w.x);
        w.y = transform(parent,w.y);
    }
    return w;
}

// Only constraints with downstream local consumers allocate applied pose storage.
uint appliedIndex(uint id,int slot) {
    return count*(boneCount+morphs) + 2*(id*scratch+slot);
}
#ifdef QUEUE
// Two records per entry. Clock holds track/mix times, one-based previous/next
// links, interrupt alpha and the previous frame's nonzero total-alpha flag.
// Sample holds local time, fade weight, hold weight and a rotation reset flag.
uint qAddress(uint id,uint i) { return (queueStart+2*i)*count+id; }
uint qFlags(uint i) { return uint(keys[queueBase+i].curve.z); }
float qProgress(float age,float fadeTime) { return fadeTime==0 ? 1 : saturate(age/fadeTime); }
#ifdef EVENT_PASS
// Each lane appends in callback order. The CPU groups records stably by instance.
// The low 26 bits hold the maximum number of records per instance.
RWStructuredBuffer<uint> notifications : register(u1);
// Queued playback stores clocks in the queue, leaving the 24-byte state
// snapshot per instance unused. Two frame parities own disjoint halves.
// A scalar store writes only the addressed DWORD, even across lane boundaries.
void spillWord(uint offset,uint value) {
    uint w=((eventStride>>28)&1)*3*count+offset;
    uint a=count*(boneCount+morphs+2*scratch)+w/6;
    switch(w%6){
        case 0: outputPose[a].x.x=asfloat(value); break;
        case 1: outputPose[a].x.y=asfloat(value); break;
        case 2: outputPose[a].y.x=asfloat(value); break;
        case 3: outputPose[a].y.y=asfloat(value); break;
        case 4: outputPose[a].pos.x=asfloat(value); break;
        case 5: outputPose[a].pos.y=asfloat(value); break;
    }
}
// Wide records use aligned pairs, including when the population is odd.
void spillPair(uint index,uint code,uint id) {
    uint pairIndex=((eventStride>>28)&1)*(3*count/2)+index;
    uint a=count*(boneCount+morphs+2*scratch)+pairIndex/3;
    // Both values are below 2^24 and exactly representable as floats.
    float2 value=float2(code,id);
    switch(pairIndex%3){
        case 0: outputPose[a].x=value; break;
        case 1: outputPose[a].y=value; break;
        case 2: outputPose[a].pos=value; break;
    }
}
void notify(uint id,uint entry,uint kind) {
    uint index;
    InterlockedAdd(notifications[0],1,index);
    if(index >= count*(eventStride&0x3ffffff)) return;
    uint code=uint(keys[queueBase+queueSize+entry].value.y)+kind;
    uint bits=4u<<((eventStride>>26)&3);
    uint encoded=bits==32 ? code : (id<<(bits&31))|code;
    if(index<primaryRecords){
        uint word=1+index*(bits==32 ? 2 : 1);
        notifications[word]=encoded;
        if(bits==32) notifications[word+1]=id;
    } else {
        if(bits==32) spillPair(index-primaryRecords,code,id);
        else spillWord(index-primaryRecords,encoded);
    }
}
void timelineEvents(uint id,uint i,World clock,World sampleNow) {
    Key meta=keys[queueBase+i];
    Key events=keys[queueBase+queueSize+i];
    World prev=outputPose[qAddress(id,i)+count];
    float last=prev.pos.x ? prev.x.x : -1;
    float t=sampleNow.x.x;
    uint n=uint(events.value.x);
    if(clock.y.y>0){
        uint next=uint(clock.y.y)-1;
        float fade=keys[queueBase+next].value.y;
        if(fade==0) return;
        if(qProgress(outputPose[qAddress(id,next)].x.y,fade)>=events.time) n=0;
    }
    bool looped=last>t;
    uint start=uint(events.curve.x);
    [loop] for(uint k=0;k<n;k++){
        float at=keys[start+k].time;
        if(at>last && (looped || at<=t)) notify(id,i,5+k);
    }
    if((qFlags(i)&2) ? (meta.time==0 || looped) : (t>=meta.time && last<meta.time)) notify(id,i,3);
    if(looped) {
        [loop] for(uint h=0;h<n;h++) if(keys[start+h].time<=t) notify(id,i,5+h);
    }
}
void clearEvents(uint id) {
    [loop] for(uint i=0;i<queueSize;i++){
        World c=outputPose[qAddress(id,i)];
        if(c.y.x<0 || c.y.y>0) continue;
        notify(id,i,2);
        [loop] for(uint n=i+1;n<queueSize;n++){
            if(qFlags(n)&33) break;
            notify(id,n,4);
        }
        [loop] while(c.y.x>0){
            uint prior=uint(c.y.x)-1;
            notify(id,prior,2);
            c=outputPose[qAddress(id,prior)];
        }
    }
}
#endif

void advanceQueue(uint id) {
    precise float dt=max(deltaTime,0)*(count==1 ? 1 : .8+(id%41)*.01);
    if(deltaTime<0) {
        [loop] for(uint i=0;i<queueSize;++i){
            World c=(World)0;
            c.pos.x=1;
            c.y.x=(qFlags(i)&1) ? 0 : -2;
#ifdef EVENT_PASS
            if(c.y.x==0) notify(id,i,0);
#endif
            if(c.y.x==0) c.x.x=-max(0,keys[queueBase+i].value.x);
            outputPose[qAddress(id,i)]=c;
            outputPose[qAddress(id,i)+count]=(World)0;
        }
    }
#ifdef EVENT_PASS
    // Explicit setAnimation calls drain before update promotes any delayed queue entries.
    if(deltaTime>=0 && queueSize>1) {
        [loop] for(uint k=0;k+1<queueSize;++k){
            World old=outputPose[qAddress(id,k)];
            if(old.y.x<0 || old.y.y!=0 || old.x.x<0 || (qFlags(k)&16)) continue;
            bool manual=reverse && keys[queueBase+k].curve.w==0;
            if(manual || ((qFlags(k+1)&32) && old.x.x>=keys[queueBase+k+1].value.x)){
                notify(id,k,1);
                notify(id,k+1,0);
            }
        }
    }
#endif
    uint begin=0;
    [loop] for(uint i=0;i<queueSize;++i){
        uint addr=qAddress(id,i);
        World cur=outputPose[addr];
        if(qFlags(i)&1) begin=i;
        if(cur.y.x<0 || cur.y.y!=0) continue;
        Key meta=keys[queueBase+i];
        precise float time=cur.x.x;
        float speed=meta.curve.y;
        cur.x.x=time+dt*speed;
        bool change=false,interrupt=false;
        if((qFlags(i)&16)==0 && deltaTime>=0 && time>=0) {
            Key incoming=keys[queueBase+i+1];
            precise float carry=time-incoming.value.x;
            if(carry>=0 || (reverse && meta.curve.w==0)){
                change=true;
                // setAnimation installs the entry before update. It has no queue overshoot.
                interrupt=(qFlags(i+1)&32)!=0 || (reverse && meta.curve.w==0);
                World added=(World)0;
                added.x.x=interrupt ? dt*incoming.curve.y : (speed==0 ? 0 : (max(0,carry)/speed+dt)*incoming.curve.y);
                added.x.y=dt;
                added.y.x=i+1;
                added.pos.x=cur.y.x>0 && meta.value.y>0 ? saturate(cur.x.y/meta.value.y) : 1;
                cur.y.y=i+2;
                outputPose[addr+2*count]=added;
#ifdef EVENT_PASS
                if(!interrupt){ notify(id,i,1); notify(id,i+1,0); }
                outputPose[addr+count].pos.y=1;
#else
                outputPose[addr+count]=(World)0;
#endif
            }
        }
        outputPose[addr]=cur;
        // Spine advances only mix clocks in the outgoing chain on a promotion frame.
        bool finished=true;
        for(uint prior=begin;prior<queueSize;++prior){
            if(prior>=i) break;
            uint a=qAddress(id,prior);
            World src=outputPose[a];
            if(src.y.x<0) continue;
            uint dest=uint(src.y.y)-1;
            uint b=qAddress(id,dest);
            World to=outputPose[b];
            float lengthMix=keys[queueBase+dest].value.y;
            if(change && !interrupt) to.x.y+=dt;
            else if(to.x.y>0 && to.x.y>=lengthMix){
                if(src.pos.y==0 || lengthMix==0){
                    to.y.x=src.y.x;
                    to.pos.x=src.pos.x;
                    if(src.y.x>0) outputPose[qAddress(id,uint(src.y.x)-1)].y.y=dest+1;
#ifdef EVENT_PASS
                    notify(id,prior,2);
#endif
                    src.y.x=-1;
                }
            } else {
                finished=false;
                src.x.x+=dt*keys[queueBase+prior].curve.y;
                to.x.y+=dt;
            }
            outputPose[a]=src;
            outputPose[b]=to;
        }
        if(!change && finished && i>begin){
            [loop] for(uint j=i;j>begin;--j) {
                uint old=qAddress(id,j-1);
#ifdef EVENT_PASS
                if(outputPose[old].y.x>=0) notify(id,j-1,2);
#endif
                outputPose[old].y.x=-1;
            }
            outputPose[addr].y.x=0;
        }
        if(change) ++i;
    }
    [loop] for(uint entry=0;entry<queueSize;++entry){
        uint i=entry;
        uint a=qAddress(id,i);
        World c=outputPose[a];
        World s=(World)0;
        if(c.y.x>=0 && c.x.x>=0){
            Key k=keys[queueBase+i];
            s.x.x=(qFlags(i)&2) ? loopTime(c.x.x,k.time) : min(c.x.x,k.time);
            s.x.y=k.curve.x*(c.y.x>0 ? qProgress(c.x.y,k.value.y) : 1);
            s.y.y=outputPose[a+count].pos.x==0;
            s.pos.x=1;
#ifdef EVENT_PASS
            if(outputPose[a+count].pos.y) s.y.y=1;
            timelineEvents(id,i,c,s);
#endif
            if(c.y.y>0){
                uint next=uint(c.y.y)-1;
                World to=outputPose[qAddress(id,next)];
                s.y.x=k.curve.x*to.pos.x;
                s.x.y=s.y.x*(1-qProgress(to.x.y,keys[queueBase+next].value.y));
                outputPose[a].pos.y=(qFlags(i)&4)==0 && s.x.y>0;
            }
        }
        outputPose[a+count]=s;
    }
}
uint4 channels(Bone b){return uint4(b.rotate.y,b.translate.y,b.scaling.y,b.shearTrack.y);}
// Property tables pair up to four animated components with each queue entry.
// The render and compute variants read the same per-instance links and clocks.
#ifdef QUEUE_COMPUTE
#define QREAD outputPose
#else
#define QREAD poses
#endif
float propertyAlpha(uint id,uint table,uint i,bool first,World s){
    uint link=uint(QREAD[qAddress(id,i)].y.y);
    float alpha=s.x.y;
    if(link && !(qFlags(i)&4)){
    uint n=link-1;
    if(qFlags(n)&8) alpha=s.y.x;
    else if(first && keys[table+n].value.y>0) {
        alpha=s.y.x;
        [loop] for(uint j=n+1;j<queueSize;++j){
            uint to=uint(QREAD[qAddress(id,n)].y.y);
            if(!to) break;
            n=to-1;
            if(!keys[table+n].value.y){
                float d=keys[queueBase+n].value.y;
                if(d>0) alpha*=1-saturate(QREAD[qAddress(id,n)].x.y/d);
                break;
            }
        }
    }
#ifdef QUEUE_COMPUTE
    if(alpha>0) outputPose[qAddress(id,i)].pos.y=1;
#endif
    }
    return alpha;
}
float4 resolveProperty(uint id,uint table,float4 setup,bool ik,bool deform){
    float4 result=setup;
    bool seen=false;
    [loop] for(uint i=0;i<queueSize;++i){
        uint a=qAddress(id,i);
        World s=QREAD[a+count];
        Key info=keys[table+i];
        uint2 r=uint2(info.value);
        if(!s.pos.x || !r.y) continue;
        bool add=(qFlags(i)&4)!=0;
        bool outgoing=QREAD[a].y.y>0;
        float w=propertyAlpha(id,table,i,!seen,s);
        bool useSetup=!seen && !add && (outgoing || keys[queueBase+i].curve.w!=0 || w!=1);
        if(!outgoing || !add) seen=true;
        float t=s.x.x;
        if(t<keys[r.x].time && keys[queueBase+i].curve.w!=0 && !useSetup) continue;
        uint2 extra=uint2(info.curve.xy);
        float4 v=float4(sampleTrack(r,t,setup.xy,false),sampleTrack(extra,t,setup.zw,false));
        if(ik) {
            if(!outgoing && useSetup && t>=keys[r.x].time && extra.y) v.z=keys[extra.x+extra.y-1].value.x;
            if(!outgoing) result.zw=v.zw;
            else if(useSetup) result.zw=setup.zw;
            result.xy=lerp(result.xy,v.xy,w);
        } else if(add && deform) result+=v*w;
        else result=lerp(result,v,w);
    }
    return result;
}
// Attachments change before deforms on each entry. A replacement clears all previous offsets.
float2 resolveDeform(uint id,uint table,uint slots,uint setup,uint target){
    uint selected=setup;
    float2 offset=0;
    bool seen=false,slotSeen=false;
    [loop] for(uint i=0;i<queueSize;i++){
        uint a=qAddress(id,i);
        World s=QREAD[a+count];
        if(!s.pos.x) continue;
        float t=s.x.x;
        bool outgoing=QREAD[a].y.y>0;
        bool add=(qFlags(i)&4)!=0;
        bool base=keys[queueBase+i].curve.w==0;
        uint2 slot=uint2(keys[slots+i].value);
        if(slot.y) {
            if(t>=keys[slot.x].time || (!add && (!slotSeen || base))){
                uint next=uint(sampleTrack(slot,t,setup,false).x);
                if(next!=selected) offset=0;
                selected=next;
            }
            if(!outgoing || !add) slotSeen=true;
        }
        uint2 r=uint2(keys[table+i].value);
        if(!r.y) continue;
        float w=propertyAlpha(id,table,i,!seen,s);
        if(!outgoing || !add) seen=true;
        if(selected!=target || (t<keys[r.x].time && !base)) continue;
        float2 v=sampleTrack(r,t,0,false);
        offset=add ? offset+v*w : lerp(offset,v,w);
    }
    return offset;
}
float resolveAttachment(uint id,uint table,float setup,bool draw){
    float result=setup;
    bool seen=false,applied=false;
    [loop] for(uint i=0;i<queueSize;++i){
        uint a=qAddress(id,i);
        World s=QREAD[a+count];
        uint2 r=uint2(keys[table+i].value);
        if(!s.pos.x || !r.y) continue;
        bool outgoing=QREAD[a].y.y>0;
        bool add=(qFlags(i)&4)!=0;
        bool active=s.x.x>=keys[r.x].time;
        if((!draw || !outgoing) && (active || (!add && (!seen || keys[queueBase+i].curve.w==0)))){
            result=sampleTrack(r,s.x.x,setup,false).x;
            if(!outgoing) applied=true;
        }
        if(!outgoing || !add) seen=true;
    }
    return applied?result:setup;
}

float wrapAngle(float r){return r-360*floor((r+180)/360);}
float queueRotation(uint id,uint slot,float base,float target,float alpha,bool reset){
    uint addr=(queueStart+2*queueSize+slot-1)*count+id;
    World history=(World)0;
    if(!reset) history=outputPose[addr];
    float diff=wrapAngle(target-base);
    float total=history.x.x;
    if(diff!=0){
        bool positive=diff>0,dir=total>=0;
        if(!reset && sign(history.x.y)!=sign(diff) && abs(history.x.y)<=90){
            if(abs(total)>180) total+=360*sign(total);
            dir=positive;
        }
        float last=total;
        total=diff+last-fmod(last,360);
        if(dir!=positive) total+=360*sign(last);
    }
    history.x=float2(total,diff);
    outputPose[addr]=history;
    return wrapAngle(base+total*alpha);
}
LocalPose queuePose(uint id,uint index,Bone setup){
    LocalPose p=(LocalPose)0;
    p.pos=setup.pos;p.rotation=setup.rotation;p.shear=setup.shear;p.scale=setup.scale;
    bool4 seen=false;
    [loop] for(uint i=0;i<queueSize;i++){
        uint addr=qAddress(id,i);
        World s=outputPose[addr+count];
        if(!s.pos.x) continue;
        Bone b=defs[i*boneCount+index];
        bool4 keyed=channels(b)>0;
        if(!any(keyed)) continue;
        World c=outputPose[addr];
        bool outgoing=c.y.y>0;
        bool add=(qFlags(i)&4)!=0;
        bool baseTrack=keys[queueBase+i].curve.w==0;
        bool4 first=!seen && !add;
        if(!outgoing || !add) seen=seen || keyed;
        float4 w=s.x.y;
        if(outgoing && !add){
            uint n=uint(c.y.y)-1;
            bool4 held=first && keyed && (channels(defs[n*boneCount+index])>0);
            if(qFlags(n)&8) w=s.y.x;
            else if(any(held)){
                w=held ? s.y.x : w;
                // HoldMix follows the first later entry that drops this property.
                [loop] while(outputPose[qAddress(id,n)].y.y>0 && any(held)){
                    n=uint(outputPose[qAddress(id,n)].y.y)-1;
                    bool4 missing=held && (channels(defs[n*boneCount+index])==0);
                    float d=keys[queueBase+n].value.y;
                    if(d>0) w=missing ? s.y.x*(1-saturate(outputPose[qAddress(id,n)].x.y/d)) : w;
                    held=held && !missing;
                }
            }
            if(any(keyed && (w>0))) outputPose[addr].pos.y=1;
        }
        float t=s.x.x;
        if(keyed.x && (baseTrack || first.x || t>=keys[b.rotate.x].time)){
            float r=sampleTrack(b.rotate,t,0,true).x;
            float start=first.x?setup.rotation:p.rotation;
            if(add) p.rotation+=(t>=keys[b.rotate.x+b.rotate.y-1].time?r:wrapAngle(r))*w.x;
            else if(w.x==1) p.rotation=setup.rotation+r;
            else if(first.x && t<keys[b.rotate.x].time) p.rotation=setup.rotation;
            else p.rotation=queueRotation(id,b.mode>>3,start,setup.rotation+r,w.x,s.y.y!=0);
        }
        if(keyed.y && (baseTrack || first.y || t>=keys[b.translate.x].time)){
            float2 v=sampleTrack(b.translate,t,0,false);
            p.pos=add ? p.pos+v*w.y : lerp(first.y?setup.pos:p.pos,setup.pos+v,w.y);
        }
        if(keyed.z && (baseTrack || first.z || t>=keys[b.scaling.x].time)){
            float2 v=setup.scale*sampleTrack(b.scaling,t,1,false);
            float2 from=first.z?setup.scale:p.scale;
            if(w.z==1) p.scale=add ? p.scale+v-setup.scale : v;
            else if(outgoing) p.scale=from+(abs(v)*sign(from)-(add?setup.scale:from))*w.z;
            else {
                float2 start=abs(from)*sign(v);
                p.scale=start+(v-(add?abs(setup.scale)*sign(v):start))*w.z;
            }
        }
        if(keyed.w && (baseTrack || first.w || t>=keys[b.shearTrack.x].time)){
            float2 v=sampleTrack(b.shearTrack,t,0,false);
            p.shear=add ? p.shear+v*w.w : lerp(first.w?setup.shear:p.shear,setup.shear+v,w.w);
        }
    }
    return p;
}
#endif

LocalPose localPose(uint index,State st,uint id,int slot) {
    Bone b = defs[index];
    float t = st.times.x;
    LocalPose p=(LocalPose)0;
    if (slot >= 0) {
        uint i = appliedIndex(id,slot);
        World v = outputPose[i];
        p.pos = v.x;
        p.scale = v.y;
        p.shear = v.pos;
        p.rotation = outputPose[i+1].x.x;
    } else {
#ifdef QUEUE
        p=queuePose(id,index,b);
#else
        p.rotation = b.rotation + sampleTrack(b.rotate,t,0,true).x;
        p.scale = b.scale * sampleTrack(b.scaling,t,1,false);
        p.pos = b.pos + sampleTrack(b.translate,t,0,false);
        p.shear = b.shear + sampleTrack(b.shearTrack,t,0,false);
#ifndef MIXED_RIGS
        uint layers = playback==0 ? 1 : (playback>=3 ? 3 : 2);
        [loop] for(uint layer=1;layer<layers;layer++) {
            Bone next = defs[layer*boneCount+index];
            float weight = layer==1 ? st.alpha : 1;
            bool pair = layer==1 && transitioning();
            float time = st.times[layer];
            float r = b.rotation+sampleTrack(next.rotate,time,0,true).x;
            float2 pos = b.pos+sampleTrack(next.translate,time,0,false);
            float2 sc = b.scale*sampleTrack(next.scaling,time,1,false);
            float2 sh = b.shear+sampleTrack(next.shearTrack,time,0,false);
            if(pair || (next.rotate.y && time>=keys[next.rotate.x].time)) {
                float delta = r-p.rotation;
                p.rotation += (delta-360*floor((delta+180)/360))*weight;
            }
            if(pair || (next.translate.y && time>=keys[next.translate.x].time)) p.pos=lerp(p.pos,pos,weight);
            if(pair || (next.scaling.y && time>=keys[next.scaling.x].time)) p.scale=lerp(p.scale,sc,weight);
            if(pair || (next.shearTrack.y && time>=keys[next.shearTrack.x].time)) p.shear=lerp(p.shear,sh,weight);
        }
#endif
#endif
    }
    return p;
}
void savePose(uint id,int slot,LocalPose p) {
    if (slot >= 0) {
        uint i = appliedIndex(id,slot);
        World v;
        v.x = p.pos;
        v.y = p.scale;
        v.pos = p.shear;
        outputPose[i] = v;
        v = (World)0;
        v.x.x = p.rotation;
        outputPose[i+1] = v;
    }
}
LocalPose decompose(World w,World parent,bool root) {
    LocalPose p = (LocalPose)0;
    p.pos = w.pos;
    if (!root) {
        p.pos = toLocal(parent,w.pos);
        parent.pos = 0;
        w.x = toLocal(parent,w.x);
        w.y = toLocal(parent,w.y);
    }
    float det = cross2(w.x,w.y);
    p.scale = float2(length(w.x),length(w.y));
    if (root || p.scale.x>0.0001) {
        if (!root) p.scale.y = det/p.scale.x;
        p.shear.y = degrees(angleOf(float2(det,dot(w.x,w.y))));
        p.rotation = degrees(angleOf(w.x));
    } else {
        p.scale.x = 0;
        p.rotation = 90-degrees(angleOf(w.y));
    }
    return p;
}
float scaleRatio(float old,float goal,float weight) {
    return old > 0.00001 ? (old+(goal-old)*weight)/old : old;
}
void transformLocal(inout LocalPose p,LocalPose target,Command op,float4 m) {
    float2 offset = float2(op.offsetScaleX,op.offsetScaleY);
    if (op.flags & 1) {
        p.rotation += (target.rotation+op.offset)*m.x;
        p.pos += (target.pos+op.shift)*m.y;
        float2 factor = 1+(target.scale-1+offset)*m.z;
        p.scale *= float2(p.scale.x>0.00001 ? factor.x : 1, p.scale.y>0.00001 ? factor.y : 1);
        p.shear.y += (target.shear.y+op.offsetShear)*m.w;
    } else {
        float r = target.rotation-p.rotation+op.offset;
        p.rotation += (r-360*floor((r+180)/360))*m.x;
        p.pos += (target.pos-p.pos+op.shift)*m.y;
        if (m.z != 0) {
            p.scale.x = scaleRatio(p.scale.x,target.scale.x+offset.x,m.z);
            p.scale.y = scaleRatio(p.scale.y,target.scale.y+offset.y,m.z);
        }
        // Spine C++ 3.8 passes the original applied shear to updateWorldTransform here.
    }
}
void transformWorld(inout World w,World target,Command op,float4 m) {
    bool relative = (op.flags & 1)!=0;
    float mirror = cross2(target.x,target.y)>0 ? 1 : -1;
    float angle = angleOf(target.x);
    if (m.x != 0) {
        float delta = degrees(angle-(relative ? 0 : angleOf(w.x))) + op.offset*mirror;
        float2 axis = direction(radians(wrap(delta)*m.x));
        w.x = axis.x*w.x + axis.y*perp(w.x);
        w.y = axis.x*w.y + axis.y*perp(w.y);
    }
    w.pos += (target.pos+transform(target,op.shift)-(relative ? 0 : w.pos))*m.y;
    if (m.z>0) {
        float2 goal = float2(length(target.x)+op.offsetScaleX,length(target.y)+op.offsetScaleY);
        w.x *= relative ? 1+(goal.x-1)*m.z : scaleRatio(length(w.x),goal.x,m.z);
        w.y *= relative ? 1+(goal.y-1)*m.z : scaleRatio(length(w.y),goal.y,m.z);
    }
    if (m.w>0) {
        float by = angleOf(w.y);
        float delta = angleOf(target.y)-angle-(relative ? 0 : by-angleOf(w.x));
        float change = wrap(degrees(delta)) + op.offsetShear*mirror - (relative ? 90 : 0);
        w.y = direction(by+radians(change*m.w))*length(w.y);
    }
}

void solveSingle(inout LocalPose p,uint mode,World parent,float2 distanceWorld,float2 target,
                 float len,uint flags,float alpha) {
    float delta = -p.shear.x-p.rotation;
    if (mode == 2) {
        parent.y = perp(parent.x)*(abs(cross2(parent.x,parent.y))/max(1e-25,dot(parent.x,parent.x)));
        delta += degrees(angleOf(parent.x));
    }
    float2 goal = mode == 1 ? distanceWorld : toLocal(parent,target)-p.pos;
    delta += degrees(angleOf(goal)) + (p.scale.x<0 ? 180 : 0);
    p.rotation += wrap(delta)*alpha;
    float reach = len*p.scale.x;
    float dist = length(mode>=3 ? distanceWorld : goal);
    if (reach>0.0001 && (((flags&1) && dist<reach) || ((flags&2) && dist>reach))) {
        float factor = 1+(dist/reach-1)*alpha;
        p.scale.x *= factor;
        if (flags&4) p.scale.y *= factor;
    }
}

float arcCosine(float c) {
    return angleOf(float2(c,sqrt(max(0,1-c*c))));
}

// Intersect the reach ellipse with the target radius, or choose the closest extremum.
float2 ellipseAngles(float2 scale,float l1,float l2,float2 goal,float dd,float bend) {
    float a = scale.x*l2, b = scale.y*l2;
    float aa = a*a, bb = b*b, ta = angleOf(goal);
    float c0 = bb*l1*l1+aa*dd-aa*bb, c1 = -2*bb*l1, c2 = bb-aa;
    float d = c1*c1-4*c2*c0;
    float2 result = 0;
    bool solved = false;
    if (d>=0 && c2!=0) {
        float q = -(c1+(c1<0 ? -1 : 1)*sqrt(d))*0.5;
        float r0 = q/c2, r1 = q!=0 ? c0/q : r0;
        float r = abs(r0)<abs(r1) ? r0 : r1;
        if (r*r<=dd && scale.y>0) {
            float y = sqrt(max(0,dd-r*r))*bend;
            solved = true;
            result = float2(ta-angleOf(float2(r,y)),angleOf(float2((r-l1)/scale.x,y/scale.y)));
        }
    }
    float3 lo = float3(l1-a,0,3.14159265), hi = float3(l1+a,0,0);
    float c = aa!=bb ? -a*l1/(aa-bb) : 2;
    if (abs(c)<=1) {
        float ang = arcCosine(c);
        float3 v = float3(direction(ang)*float2(a,b)+float2(l1,0),ang);
        if (dot(v.xy,v.xy)<lo.x*lo.x) lo = v;
        if (dot(v.xy,v.xy)>hi.x*hi.x) hi = v;
    }
    float3 best = dd<=(dot(lo.xy,lo.xy)+dot(hi.xy,hi.xy))*0.5 ? lo : hi;
    return solved ? result : float2(ta-angleOf(float2(best.x,best.y*bend)),best.z*bend);
}
// Near full extension a single ulp in distance is amplified by acos.
float refinedSqrt(float x) {
    precise float r = sqrt(x);
    // Split the mantissa so the residual also works on devices with a non-fused mad.
    precise float hi = asfloat(asuint(r)&0xfffff000u);
    precise float lo = r-hi;
    precise float residual = ((x-hi*hi)-2*hi*lo)-lo*lo;
    return r>0 ? r+residual*(0.5/r) : 0;
}

void solvePair(inout LocalPose p,inout LocalPose child,World parent,World current,float2 target,
               Command op,uint mode,uint flags,float bend,float alpha,float softness) {
    float2 scale = abs(p.scale);
    float mirror = (p.scale.x<0 ? -1 : 1)*(p.scale.y<0 ? -1 : 1);
    bool circular = abs(scale.x-scale.y)<=0.0001;
    if (!circular) child.pos.y = 0;
    precise float2 joint = toLocal(parent,transform(current,child.pos)+current.pos)-p.pos;
    precise float l1 = refinedSqrt(joint.x*joint.x+joint.y*joint.y);
    float l2 = op.len*abs(child.scale.x);
    if (l1<0.0001) {
        solveSingle(p,mode,parent,target-current.pos,target,op.parentLength,flags&2,alpha);
        child.rotation = 0;
        return;
    }
    float2 goal = toLocal(parent,target)-p.pos;
    precise float dd = goal.x*goal.x+goal.y*goal.y;
    softness *= scale.x*(abs(child.scale.x)+1)*0.5;
    float dist = refinedSqrt(dd), sd = dist-l1-l2*scale.x+softness;
    if (softness!=0 && sd>0 && dist>0) {
        float v = min(1,sd/(2*softness))-1;
        precise float num = sd-softness*(1-v*v);
        precise float fraction = num/dist;
        fraction += mad(-fraction,dist,num)/dist;
        goal -= goal*fraction;
        dd = goal.x*goal.x+goal.y*goal.y;
    }
    float2 angles;
    if (circular) {
        l2 *= scale.x;
        precise float c = (dd-l1*l1-l2*l2)/max(1e-25,2*l1*l2);
        if (c>1 && (flags&2)) p.scale.x *= 1+(sqrt(dd)/(l1+l2)-1)*alpha;
        c = clamp(c,-1,1);
        angles.y = arcCosine(c)*bend;
        float2 axis = float2(l1+l2*c,l2*sin(angles.y));
        angles.x = angleOf(float2(dot(axis,goal),cross2(axis,goal)));
    } else {
        angles = ellipseAngles(scale,l1,l2,goal,dd,bend);
    }
    float bias = angleOf(child.pos)*mirror;
    p.rotation += wrap(degrees(angles.x-bias)+(p.scale.x<0 ? 180 : 0)-p.rotation)*alpha;
    p.shear = 0;
    child.rotation += wrap((degrees(angles.y+bias)-child.shear.x)*mirror+
                           (child.scale.x<0 ? 180 : 0)-child.rotation)*alpha;
}

uint stateIndex(uint id) {
    return count*(boneCount+morphs+2*scratch)+id;
}

#ifndef MIXED_RIGS
struct PathLayer {
    uint2 positionKeys, spacingKeys, mixKeys, deformKeys, attachment;
};
struct PathData {
    PathLayer layers[3];
    uint setup;
    float position, spacing, rotateMix, translateMix, offset;
    uint spacingMode, rotateMode, percent, closed, constantSpeed;
    uint points, vertices, curves, lengths;
};
StructuredBuffer<PathData> paths : register(t7);

struct Cubic {
    float2 a,b,c,d;
};

// Control zero is the incoming handle. The last closed curve wraps back to anchor one.
Cubic cubicAt(uint start,uint vertices,uint curve) {
    uint j = curve*3+1;
    Cubic q;
    q.a = outputPose[start+j*count].pos;
    q.b = outputPose[start+(j+1)*count].pos;
    q.c = outputPose[start+((j+2)%vertices)*count].pos;
    q.d = outputPose[start+((j+3)%vertices)*count].pos;
    return q;
}

// Spine 3.8 uses four forward differences per curve and ten per segment table.
float curveEnd(Cubic q,float total) {
    precise float2 tmp = (q.a-2*q.b+q.c)*.1875;
    precise float2 third = ((q.b-q.c)*3-q.a+q.d)*.09375;
    precise float2 second = tmp*2+third;
    precise float2 v = (q.b-q.a)*.75+tmp+third*.16666667;
    precise float sum = total+length(v);
    v += second;
    second += third;
    sum += length(v);
    v += second;
    sum += length(v);
    v += second+third;
    return sum+length(v);
}

float arcParameter(Cubic q,float fraction) {
    precise float2 tmp = (q.a-2*q.b+q.c)*.03;
    precise float2 third = ((q.b-q.c)*3-q.a+q.d)*.006;
    precise float2 second = tmp*2+third;
    precise float2 v = (q.b-q.a)*.3+tmp+third*.16666667;
    precise float distances[10];
    distances[0]=length(v);
    [unroll] for(int j=1;j<10;j++) {
        v += second;
        second += third;
        distances[j]=distances[j-1]+length(v);
    }
    float distance=fraction*distances[9],lo=0,parameter=1;
    [unroll] for(int k=0;k<10;k++) {
        float hi=distances[k];
        if(distance<=hi && (k==0 || distance>lo))
            parameter=(k+(distance-lo)/max(1e-20,hi-lo))*.1;
        lo=hi;
    }
    return parameter;
}

float3 pathSample(PathData path,uint start,float total,float position,inout uint curve) {
    precise float d=position;
    if(path.closed) {
        d=fmod(d,max(total,1e-20));
        if(d<0) d+=total;
        curve=0;
    }
    float3 result=0;
    if (d<0 || d>total) {
        Cubic endCurve=cubicAt(start,path.vertices,d<0 ? 0 : path.curves-1);
        float angle=angleOf(d<0 ? endCurve.b-endCurve.a : endCurve.d-endCurve.c);
        result=float3((d<0 ? endCurve.a : endCurve.d)+direction(angle)*(d<0 ? d : d-total),angle);
    } else {
        [loop] while(curve+1<path.curves && d>outputPose[start+curve*count].x.x) ++curve;
        float lo=0;
        if(curve) lo=outputPose[start+(curve-1)*count].x.x;
        float hi=outputPose[start+curve*count].x.x;
        float t=(d-lo)/max(hi-lo,1e-20);
        Cubic q=cubicAt(start,path.vertices,curve);
        if(path.constantSpeed) t=arcParameter(q,t);
        if(t<.00001) t=0;
        precise float u=1-t,uu=u*u,tt=t*t,ut=u*t;
        precise float2 pointOnCurve=q.a*(uu*u)+q.b*(u*(ut*3))+q.c*((ut*3)*t)+q.d*(tt*t);
        precise float2 tangent=t<.001 ? q.b-q.a : pointOnCurve-(q.a*uu+q.b*ut*2+q.c*tt);
        result=float3(pointOnCurve,angleOf(tangent));
    }
    return result;
}

bool frameActive(uint2 range,float time) {return range.y!=0 && time>=keys[range.x].time;}

// Attachment timelines are discrete even when the track alpha is fractional.
uint attachmentAt(PathLayer layer,float t,uint fallback) {
    return uint(sampleTrack(layer.attachment,t,float2(fallback,0),false).x);
}

float4 pathValues(PathLayer layer,float time,float4 fallback) {
    return float4(sampleTrack(layer.positionKeys,time,fallback.x,false).x,
                  sampleTrack(layer.spacingKeys,time,fallback.y,false).x,
                  sampleTrack(layer.mixKeys,time,fallback.zw,false));
}

void solvePath(uint id,uint first,Command header,State st) {
    PathData root=paths[header.bone];
    uint base=id*boneCount;
    uint start=stateIndex(id)+(playback ? count : 0);
#ifdef QUEUE
    uint selected=header.type==7?1:uint(resolveAttachment(id,root.layers[0].attachment.x,root.setup,false));
#else
    uint a=attachmentAt(root.layers[0],st.times.x,root.setup);
    uint b=attachmentAt(root.layers[1],st.times.y,transitioning()?root.setup:a);
    uint lower=transitioning() && !st.second ? a : b;
    uint selected=attachmentAt(root.layers[2],st.times.z,lower);
#endif
    bool mask=header.type==7;
    PathData path=paths[header.bone+max(1u,selected)-1];
    float4 setup=float4(path.position,path.spacing,path.rotateMix,path.translateMix);
#ifdef QUEUE
    float4 values=setup;
    if(!mask) {
        PathLayer l=path.layers[0];
        values.x=resolveProperty(id,l.positionKeys.x,setup.x,false,false).x;
        values.y=resolveProperty(id,l.spacingKeys.x,setup.y,false,false).x;
        values.zw=resolveProperty(id,l.mixKeys.x,float4(setup.zw,0,0),false,false).xy;
    }
#else
    float4 values=pathValues(path.layers[0],st.times.x,setup);
    float4 other=pathValues(path.layers[1],st.times.y,transitioning()?setup:values);
    values=lerp(values,other,st.alpha);
    values=pathValues(path.layers[2],st.times.z,values);
#endif
    float2 mix=values.zw;
    bool active=mask || (selected!=0 && any(mix>0));
    if (!active) {
        [loop] for(uint n=0;n<header.child;n++) {
            Command step=commands[first+n];
            if(step.save>=0) savePose(id,step.save,localPose(step.bone,stateAt(id),id,step.source));
        }
        return;
    }
    float3 frames=0;
    uint3 sizes=0;
    [unroll] for(uint l=0;l<3;l++) {
        uint2 r=path.layers[l].deformKeys;
        frames[l]=sampleTrack(r,st.times[l],0,false).x;
        sizes[l]=r.y;
    }
    [loop] for(uint j=0;j<path.vertices;j++) {
        uint2 range=uint2(keys[path.points+j].value);
        World vertex=(World)0;
        [loop] for(uint k=0;k<range.y;k++) {
            Weight w=weights[range.x+k];
            float2 xy=w.pos,offset=0;
#ifdef QUEUE
            if(w.deform.y) offset=resolveDeform(id,w.deform.x,root.layers[0].attachment.x,root.setup,selected);
#else
            uint cursor=w.deform.x;
            [unroll] for(uint layer=0;layer<3;layer++) {
                float2 delta=0;
                if(sizes[layer]) {
                    float frame=frames[layer];
                    uint lo=uint(frame);
                    delta=lerp(keys[cursor+lo].value,keys[cursor+min(lo+1,sizes[layer])].value,frac(frame));
                    cursor+=sizes[layer]+1;
                }
                if(layer==0) offset=delta;
                else if(layer==1) {
                    if(a!=b && (!transitioning() || st.second)) offset=0;
                    if(transitioning()) {
                        if(a!=b && !st.second) delta=0;
                        offset=lerp(offset,delta,st.alpha);
                    } else if(frameActive(path.layers[1].deformKeys,st.times.y)) offset=lerp(offset,delta,st.alpha);
                } else {
                    if(lower!=selected) offset=0;
                    if(frameActive(path.layers[2].deformKeys,st.times.z)) offset=delta;
                }
            }
#endif
            xy+=offset;
            World bone=outputPose[base+w.bone];
            vertex.pos+=(transform(bone,xy)+bone.pos)*w.factor;
        }
        outputPose[start+j*count]=vertex;
    }
    if(mask) return;
    precise float total=0;
    [loop] for(uint c=0;c<path.curves;c++) {
        total=path.constantSpeed ? curveEnd(cubicAt(start,path.vertices,c),total) : keys[path.lengths+c].value.x;
        outputPose[start+c*count].x.x=total;
    }
    precise float position=values.x;
    float spacing=values.y;
    if(path.percent) position*=total;
    else if(path.constantSpeed) position*=total/max(1e-20,keys[path.lengths+path.curves-1].value.x);
    World target=outputPose[base+header.target];
    float offset=radians(path.offset)*(cross2(target.x,target.y)>0 ? 1 : -1);
    uint curve=0;
    float3 current=pathSample(path,start,total,position,curve);
    [loop] for(uint i=0;i<header.child;i++) {
        Command step=commands[first+i];
        World w=outputPose[base+step.bone];
        w.pos+=(current.xy-w.pos)*mix.y;
        float len=length(step.len*w.x);
        float space=path.spacingMode==2 ? spacing*total :
            ((path.spacingMode==0 ? step.len : 0)+spacing)*len/max(step.len,.00001);
        if(step.len<.00001 && (path.rotateMode==2 || path.spacingMode!=2)) space=0;
        position+=space;
        float3 next=current;
        if(path.rotateMode!=0 || i+1<header.child) next=pathSample(path,start,total,position,curve);
        float2 delta=next.xy-current.xy;
        float2 unscaled=w.x;
        if(path.rotateMode==2 && len>=.00001) w.x*=1+(length(delta)/len-1)*mix.x;
        if(mix.x>0) {
            float angle=path.rotateMode==0 ? current.z : (space<.00001 ? next.z : angleOf(delta));
            // ChainScale can collapse an axis to signed zero. atan2 retains its quadrant.
            float axisAngle=angleOf(w.x);
            if(all(abs(w.x)<1e-25) && (asuint(unscaled.x)&0x80000000u)!=0)
                axisAngle=(asuint(unscaled.y)&0x80000000u)!=0 ? -3.14159265 : 3.14159265;
            angle-=axisAngle;
            if(path.rotateMode==1 && path.offset==0) {
                float2 axis=direction(angle);
                next.xy+=(step.len*(axis.x*w.x+axis.y*perp(w.x))-delta)*mix.x;
            } else angle+=offset;
            float2 axis=direction(radians(wrap(degrees(angle)))*mix.x);
            w.x=axis.x*w.x+axis.y*perp(w.x);
            w.y=axis.x*w.y+axis.y*perp(w.y);
        }
        outputPose[base+step.bone]=w;
        if(step.save>=0) {
            int parent=defs[step.bone].parent;
            World parentWorld=(World)0;
            if(parent>=0) parentWorld=outputPose[base+parent];
            savePose(id,step.save,decompose(w,parentWorld,parent<0));
        }
        current=next;
    }
}

#endif
[numthreads(64,1,1)]
void Animate(uint id : SV_DispatchThreadID) {
    if (id >= count) return;
#ifdef MIXED_RIGS
    // Heterogeneous instances with topologically sorted, unconstrained rigs.
    Instance a=instances[id];
    State st=(State)0;
    st.times.x=frac(a.phase+elapsed*a.speed/a.duration)*a.duration;
    for (uint i=0; i<a.bones; ++i) {
        Bone b=defs[a.first+i];
        World parent=(World)0;
        if (b.parent>=0) parent=outputPose[a.pose+b.parent];
        outputPose[a.pose+i]=compose(b,localPose(a.first+i,st,id,-1),parent);
    }
#else
    uint base = id * boneCount;
#ifdef QUEUE
#ifdef EVENT_PASS
    if(deltaTime==-2){ clearEvents(id); return; }
#endif
    advanceQueue(id);
    State st=(State)0;
#else
    State st = stateAt(id);
#endif
#ifndef QUEUE
    if (playback) {
        World state;
        state.x = st.times.xy;
        state.y = float2(st.times.z,st.alpha);
        state.pos = float2(st.second ? 1 : 0,0);
        outputPose[stateIndex(id)]=state;
    }
#endif
    // Root SRVs have no bounds checks. Keep even speculative reads inside the key buffer.
    [branch] if (sampleBase && !playback) st.times.x = keys[sampleBase ? sampleBase+id : 0].time;
    for (uint i=0; i<commandCount; ++i) {
        Command op = commands[i];
        float t = st.times[op.layer];
        if (op.type == 5 || op.type==7) {
            solvePath(id,i+1,op,st);
            i+=op.child;
            continue;
        }
        if (op.type == 4) {
            World morph = (World)0;
            float frame = sampleTrack(uint2(op.child,op.target-1),t,0,false).x;
            morph.x = float2(floor(frame),min(floor(frame)+1,op.target-1));
            morph.y.x = frac(frame);
            outputPose[count*boneCount + id*morphs + op.bone] = morph;
            continue;
        }
        uint addr = base + op.bone;
        Bone b = defs[op.bone];
        World parent = (World)0;
        if (b.parent >= 0) parent = outputPose[base + b.parent];
        LocalPose p = localPose(op.bone,st,id,op.source);
        if (op.type == 0) {
            if (int(op.bone)==targetBone) {
                float2 ndc = (float2(targetX,targetY)-pan)/zoom;
                float2 cell = float2(cellWidth,cellHeight);
                float2 grid = (ndc*float2(.5,-.5)+.5)*float2(columns,rows);
                float2 d = grid-float2(id%columns,id/columns)-.5;
                float2 goal = bounds.xy + d*cell*float2(1,-1)/min(cell.x/bounds.z,cell.y/bounds.w);
                p.pos = toLocal(parent,goal);
            }
            if (op.rawShear >= 0) {
                p.shear.y += outputPose[appliedIndex(id,op.rawShear)].x.x;
                savePose(id,op.save,p);
            }
            outputPose[addr] = compose(b,p,parent);
            continue;
        }
        World target = outputPose[base + op.target];
        World current = outputPose[addr];
        if (op.type == 3) {
#ifdef QUEUE
            float4 m=float4(op.mix,op.translateMix,op.scaleMix,op.shearMix);
            if(op.mixKeys.y) m=resolveProperty(id,op.mixKeys.x,m,false,false);
#else
            float4 m = float4(sampleTrack(op.mixKeys,t,float2(op.mix,op.translateMix),false),
                              sampleTrack(op.extraKeys,t,float2(op.scaleMix,op.shearMix),false));
#endif
            if (op.flags&2) {
                LocalPose other = localPose(op.target,st,id,op.otherSource);
                if (op.rawShear >= 0) {
                    // A reset reads raw shear. Local constraint consumers read applied shear.
                    uint slot = appliedIndex(id,op.rawShear);
                    World raw = (World)0;
                    if (!(op.flags&4)) raw = outputPose[slot];
                    float delta = other.shear.y-p.shear.y+op.offsetShear;
                    raw.x.x += (delta-360*floor((delta+180)/360))*m.w;
                    outputPose[slot] = raw;
                }
                transformLocal(p,other,op,m);
                current = compose(b,p,parent);
            } else if (any(m.xy!=0) || any(m.zw>0)) {
                transformWorld(current,target,op,m);
                if (op.save>=0) p = decompose(current,parent,b.parent<0);
            }
        } else {
#ifdef QUEUE
            float4 mixed=float4(op.mix,op.softness,op.bend,op.flags&3);
            if(op.mixKeys.y) mixed=resolveProperty(id,op.mixKeys.x,mixed,true,false);
            float2 mixSoft=mixed.xy,discrete=mixed.zw;
#else
            float2 mixSoft = sampleTrack(op.mixKeys,t,float2(op.mix,op.softness),false);
            float2 discrete = sampleTrack(op.extraKeys,t,float2(op.bend,op.flags&3),false);
#endif
            uint flags = (op.flags&4) | uint(discrete.y);
            if (op.type == 1) {
                solveSingle(p,(b.mode&7),parent,target.pos-current.pos,target.pos,op.len,flags,mixSoft.x);
                current = compose(b,p,parent);
            } else {
                Bone child = defs[op.child];
                LocalPose q = localPose(op.child,st,id,mixSoft.x==0 ? -1 : op.otherSource);
                if (mixSoft.x==0 && op.rawShear>=0)
                    q.shear.y += outputPose[appliedIndex(id,op.rawShear)].x.x;
                if (mixSoft.x!=0) {
                    solvePair(p,q,parent,current,target.pos,op,(b.mode&7),flags,discrete.x,mixSoft.x,mixSoft.y);
                    current = compose(b,p,parent);
                }
                outputPose[base+op.child] = compose(child,q,current);
                savePose(id,op.saveChild,q);
            }
        }
        savePose(id,op.save,p);
        outputPose[addr] = current;
    }
#endif
}

// Skinning and the validation probe share the clocks resolved by Animate.
State readState(uint id) {
    State st = (State)0;
#ifndef QUEUE
    if (playback) {
        World state=poses[playback ? stateIndex(id) : 0];
        st.times=float3(state.x,state.y.x);
        st.alpha=state.y.y;
        st.second=state.pos.x>0;
    } else st.times.x=clipTime(id);
#endif
    return st;
}

float2 deformation(uint id,uint2 range) {
    float2 result=0;
    if (range.y) {
        World morph = poses[count*boneCount + id*morphs + range.y-1];
        uint2 k = range.x + uint2(morph.x);
        result=lerp(keys[k.x].value,keys[k.y].value,morph.y.x);
    }
    return result;
}

float2 skin(uint id, Vertex v,State st) {
    float2 p = 0;
#ifdef MAX_INFLUENCES
    [unroll(MAX_INFLUENCES)]
#endif
    for (uint j=0; j<v.n; ++j) {
        Weight influence = weights[v.first+j];
#ifdef MIXED_RIGS
        World w = poses[id + influence.bone];
#else
        World w = poses[id * boneCount + influence.bone];
#endif
        float2 local = influence.pos;
#ifdef MIXED_RIGS
        float2 offset=0;
#elif defined(QUEUE)
        float2 offset=0;
        if(influence.deform.y) offset=resolveDeform(id,influence.deform.x,v.visible.x,v.visible.y,1);
#else
        float2 offset = deformation(id,influence.deform);
        if (transitioning()) {
            // Switching attachments clears the outgoing mesh's deformation.
            if (v.alternate.y && (st.second || st.alpha>0)) {
                uint2 outgoing = st.second ? v.visible : v.alternate;
                if (sampleTrack(outgoing,st.second ? st.times.x : st.times.y,1,false).x<.5) offset=0;
            }
            offset=lerp(offset,deformation(id,influence.secondDeform),st.alpha);
        }
#endif
        local += offset;
        p += influence.factor * (transform(w,local) + w.pos);
    }
    return p;
}

#ifndef MIXED_RIGS
float4 tint(uint id,Vertex v,State st) {
#ifdef QUEUE
    return resolveProperty(id,v.colorLayer,v.setup,false,false);
#endif
    float t=st.times[v.colorLayer];
    return float4(sampleTrack(v.rg,t,v.setup.rg,false),sampleTrack(v.ba,t,v.setup.ba,false));
}

float3 darkTint(uint id,Vertex v,State st) {
#ifdef QUEUE
    return resolveProperty(id,v.visibilityLayer,float4(v.dark,0),false,false).xyz;
#endif
    float t=st.times[v.colorLayer];
    return float3(sampleTrack(v.darkRG,t,v.dark.rg,false),sampleTrack(v.darkB,t,v.dark.b,false).x);
}

float visibility(uint id,Vertex v,State st) {
#ifdef QUEUE
    return resolveAttachment(id,v.visible.x,v.visible.y,false);
#endif
    bool next = st.second && v.alternate.y;
    return sampleTrack(next ? v.alternate : v.visible,next ? st.times.y : st.times[v.visibilityLayer],1,false).x;
}

#ifndef EVENT_PASS
// Only the validation pass writes these values.
struct ProbePoint {
    float2 pos;
    float visible;
    float4 color;
    float3 dark;
};
RWStructuredBuffer<ProbePoint> points : register(u1);
[numthreads(64,1,1)]
void Probe(uint2 tid : SV_DispatchThreadID) {
    if (tid.x >= vertexCount) return;
    uint id = tid.y * (count-1) / max(1u,min(count,10000u)-1);
    Vertex v = vertices[tid.x];
    State st = readState(id);
    ProbePoint result;
    result.pos = skin(id,v,st);
    result.visible = visibility(id,v,st);
    result.color = tint(id,v,st);
    result.dark=darkTint(id,v,st);
    points[tid.y*vertexCount+tid.x] = result;
}

#endif
struct Pixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
    float4 color : COLOR;
    float3 dark : COLOR1;
    nointerpolation uint additive : TEXCOORD1;
    nointerpolation uint clipped : TEXCOORD2;
    float2 maskPos : TEXCOORD3;
    nointerpolation uint instance : TEXCOORD4;
};

Pixel VS(uint id : SV_InstanceID, uint index : SV_VertexID) {
    State st = readState(id);
    [branch] if(orderKeys.y) {
#ifdef QUEUE
        float original=0;
        [loop] for(uint i=0;i<queueSize;++i){
            uint2 r=uint2(keys[orderKeys.x+i].value);
            if(r.y){original=keys[r.x].value.y;break;}
        }
        float base=resolveAttachment(id,orderKeys.x,original,true);
#else
        float base=sampleTrack(orderKeys,st.times[orderLayer],keys[orderKeys.x].value.y,false).x;
#endif
        index=uint(keys[uint(base)+index].value.x);
    }
    Vertex v = vertices[index];
    Pixel o = (Pixel)0;
    if (visibility(id,v,st) < 0.5) {
        o.position = float4(2,2,0,1);
        return o;
    }
    float2 p = skin(id,v,st);
    o.instance=id;
    if(v.clipped) o.maskPos=clipBone==0xffffffffu ? p : toLocal(poses[id*boneCount+min(clipBone,boneCount-1)],p);
    if (followX>=0) p.x-=poses[id*boneCount+max(0,followX)].pos.x;
    float2 cell = float2(cellWidth,cellHeight);
    float2 center = float2(id % columns, id / columns) + 0.5;
    float2 local = (p - bounds.xy) * min(cell.x/bounds.z,cell.y/bounds.w) / cell;
    o.position = float4((center + float2(local.x,-local.y)) / float2(columns,rows)
                       * float2(2,-2) + float2(-1,1),0,1);
    o.position.xy = o.position.xy * zoom + pan;
    o.uv = v.uv;
    o.color = tint(id,v,st);
    o.dark=darkTint(id,v,st);
    o.additive = v.additive;
    o.clipped = v.clipped;

    return o;
}

float2 maskVertex(uint id,uint i) {
    float2 v=0;
    [branch] if(clipBone==0xffffffffu) v=poses[stateIndex(id)+(i+(playback?1:0))*count].pos;
    else v=keys[clipFirst+i].value;
    return v;
}

float4 PS(Pixel p) : SV_Target {
    // Weighted masks use the same world-space control storage as paths.
    if (p.clipped) {
        bool inside = false;
        float2 a = maskVertex(p.instance,clipSize-1);
        for (uint i=0;i<clipSize;i++) {
            float2 b = maskVertex(p.instance,i);
            if ((a.y>p.maskPos.y)!=(b.y>p.maskPos.y)) {
                float x = a.x + (p.maskPos.y-a.y)*(b.x-a.x)/(b.y-a.y);
                if (p.maskPos.x<x) inside = !inside;
            }
            a = b;
        }
        if (!inside) discard;
    }
    float4 texel=atlas.Sample(linearClamp,p.uv);
    float4 c=texel*p.color;
    c.rgb+=(1-texel.rgb)*p.dark;
    // Premultiply once so additive slots can preserve destination intensity with zero source alpha.
    return float4(c.rgb*c.a,p.additive ? 0 : c.a);
}

#endif

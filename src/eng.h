// eng.h — math and mesh building (C++23). No GL: the light baker compiles the same world natively.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

// ---------------- math ----------------
struct V3 {
    float x=0, y=0, z=0;
    V3() = default;
    V3(float a, float b, float c) : x(a), y(b), z(c) {}
    V3 operator+(V3 o) const { return {x+o.x, y+o.y, z+o.z}; }
    V3 operator-(V3 o) const { return {x-o.x, y-o.y, z-o.z}; }
    V3 operator-() const { return {-x, -y, -z}; }
    V3 operator*(float s) const { return {x*s, y*s, z*s}; }
    V3 operator*(V3 o) const { return {x*o.x, y*o.y, z*o.z}; }
    V3& operator+=(V3 o){ x+=o.x; y+=o.y; z+=o.z; return *this; }
    V3& operator*=(float s){ x*=s; y*=s; z*=s; return *this; }
};
struct V2 { float x=0, y=0; V2() = default; V2(float a, float b) : x(a), y(b) {} };
inline float dot(V3 a, V3 b){ return a.x*b.x + a.y*b.y + a.z*b.z; }
inline V3 cross(V3 a, V3 b){ return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
inline float len(V3 a){ return std::sqrt(dot(a,a)); }
inline V3 norm(V3 a){ float l = len(a); return l > 1e-9f ? a*(1.0f/l) : V3(0,1,0); }
inline float clampf(float v, float a, float b){ return v < a ? a : (v > b ? b : v); }
inline float mixf(float a, float b, float t){ return a + (b-a)*t; }
inline float smoothf(float e0, float e1, float x){ float t = clampf((x-e0)/(e1-e0), 0.f, 1.f); return t*t*(3-2*t); }
inline constexpr float PI = 3.14159265358979f;

struct M4 { // column-major, GL layout
    float m[16];
    M4(){ std::memset(m, 0, sizeof m); m[0]=m[5]=m[10]=m[15]=1.f; }
    static M4 mul(const M4& a, const M4& b){
        M4 r;
        for (int c = 0; c < 4; c++) for (int ro = 0; ro < 4; ro++){
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k*4+ro] * b.m[c*4+k];
            r.m[c*4+ro] = s;
        }
        return r;
    }
    static M4 perspective(float fovy, float aspect, float zn, float zf){
        M4 r; float f = 1.f / std::tan(fovy * 0.5f);
        r.m[0] = f / aspect; r.m[5] = f;
        r.m[10] = (zf+zn)/(zn-zf); r.m[11] = -1.f;
        r.m[14] = 2*zf*zn/(zn-zf); r.m[15] = 0;
        return r;
    }
    static M4 lookAt(V3 eye, V3 at, V3 up){
        V3 f = norm(at - eye), s = norm(cross(f, up)), u = cross(s, f);
        M4 r;
        r.m[0]=s.x; r.m[4]=s.y; r.m[8]=s.z;
        r.m[1]=u.x; r.m[5]=u.y; r.m[9]=u.z;
        r.m[2]=-f.x; r.m[6]=-f.y; r.m[10]=-f.z;
        r.m[12]=-dot(s,eye); r.m[13]=-dot(u,eye); r.m[14]=dot(f,eye);
        return r;
    }
    static M4 ortho(float l, float r, float b, float t, float n, float f){
        M4 m; float rl = r - l, tb = t - b, fn = f - n;
        m.m[0] = 2/rl; m.m[5] = 2/tb; m.m[10] = -2/fn;
        m.m[12] = -(r+l)/rl; m.m[13] = -(t+b)/tb; m.m[14] = -(f+n)/fn;
        return m;
    }
    static M4 translate(V3 t){ M4 r; r.m[12]=t.x; r.m[13]=t.y; r.m[14]=t.z; return r; }
    static M4 rotY(float a){ M4 r; float c=std::cos(a), s=std::sin(a);
        r.m[0]=c; r.m[2]=-s; r.m[8]=s; r.m[10]=c; return r; }
    static M4 rotX(float a){ M4 r; float c=std::cos(a), s=std::sin(a);
        r.m[5]=c; r.m[6]=s; r.m[9]=-s; r.m[10]=c; return r; }
    static M4 rotZ(float a){ M4 r; float c=std::cos(a), s=std::sin(a);
        r.m[0]=c; r.m[1]=s; r.m[4]=-s; r.m[5]=c; return r; }
    static M4 scale(V3 s){ M4 r; r.m[0]=s.x; r.m[5]=s.y; r.m[10]=s.z; return r; }
    V3 point(V3 p) const { return { m[0]*p.x + m[4]*p.y + m[8]*p.z + m[12], m[1]*p.x + m[5]*p.y + m[9]*p.z + m[13], m[2]*p.x + m[6]*p.y + m[10]*p.z + m[14] }; }
    V3 dir(V3 d) const { return { m[0]*d.x + m[4]*d.y + m[8]*d.z, m[1]*d.x + m[5]*d.y + m[9]*d.z, m[2]*d.x + m[6]*d.y + m[10]*d.z }; }
};

// ---------------- mesh builder (pos3 normal3 uv2 mat1) ----------------
struct Vert { float px,py,pz, nx,ny,nz, u,v, mt; };

struct MeshBuilder {
    std::vector<Vert> v;
    void clear(){ v.clear(); }
    void reserve(size_t n){ v.reserve(n); }
    void vert(V3 p, V3 n, float u, float fv, float mat){
        v.push_back({p.x,p.y,p.z, n.x,n.y,n.z, u,fv, mat});
    }
    void quad(V3 a, V3 b, V3 c, V3 d, V3 n, float u0,float v0,float u1,float v1, float mat){
        vert(a,n,u0,v0,mat); vert(b,n,u1,v0,mat); vert(c,n,u1,v1,mat);
        vert(a,n,u0,v0,mat); vert(c,n,u1,v1,mat); vert(d,n,u0,v1,mat);
    }
    // a quad whose corners carry their own normals (spheres, lathes)
    void quadN(V3 a, V3 na, V3 b, V3 nb, V3 c, V3 nc, V3 d, V3 nd, float mat){
        vert(a,na,0,0,mat); vert(b,nb,1,0,mat); vert(c,nc,1,1,mat);
        vert(a,na,0,0,mat); vert(c,nc,1,1,mat); vert(d,nd,0,1,mat);
    }
    // the same, each corner with its own uv: a smoothly shaded cloth or card that reads a texture
    void quadN(V3 a, V3 na, V3 b, V3 nb, V3 c, V3 nc, V3 d, V3 nd, float ua, float va, float ub, float vb, float uc, float vc, float ud, float vd, float mat){
        vert(a,na,ua,va,mat); vert(b,nb,ub,vb,mat); vert(c,nc,uc,vc,mat);
        vert(a,na,ua,va,mat); vert(c,nc,uc,vc,mat); vert(d,nd,ud,vd,mat);
    }
    // a flat triangle with one normal
    void tri(V3 a, V3 b, V3 c, V3 n, float mat){
        n = (len(n) > 1e-6f) ? norm(n) : norm(cross(b - a, c - a));
        vert(a,n,0,0,mat); vert(b,n,1,0,mat); vert(c,n,0.5f,1,mat);
    }
    // axis-aligned box; every face spans uv 0..us (canvases, emissive shapes)
    void box(V3 mn, V3 mx, float mat, float us = 1.f){
        V3 n;
        n={0,0,-1}; quad({mn.x,mn.y,mn.z},{mx.x,mn.y,mn.z},{mx.x,mx.y,mn.z},{mn.x,mx.y,mn.z}, n, 0,0,us,us,mat);
        n={0,0, 1}; quad({mx.x,mn.y,mx.z},{mn.x,mn.y,mx.z},{mn.x,mx.y,mx.z},{mx.x,mx.y,mx.z}, n, 0,0,us,us,mat);
        n={-1,0,0}; quad({mn.x,mn.y,mn.z},{mn.x,mn.y,mx.z},{mn.x,mx.y,mx.z},{mn.x,mx.y,mn.z}, n, 0,0,us,us,mat);
        n={ 1,0,0}; quad({mx.x,mn.y,mn.z},{mx.x,mn.y,mx.z},{mx.x,mx.y,mx.z},{mx.x,mx.y,mn.z}, n, 0,0,us,us,mat);
        n={0,-1,0}; quad({mn.x,mn.y,mn.z},{mx.x,mn.y,mn.z},{mx.x,mx.y,mx.z},{mn.x,mx.y,mx.z}, n, 0,0,us,us,mat);
        n={ 0,1,0}; quad({mn.x,mx.y,mn.z},{mx.x,mx.y,mn.z},{mx.x,mx.y,mx.z},{mn.x,mx.y,mx.z}, n, 0,0,us,us,mat);
    }
    // the six faces of a box as separate calls, so a wall can pick the faces that are ever seen
    void boxFaces(V3 mn, V3 mx, float mat, int faces /* bit0 -z, 1 +z, 2 -x, 3 +x, 4 -y, 5 +y */){
        if (faces & 1) quad({mn.x,mn.y,mn.z},{mx.x,mn.y,mn.z},{mx.x,mx.y,mn.z},{mn.x,mx.y,mn.z}, {0,0,-1}, 0,0,1,1,mat);
        if (faces & 2) quad({mx.x,mn.y,mx.z},{mn.x,mn.y,mx.z},{mn.x,mx.y,mx.z},{mx.x,mx.y,mx.z}, {0,0, 1}, 0,0,1,1,mat);
        if (faces & 4) quad({mn.x,mn.y,mn.z},{mn.x,mn.y,mx.z},{mn.x,mx.y,mx.z},{mn.x,mx.y,mn.z}, {-1,0,0}, 0,0,1,1,mat);
        if (faces & 8) quad({mx.x,mn.y,mn.z},{mx.x,mn.y,mx.z},{mx.x,mx.y,mx.z},{mx.x,mx.y,mn.z}, { 1,0,0}, 0,0,1,1,mat);
        if (faces & 16) quad({mn.x,mn.y,mn.z},{mx.x,mn.y,mn.z},{mx.x,mx.y,mx.z},{mn.x,mx.y,mx.z}, {0,-1,0}, 0,0,1,1,mat);
        if (faces & 32) quad({mn.x,mx.y,mn.z},{mx.x,mx.y,mn.z},{mx.x,mx.y,mx.z},{mn.x,mx.y,mx.z}, {0, 1,0}, 0,0,1,1,mat);
    }
    // an axis-aligned rectangle on a wall plane, split into cells no larger than `cell` metres:
    // axis 0 = a wall in the yz plane (normal ±x), 1 = a wall in the xy plane (normal ±z), 2 = a floor/ceiling (normal ±y)
    void rect(int axis, float pos, float a0, float a1, float b0, float b1, float sign, float mat, float cell = 0.f){
        int na = cell > 0.f ? (int)std::ceil((a1 - a0) / cell) : 1, nb = cell > 0.f ? (int)std::ceil((b1 - b0) / cell) : 1;
        if (na < 1) na = 1; if (nb < 1) nb = 1;
        for (int i = 0; i < na; i++) for (int j = 0; j < nb; j++){
            float u0 = mixf(a0, a1, float(i)/na), u1 = mixf(a0, a1, float(i+1)/na);
            float v0 = mixf(b0, b1, float(j)/nb), v1 = mixf(b0, b1, float(j+1)/nb);
            V3 n = axis == 0 ? V3{sign,0,0} : axis == 1 ? V3{0,0,sign} : V3{0,sign,0};
            auto P = [&](float a, float b) -> V3 { return axis == 0 ? V3{pos, b, a} : axis == 1 ? V3{a, b, pos} : V3{a, pos, b}; };
            // wind so the face normal agrees with n
            V3 p00 = P(u0,v0), p10 = P(u1,v0), p11 = P(u1,v1), p01 = P(u0,v1);
            V3 wn = norm(cross(p10 - p00, p11 - p00));
            if (dot(wn, n) < 0.f) quad(p10, p00, p01, p11, n, 0,0,1,1,mat); else quad(p00, p10, p11, p01, n, 0,0,1,1,mat);
        }
    }
    void cyl(V3 base, float r, float h, int seg, float mat, bool caps = true){
        const V3 up{0,h,0}, top = base + up;
        V3 n0{1,0,0};
        for (int i = 0; i < seg; i++){
            const float a = float(i+1)/seg*2*PI;
            const V3 n1 = i+1 == seg ? V3{1,0,0} : V3{std::cos(a),0,std::sin(a)};
            const V3 p0 = base+n0*r, p1 = base+n1*r;
            const float u0 = float(i)/seg, u1 = float(i+1)/seg;
            quadN(p0,n0,p1,n1,p1+up,n1,p0+up,n0,u0,0,u1,0,u1,1,u0,1,mat);
            if (caps){
                auto cap = [&](V3 c, V3 first, V3 second, V3 n){
                    vert(c,n,.5f,.5f,mat);
                    vert(c+first*r,n,.5f+first.x*.5f,.5f+first.z*.5f,mat);
                    vert(c+second*r,n,.5f+second.x*.5f,.5f+second.z*.5f,mat);
                };
                cap(top,n1,n0,{0,1,0}); cap(base,n0,n1,{0,-1,0});
            }
            n0 = n1;
        }
    }
    void disc(V3 c, float r, int seg, float mat){ // horizontal disc, up-facing
        V3 d0{1,0,0};
        for (int i = 0; i < seg; i++){
            const float a = float(i+1)/seg*2*PI;
            const V3 d1 = i+1 == seg ? V3{1,0,0} : V3{std::cos(a),0,std::sin(a)};
            const V3 n{0,1,0};
            vert(c,n,.5f,.5f,mat);
            vert(c+d1*r,n,.5f+d1.x*.5f,.5f+d1.z*.5f,mat);
            vert(c+d0*r,n,.5f+d0.x*.5f,.5f+d0.z*.5f,mat);
            d0 = d1;
        }
    }
    void sphere(V3 c, float r, int stacks, int slices, float mat){
        ellipsoid(c, {r,r,r}, stacks, slices, mat);
    }
    // Continuous UVs and geometric normals around the poles and seam.
    void ellipsoid(V3 c, V3 rad, int stacks, int slices, float mat){
        const V3 inv{1.f/rad.x, 1.f/rad.y, 1.f/rad.z};
        auto normal = [&](V3 d){ return norm(V3{d.x*inv.x,d.y*inv.y,d.z*inv.z}); };
        auto point = [&](V3 d){ return c+V3{d.x*rad.x,d.y*rad.y,d.z*rad.z}; };
        float y0 = 1.f, r0 = 0.f;
        for (int i = 0; i < stacks; i++){
            const float t = float(i+1)/stacks*PI;
            const bool bottom = i+1 == stacks;
            const float y1 = bottom ? -1.f : std::cos(t), r1 = bottom ? 0.f : std::sin(t);
            const float v0 = float(i)/stacks, v1 = float(i+1)/stacks;
            float ax = 1.f, az = 0.f;
            for (int j = 0; j < slices; j++){
                const float a = float(j+1)/slices*2*PI;
                const float bx = j+1 == slices ? 1.f : std::cos(a), bz = j+1 == slices ? 0.f : std::sin(a);
                const float u0 = float(j)/slices, u1 = float(j+1)/slices;
                const V3 aa{ax*r0,y0,az*r0}, ab{bx*r0,y0,bz*r0}, bb{bx*r1,y1,bz*r1}, ba{ax*r1,y1,az*r1};
                if (i != 0){
                    vert(point(aa),normal(aa),u0,v0,mat); vert(point(ab),normal(ab),u1,v0,mat);
                    vert(point(bb),normal(bb),bottom ? (u0+u1)*.5f : u1,v1,mat);
                }
                if (!bottom){
                    vert(point(aa),normal(aa),i == 0 ? (u0+u1)*.5f : u0,v0,mat);
                    vert(point(bb),normal(bb),u1,v1,mat); vert(point(ba),normal(ba),u0,v1,mat);
                }
                ax = bx; az = bz;
            }
            y0 = y1; r0 = r1;
        }
    }
    // vertical quad billboard facing yaw (for flames, glows)
    void billboard(V3 c, float w, float h, float camYaw, float mat){
        float s = std::sin(camYaw), co = std::cos(camYaw);
        V3 r{co, 0, s}; // perpendicular to view dir on XZ
        V3 a = c - r*w, b = c + r*w, d = a + V3(0,h,0), e = b + V3(0,h,0);
        quad(a,b,e,d, {0,0,1}, 0,0,1,1, mat);
    }
    // a billboard whose quad carries uv 0..1 across (w,h) centred on c, for sprites read from a texture
    void sprite(V3 c, float w, float h, float camYaw, float mat){
        billboard(c - V3{0, h*0.5f, 0}, w, h, camYaw, mat);
    }
    // revolve a profile of (radius, height) around Y at `base`; the solid is on the profile's left
    void lathe(V3 base, const V2* prof, int n, int seg, float mat, float s = 1.f){
        float arc = 0.f, radius = 0.f;
        for (int k = 0; k < n; k++) radius = std::max(radius, prof[k].x);
        auto face = [&](int k){
            const float dr = prof[k+1].x-prof[k].x, dy = prof[k+1].y-prof[k].y;
            const float size = std::sqrt(dr*dr + dy*dy);
            return size > 1e-6f ? V3{dy/size,-dr/size,0} : V3{};
        };
        auto smooth = [](V3 n, V3 next){ return dot(n,next) > .7071f ? norm(n+next) : n; };
        for (int k = 0; k+1 < n; k++){
            const auto [r0,y0] = prof[k];
            const auto [r1,y1] = prof[k+1];
            const V3 f = face(k);
            if (dot(f,f) < .5f) continue;
            const float length = std::sqrt((r1-r0)*(r1-r0) + (y1-y0)*(y1-y0));
            const V3 n0 = k ? smooth(f,face(k-1)) : f;
            const V3 n1 = k+2 < n ? smooth(f,face(k+1)) : f;
            float c0 = 1.f, s0 = 0.f;
            for (int i = 0; i < seg; i++){
                const float a = float(i+1)/seg*2*PI;
                const float c1 = i+1 == seg ? 1.f : std::cos(a), s1 = i+1 == seg ? 0.f : std::sin(a);
                const V3 pa = base+V3{c0*r0,y0,s0*r0}, pb = base+V3{c1*r0,y0,s1*r0};
                const V3 pc = base+V3{c1*r1,y1,s1*r1}, pd = base+V3{c0*r1,y1,s0*r1};
                const V3 na{c0*n0.x,n0.y,s0*n0.x}, nb{c1*n0.x,n0.y,s1*n0.x};
                const V3 nc{c1*n1.x,n1.y,s1*n1.x}, nd{c0*n1.x,n1.y,s0*n1.x};
                const float u1 = a*radius*s, u0 = float(i)/seg*(2*PI*radius*s), v0 = arc*s, v1 = (arc+length)*s;
                if (r0 > 0.f){ vert(pa,na,u0,v0,mat); vert(pb,nb,u1,v0,mat); vert(pc,nc,u1,v1,mat); }
                if (r1 > 0.f){ vert(pa,na,u0,v0,mat); vert(pc,nc,u1,v1,mat); vert(pd,nd,u0,v1,mat); }
                c0 = c1; s0 = s1;
            }
            arc += length;
        }
    }
    // ring of circular cross-section around the Y axis at c
    void torus(V3 c, float R, float r, int su, int sv, float mat){
        for (int i = 0; i < su; i++) for (int j = 0; j < sv; j++){
            float a0=float(i)/su*2*PI, a1=float(i+1)/su*2*PI, b0=float(j)/sv*2*PI, b1=float(j+1)/sv*2*PI;
            auto P=[&](float a, float b){ float cb=std::cos(b); return V3{c.x+std::cos(a)*(R+r*cb), c.y+r*std::sin(b), c.z+std::sin(a)*(R+r*cb)}; };
            auto N=[&](float a, float b){ float cb=std::cos(b); return V3{std::cos(a)*cb, std::sin(b), std::sin(a)*cb}; };
            quadN(P(a0,b0),N(a0,b0),P(a1,b0),N(a1,b0),P(a1,b1),N(a1,b1),P(a0,b1),N(a0,b1),
                  a0*R,b0*r,a1*R,b0*r,a1*R,b1*r,a0*R,b1*r,mat);
        }
    }
    // faceted gem (square bipyramid), flat-shaded
    void octa(V3 c, float rxz, float ry, float mat){
        V3 top{c.x,c.y+ry,c.z}, bot{c.x,c.y-ry,c.z}, px{c.x+rxz,c.y,c.z}, nx{c.x-rxz,c.y,c.z}, pz{c.x,c.y,c.z+rxz}, nz{c.x,c.y,c.z-rxz};
        tri(top,px,pz,{0,0,0},mat); tri(top,pz,nx,{0,0,0},mat); tri(top,nx,nz,{0,0,0},mat); tri(top,nz,px,{0,0,0},mat);
        tri(bot,pz,px,{0,0,0},mat); tri(bot,nx,pz,{0,0,0},mat); tri(bot,nz,nx,{0,0,0},mat); tri(bot,px,nz,{0,0,0},mat);
    }
    // tapered block: rectangle w0×d0 at c.y to w1×d1 at c.y+h (plinths, capitals, bevelled shelves)
    void frustum(V3 c, float w0, float d0, float w1, float d1, float h, float mat){
        V3 b0{c.x-w0/2,c.y,c.z-d0/2}, b1{c.x+w0/2,c.y,c.z-d0/2}, b2{c.x+w0/2,c.y,c.z+d0/2}, b3{c.x-w0/2,c.y,c.z+d0/2};
        V3 t0{c.x-w1/2,c.y+h,c.z-d1/2}, t1{c.x+w1/2,c.y+h,c.z-d1/2}, t2{c.x+w1/2,c.y+h,c.z+d1/2}, t3{c.x-w1/2,c.y+h,c.z+d1/2};
        auto side=[&](V3 a, V3 b, V3 tb, V3 ta){ quad(a,b,tb,ta, norm(cross(ta-a, b-a)), 0,0,len(b-a),h, mat); };
        side(b0,b1,t1,t0); side(b1,b2,t2,t1); side(b2,b3,t3,t2); side(b3,b0,t0,t3);
        quad(t0,t1,t2,t3, {0,1,0}, 0,0,w1,d1, mat);
    }
    // sweep a moulding profile (out, up) along `dir` for length L from `base`; list the profile with the solid on its left
    void sweep(V3 base, V3 dir, float L, V3 out, V3 side, const V2* prof, int n, float mat, float s = 1.f){
        float arc = 0.f;
        for (int k = 0; k + 1 < n; k++){
            float d0=prof[k].x, h0=prof[k].y, d1=prof[k+1].x, h1=prof[k+1].y;
            float dd=d1-d0, dh=h1-h0, l=std::sqrt(dd*dd+dh*dh);
            if (l < 1e-6f) continue;
            V3 n = norm(out*(dh/l) + side*(-dd/l));
            V3 a = base + out*d0 + side*h0, b = base + out*d1 + side*h1;
            quad(a, a + dir*L, b + dir*L, b, n, 0, arc*s, L*s, (arc+l)*s, mat);
            arc += l;
        }
    }
    void add(const MeshBuilder& src, const M4& m){
        // Cofactor columns transform normals correctly under non-uniform scale too.
        const V3 x{m.m[0],m.m[1],m.m[2]}, y{m.m[4],m.m[5],m.m[6]}, z{m.m[8],m.m[9],m.m[10]};
        const V3 cx = cross(y,z), cy = cross(z,x), cz = cross(x,y);
        const float sense = dot(x,cx) < 0.f ? -1.f : 1.f;
        for (const auto& w : src.v){
            V3 p{w.px,w.py,w.pz}, n{w.nx,w.ny,w.nz};
            V3 q{ m.m[0]*p.x + m.m[4]*p.y + m.m[8]*p.z + m.m[12],
                  m.m[1]*p.x + m.m[5]*p.y + m.m[9]*p.z + m.m[13],
                  m.m[2]*p.x + m.m[6]*p.y + m.m[10]*p.z + m.m[14] };
            vert(q, norm(cx*n.x + cy*n.y + cz*n.z)*sense, w.u, w.v, w.mt);
        }
    }
};

// ---------------------------------------------------------------- cloth
// a cloth hung from one edge: Verlet particles on a grid, pinned along the edge at i = 0, held in shape by structural,
// shear and bend links, moved by gravity and by a wind that presses on it through its normals. A world steps it once a
// frame and emits it into its dynamic mesh — a flag, a banner, a curtain. Deterministic for a given wind.
struct Cloth {
    int nx = 0, ny = 0;                                       // cells; (nx + 1)(ny + 1) particles
    V3 o{0,0,0}, ex{1,0,0}, ey{0,1,0};                        // the rest grid: particle (i, j) at o + ex·(i/nx) + ey·(j/ny); i = 0 is the hung edge
    std::vector<V3> p, q, n;                                  // position, the position before the last step, the normal
    float damping = 0.985f;                                   // how much of its velocity a particle keeps each step: the air's hold
    float shear = 0.8f, bend = 0.35f;                         // the stiffness of the diagonal links and of the two-step links (the structural ones are rigid)
    float gravity = 9.8f, pressure = 0.6f, drag = 0.15f;      // accelerations: weight; the wind's press through the cloth per (m/s)²; the wind's pull along itself per m/s
    int iterations = 8;
    void init(int nx_, int ny_, V3 o_, V3 ex_, V3 ey_){
        nx = nx_; ny = ny_; o = o_; ex = ex_; ey = ey_; p.clear(); q.clear();
        for (int j = 0; j <= ny; j++) for (int i = 0; i <= nx; i++){ V3 r = o + ex*((float)i/nx) + ey*((float)j/ny); p.push_back(r); q.push_back(r); }
        n.assign(p.size(), V3{0,0,1});
    }
    V3& at(std::vector<V3>& v, int i, int j){ return v[(size_t)j*(nx + 1) + i]; }
    const V3& at(const std::vector<V3>& v, int i, int j) const { return v[(size_t)j*(nx + 1) + i]; }
    // one step of dt seconds, under a wind velocity in m/s
    void step(float dt, V3 wind){
        if (nx <= 0 || ny <= 0 || dt <= 0.f) return;
        dt = std::fmin(dt, 1.f/30.f); float dt2 = dt*dt;
        for (int j = 0; j <= ny; j++) for (int i = 0; i <= nx; i++){          // each particle's normal, from its neighbours
            V3 dx = i < nx ? at(p,i+1,j) - at(p,i,j) : at(p,i,j) - at(p,i-1,j);
            V3 dy = j < ny ? at(p,i,j+1) - at(p,i,j) : at(p,i,j) - at(p,i,j-1);
            V3 nn = cross(dx, dy); at(n,i,j) = len(nn) > 1e-9f ? norm(nn) : V3{0,0,1};
        }
        for (int j = 0; j <= ny; j++) for (int i = 1; i <= nx; i++){          // the hung edge stays
            V3& pp = at(p,i,j); V3& qq = at(q,i,j); V3 nn = at(n,i,j); float face = dot(nn, wind);
            V3 a = V3{0,-gravity,0} + wind*drag + nn*(face*std::fabs(face)*pressure);
            V3 next = pp + (pp - qq)*damping + a*dt2;
            V3 mv = next - pp; float l = len(mv); if (l > 0.08f) next = pp + mv*(0.08f/l);   // never more than 8 cm a step: a gust cannot tear it
            qq = pp; pp = next;
        }
        float dx = len(ex)/(float)nx, dy = len(ey)/(float)ny, diag = std::sqrt(dx*dx + dy*dy);
        auto link = [&](int i1, int j1, int i2, int j2, float rest, float s){
            V3& a = at(p,i1,j1); V3& b = at(p,i2,j2); V3 d = b - a; float l = len(d); if (l < 1e-6f) return;
            float k = (l - rest)/l*s; bool pa = i1 == 0, pb = i2 == 0;
            if (pa && pb) return;
            if (pa) b = b - d*k; else if (pb) a = a + d*k; else { a = a + d*(k*0.5f); b = b - d*(k*0.5f); }
        };
        for (int it = 0; it < iterations; it++)
            for (int j = 0; j <= ny; j++) for (int i = 0; i <= nx; i++){
                if (i < nx) link(i,j,i+1,j, dx, 1.f);
                if (j < ny) link(i,j,i,j+1, dy, 1.f);
                if (i < nx && j < ny){ link(i,j,i+1,j+1, diag, shear); link(i+1,j,i,j+1, diag, shear); }
                if (i + 2 <= nx) link(i,j,i+2,j, 2.f*dx, bend);
                if (j + 2 <= ny) link(i,j,i,j+2, 2.f*dy, bend);
            }
    }
    // the cloth as quads with a normal at every corner: uv across and down the rest grid, (0, 1) at the hung edge's first corner
    void emit(MeshBuilder& dst, int mat) const {
        for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++){
            float u0 = (float)i/nx, u1 = (float)(i+1)/nx, v0 = 1.f - (float)j/ny, v1 = 1.f - (float)(j+1)/ny;
            dst.quadN(at(p,i,j), at(n,i,j), at(p,i+1,j), at(n,i+1,j), at(p,i+1,j+1), at(n,i+1,j+1), at(p,i,j+1), at(n,i,j+1), u0, v0, u1, v0, u1, v1, u0, v1, mat);
        }
    }
};

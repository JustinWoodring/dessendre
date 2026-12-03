// lint.cpp — a world's spatial audit, natively. It builds the world exactly as the page and the baker do
// and reports what the eye would catch late: faces that share a plane (shimmer), props that intersect each
// other or a wall, props that float or sink, colliders that do not cover their prop, seats that look the
// wrong way. With --plan it also writes one top-down drawing per zone (.build/lint/<zone>.svg).
//   lint <world-dir> [--plan] [--all]      (--all lists same-material pairs too)
#include <dessendre/dessendre.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <deque>
#include <set>
#include <unistd.h>

static World* W;
struct Box { V3 lo{1e9f,1e9f,1e9f}, hi{-1e9f,-1e9f,-1e9f}; void add(V3 p){ lo = V3{std::min(lo.x,p.x), std::min(lo.y,p.y), std::min(lo.z,p.z)}; hi = V3{std::max(hi.x,p.x), std::max(hi.y,p.y), std::max(hi.z,p.z)}; }
              V3 size() const { return hi - lo; } V3 c() const { return (lo + hi)*0.5f; } };
// a prop's footprint as it stands: a box turned about Y (a turned chair's axis-aligned box is full of empty corners)
struct Obb { V2 c, half; float yaw = 0.f; bool ok = false; };
static V2 rot(V2 v, float a){ float c = std::cos(a), s = std::sin(a); return V2{c*v.x - s*v.y, s*v.x + c*v.y}; }
// the least overlap of two turned boxes along their four axes, or -1 when an axis separates them
static float obbOverlap(const Obb& a, const Obb& b){
    V2 axes[4] = {rot(V2{1,0}, a.yaw), rot(V2{0,1}, a.yaw), rot(V2{1,0}, b.yaw), rot(V2{0,1}, b.yaw)};
    V2 d{b.c.x - a.c.x, b.c.y - a.c.y}; float least = 1e9f;
    for (const V2& ax : axes){
        float ra = std::fabs(ax.x*a.half.x*(float)std::cos(a.yaw) + ax.y*a.half.x*(float)std::sin(a.yaw)) + std::fabs(-ax.x*a.half.y*(float)std::sin(a.yaw) + ax.y*a.half.y*(float)std::cos(a.yaw));
        float rb = std::fabs(ax.x*b.half.x*(float)std::cos(b.yaw) + ax.y*b.half.x*(float)std::sin(b.yaw)) + std::fabs(-ax.x*b.half.y*(float)std::sin(b.yaw) + ax.y*b.half.y*(float)std::cos(b.yaw));
        float dist = std::fabs(d.x*ax.x + d.y*ax.y);
        if (dist > ra + rb) return -1.f;
        least = std::min(least, ra + rb - dist);
    }
    return least;
}
static int g_findings = 0;
static void finding(const char* kind, const std::string& what){ printf("  %-14s %s\n", kind, what.c_str()); g_findings++; }

// ---------------------------------------------------------------- coplanar faces
struct Tri { V3 a, b, c, n; float d; int mat; int tag; bool back; };   // back: the face looked the other way before its plane's normal was canonicalised
static V3 quant(V3 n){ return V3{std::round(n.x*64.f)/64.f, std::round(n.y*64.f)/64.f, std::round(n.z*64.f)/64.f}; }
// the plane's 2D basis: u along the normal's smallest component, v = n × u
static void basis(V3 n, V3& u, V3& v){ V3 a = std::fabs(n.x) < std::fabs(n.y) ? (std::fabs(n.x) < std::fabs(n.z) ? V3{1,0,0} : V3{0,0,1}) : (std::fabs(n.y) < std::fabs(n.z) ? V3{0,1,0} : V3{0,0,1});
    u = norm(cross(a, n)); v = cross(n, u); }
static float area2(V2 a, V2 b, V2 c){ return std::fabs((b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x))*0.5f; }
// clip polygon `poly` by the half-plane left of the directed edge p→q
static std::vector<V2> clip(std::vector<V2> poly, V2 p, V2 q){
    std::vector<V2> out; if (poly.empty()) return out;
    auto side = [&](V2 x){ return (q.x-p.x)*(x.y-p.y) - (q.y-p.y)*(x.x-p.x); };
    for (size_t i = 0; i < poly.size(); i++){
        V2 a = poly[i], b = poly[(i+1)%poly.size()]; float sa = side(a), sb = side(b);
        if (sa >= 0) out.push_back(a);
        if ((sa > 0 && sb < 0) || (sa < 0 && sb > 0)){ float t = sa/(sa - sb); out.push_back(V2{a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t}); }
    }
    return out;
}
// the overlap of two triangles in 2D: its area (0 when they do not overlap) and its centre
static float overlapCentre(V2 a[3], V2 b[3], V2& centre){
    std::vector<V2> poly(a, a + 3);
    for (int i = 0; i < 3 && !poly.empty(); i++) poly = clip(poly, b[i], b[(i+1)%3]);
    float s = 0, cx = 0, cy = 0;
    for (size_t i = 0; i < poly.size(); i++){ V2 p = poly[i], q = poly[(i+1)%poly.size()]; float cr = p.x*q.y - q.x*p.y; s += cr; cx += (p.x + q.x)*cr; cy += (p.y + q.y)*cr; }
    if (std::fabs(s) > 1e-12f) centre = V2{cx/(3.f*s), cy/(3.f*s)}; else centre = V2{0, 0};   // the polygon centroid: a third of the way round its edge, weighted
    return std::fabs(s)*0.5f;
}
// every face of the static mesh, bucketed by half-metre cell, to ask what stands over a point
struct Grid { std::vector<Tri> tris; std::map<int, std::vector<int>> cells; };
static int cellOf(V3 p){ return (((int)std::floor(p.x*2.f) + 256) << 20) | (((int)std::floor(p.y*2.f) + 256) << 10) | ((int)std::floor(p.z*2.f) + 256); }
static Grid buildGrid(const MeshBuilder& mb){
    Grid g;
    for (size_t i = 0; i + 2 < mb.v.size(); i += 3){
        V3 a{mb.v[i].px, mb.v[i].py, mb.v[i].pz}, b{mb.v[i+1].px, mb.v[i+1].py, mb.v[i+1].pz}, c{mb.v[i+2].px, mb.v[i+2].py, mb.v[i+2].pz};
        V3 n = cross(b - a, c - a); float l = len(n);
        g.tris.push_back({a, b, c, l > 1e-9f ? n*(1.f/l) : V3{0,1,0}, l > 1e-9f ? 1.f : 0.f, (int)mb.v[i].mt, (int)(i/3), false});
        if (l <= 1e-9f) continue;
        Box box; box.add(a); box.add(b); box.add(c); V3 sz = box.size();
        if (sz.x > 14.f || sz.y > 14.f || sz.z > 14.f) continue;                 // the sky and the far land: nothing stands on them (the terrace, 13 m across, is a floor)
        for (float x = box.lo.x - 0.5f; ; x += 0.5f){ for (float y = box.lo.y - 0.5f; ; y += 0.5f){ for (float z = box.lo.z - 0.5f; ; z += 0.5f){ g.cells[cellOf(V3{x,y,z})].push_back((int)(i/3)); if (z >= box.hi.z + 0.5f) break; } if (y >= box.hi.y + 0.5f) break; } if (x >= box.hi.x + 0.5f) break; }
    }
    return g;
}
// is a face of the house under this point, within a millimetre of its plane, other than the two named?
static bool faceAt(const Grid& g, V3 q, int s1, int s2){
    auto it = g.cells.find(cellOf(q)); if (it == g.cells.end()) return false;
    for (int t : it->second){
        if (t == s1 || t == s2) continue; const Tri& T = g.tris[t]; if (T.d < 0.5f) continue;
        if (std::fabs(dot(T.n, q - T.a)) > 1e-3f) continue;
        V3 v0 = T.b - T.a, v1 = T.c - T.a, v2 = q - T.a; float d00 = dot(v0,v0), d01 = dot(v0,v1), d11 = dot(v1,v1), d20 = dot(v2,v0), d21 = dot(v2,v1);
        float den = d00*d11 - d01*d01; if (std::fabs(den) < 1e-14f) continue;
        float s = (d11*d20 - d01*d21)/den, u = (d00*d21 - d01*d20)/den;
        if (s >= -1e-4f && u >= -1e-4f && s + u <= 1.f + 1e-4f) return true;
    }
    return false;
}
// a face of the house within `far` ahead of a point, along the way it faces, other than the two named: any face close by,
// or further off one of the two materials whose plane is parallel — the far side of the solid one of the pair belongs to,
// which hides its near side as surely as a lid does
static bool hitAhead(const Grid& g, V3 o, V3 f, float far, int s1, int s2, V3 n = V3{0,0,0}, int m1 = -1, int m2 = -1){
    auto it = g.cells.find(cellOf(o)); if (it == g.cells.end()) return false;
    for (int t : it->second){
        if (t == s1 || t == s2) continue; const Tri& T = g.tris[t]; if (T.d < 0.5f) continue;
        V3 e1 = T.b - T.a, e2 = T.c - T.a, pv = cross(f, e2); float det = dot(e1, pv); if (std::fabs(det) < 1e-9f) continue;
        V3 tv = o - T.a; float u = dot(tv, pv)/det; if (u < -1e-5f || u > 1.f + 1e-5f) continue;
        V3 qv = cross(tv, e1); float v = dot(f, qv)/det; if (v < -1e-5f || u + v > 1.f + 1e-5f) continue;
        float tt = dot(e2, qv)/det; if (tt <= 1e-6f) continue;
        if (tt <= far) return true;
        if (m1 >= 0 && (T.mat == m1 || T.mat == m2) && std::fabs(dot(T.n, n)) > 0.99f) return true;   // the solid's own far side
    }
    return false;
}
// is the point inside one of the rooms? (Outside every room — above a ceiling, within a wall's thickness — nobody sees a fight.)
static bool inARoom(V3 p){ for (int k = 1; k < W->nZones; k++){ const Zone& z = W->zones[k]; if (p.x >= z.mn.x && p.x <= z.mx.x && p.y >= z.mn.y && p.y <= z.mx.y && p.z >= z.mn.z && p.z <= z.mx.z) return true; } return false; }
// a fight can be seen from one side of its plane when a room lies that way, no wall or prop stands over the spot, and
// nothing of the house is close in front of it there (a plate's own face over its back). The faces' winding says nothing
// about which side that is — a box's faces are not wound consistently — so both sides are tried.
static bool seenFrom(const Grid& g, V3 w, V3 d, int s1, int s2, int m1, int m2){
    V3 q = w + d*0.02f;
    if (!inARoom(q)) return false;
    for (const Collider& c : W->cols) if (q.x > c.x0 - 0.03f && q.x < c.x1 + 0.03f && q.z > c.z0 - 0.03f && q.z < c.z1 + 0.03f) return false;   // under a wall or a prop, or inside it
    if (hitAhead(g, w + d*0.0012f, d, 0.06f, s1, s2)) return false;                     // anything close in front: a lid over it
    /* further off, the far side of either face's own solid — a face of one of the two materials, its plane parallel, that
       the ray from this point reaches — hides it as surely: a wall's foot is covered by the wall above it, a breast's top
       by the breast below it. (Checked over the whole mesh: the far side is metres away.) */
    V3 o = w + d*0.0012f;
    for (const Tri& T : g.tris){
        if (T.tag == s1 || T.tag == s2 || T.d < 0.5f || (T.mat != m1 && T.mat != m2)) continue;
        if (std::fabs(dot(T.n, d)) < 0.99f) continue;                                    // only a face parallel to the fighting plane is a far side of its solid
        V3 e1 = T.b - T.a, e2 = T.c - T.a, pv = cross(d, e2); float det = dot(e1, pv); if (std::fabs(det) < 1e-9f) continue;
        V3 tv = o - T.a; float u = dot(tv, pv)/det; if (u < -1e-5f || u > 1.f + 1e-5f) continue;
        V3 qv = cross(tv, e1); float v = dot(d, qv)/det; if (v < -1e-5f || u + v > 1.f + 1e-5f) continue;
        if (dot(e2, qv)/det > 1e-6f) return false;
    }
    return true;
}
static void coplanarFaces(const Grid& grid, const MeshBuilder& mb, bool all){
    std::vector<Tri> tris; tris.reserve(mb.v.size()/3);
    for (size_t i = 0; i + 2 < mb.v.size(); i += 3){
        const Vert& v0 = mb.v[i]; int mat = (int)v0.mt; if ((size_t)mat >= matCount()) continue;
        unsigned char mode = matDef(mat).mode; if (mode == MM_SKY || mode == MM_UNLIT) continue;   // the dome, the sprites and the backdrops
        V3 a{v0.px,v0.py,v0.pz}, b{mb.v[i+1].px,mb.v[i+1].py,mb.v[i+1].pz}, c{mb.v[i+2].px,mb.v[i+2].py,mb.v[i+2].pz};
        V3 n = cross(b - a, c - a); float l = len(n); if (l < 1e-7f) continue; n = n*(1.f/l);
        bool back = n.x < -1e-5f || (std::fabs(n.x) <= 1e-5f && (n.y < -1e-5f || (std::fabs(n.y) <= 1e-5f && n.z < 0.f)));
        if (back) n = -n;                                                                                       // one key per plane, whichever way its faces look
        float d = dot(n, a); V3 q = quant(n);
        if (std::fabs(q.x*n.x + q.y*n.y + q.z*q.z - 1.f) > 1e-3f) continue;        // not axis-aligned within the quantisation: a slope, where two faces are never flush by accident
        tris.push_back({a, b, c, n, std::round(d*1000.f)/1000.f, mat, (int)(i/3), back});
    }
    std::map<std::pair<std::pair<float,float>, std::pair<float,float>>, std::vector<int>> groups;   // (x,z-ish key) → triangles
    auto key = [&](const Tri& t){ return std::make_pair(std::make_pair(std::round(t.n.x*64.f), std::round(t.n.y*64.f)), std::make_pair(std::round(t.n.z*64.f), t.d)); };
    for (int i = 0; i < (int)tris.size(); i++) groups[key(tris[i])].push_back(i);
    int pairs = 0;
    for (auto& g : groups){
        auto& ids = g.second; if (ids.size() < 2) continue;
        V3 n = tris[ids[0]].n; V3 u, v; basis(n, u, v);
        struct P2 { V2 p[3]; Box box; P2() : p{{0,0},{0,0},{0,0}} {} };
        std::vector<P2> p2(ids.size());
        for (size_t k = 0; k < ids.size(); k++){
            const Tri& t = tris[ids[k]]; V3 ps[3] = {t.a, t.b, t.c};
            for (int j = 0; j < 3; j++){ p2[k].p[j] = V2{dot(ps[j], u), dot(ps[j], v)}; p2[k].box.add(ps[j]); }
            // counter-clockwise in the plane, so the clipper keeps the inside (the normal's sign was canonicalised above, the winding was not)
            V2 q0 = p2[k].p[0], q1 = p2[k].p[1], q2 = p2[k].p[2];
            if ((q1.x-q0.x)*(q2.y-q0.y) - (q1.y-q0.y)*(q2.x-q0.x) < 0.f) std::swap(p2[k].p[1], p2[k].p[2]);
        }
        for (size_t i = 0; i < ids.size(); i++) for (size_t j = i + 1; j < ids.size(); j++){
            const Tri& A = tris[ids[i]]; const Tri& B = tris[ids[j]];
            { int shared = 0; const V3 ap[3] = {A.a, A.b, A.c}, bp[3] = {B.a, B.b, B.c};   // two triangles of one quad share an edge
              for (int q = 0; q < 3; q++) for (int r = 0; r < 3; r++) if (len(ap[q] - bp[r]) < 1e-5f) shared++;
              if (shared >= 2) continue; }
            if (!all && A.mat == B.mat && std::fabs(A.n.x) < 0.99f && std::fabs(A.n.y) < 0.99f && std::fabs(A.n.z) < 0.99f) continue;
            /* the boxes must meet across the face. Along the normal they are flat: two faces flush to the micron have
               no extent to overlap by, so there only their offsets are compared. (A strict overlap test there threw out
               every exactly coplanar pair — the worst ones — and kept only pairs a tenth of a millimetre apart.) */
            const Box& x = p2[i].box; const Box& y = p2[j].box;
            const float ax[3] = {A.n.x, A.n.y, A.n.z}, xl[3] = {x.lo.x, x.lo.y, x.lo.z}, xh[3] = {x.hi.x, x.hi.y, x.hi.z}, yl[3] = {y.lo.x, y.lo.y, y.lo.z}, yh[3] = {y.hi.x, y.hi.y, y.hi.z};
            int k = std::fabs(ax[0]) > std::fabs(ax[1]) ? (std::fabs(ax[0]) > std::fabs(ax[2]) ? 0 : 2) : (std::fabs(ax[1]) > std::fabs(ax[2]) ? 1 : 2);
            bool apart = std::fabs(xl[k] - yl[k]) > 1e-3f;
            for (int d = 0; d < 3 && !apart; d++) if (d != k && (xl[d] > yh[d] - 1e-4f || yl[d] > xh[d] - 1e-4f)) apart = true;
            if (apart) continue;
            V2 cc; float ov = overlapCentre(p2[i].p, p2[j].p, cc); if (ov < 0.0005f) continue;  // under 5 cm²: a shared edge
            if (!all && A.mat == B.mat) continue;                                    // one material on one plane draws the same pixels twice: nothing to see
            V3 w = u*cc.x + v*cc.y + n*A.d;                                          // the overlap's centre, in the world
            if (!seenFrom(grid, w, n, A.tag, B.tag, A.mat, B.mat) && !seenFrom(grid, w, V3{-n.x, -n.y, -n.z}, A.tag, B.tag, A.mat, B.mat)) continue;   // above a ceiling, inside a wall, under a lid: unseen
            pairs++;
            char b[320]; snprintf(b, sizeof b, "%s × %s  %.0f cm²  at (%.2f, %.2f, %.2f)  %s", matDef(A.mat).name.c_str(), matDef(B.mat).name.c_str(), ov*1e4f, w.x, w.y, w.z,
                A.mat == B.mat ? "(same material)" : "");
            finding(A.mat == B.mat ? "same-plane*" : "same-plane", b);
        }
    }
    printf("coplanar faces: %zu triangles in %zu planes, %d overlapping pairs\n", tris.size(), groups.size(), pairs);
}

// ---------------------------------------------------------------- props
// the floor under the visitor's feet. A lattice of points ten centimetres apart is flooded from the spawn over the colliders and the
// ground's height (a step of more than twenty centimetres stops it), and every point the flood reaches must have a horizontal face
// within a metre of the height the world says the visitor stands at there: a gap is a hole in the ground, the sky showing through.
static void floorGaps(const Grid& g){
    const float step = 0.1f;
    float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (int k = 0; k < W->nZones; k++){ const Zone& z = W->zones[k]; x0 = std::fmin(x0, z.mn.x); x1 = std::fmax(x1, z.mx.x); z0 = std::fmin(z0, z.mn.z); z1 = std::fmax(z1, z.mx.z); }
    int nx = std::max(1, (int)((x1 - x0)/step)), nz = std::max(1, (int)((z1 - z0)/step));
    auto X = [&](int i){ return x0 + step*((float)i + 0.5f); }; auto Z = [&](int j){ return z0 + step*((float)j + 0.5f); };
    std::vector<float> y((size_t)nx*nz); std::vector<signed char> state((size_t)nx*nz, 0);     // 0 untouched, 1 reached, 2 blocked
    size_t blocked = 0;
    for (int i = 0; i < nx; i++) for (int j = 0; j < nz; j++){
        V3 p{X(i), W->groundY ? W->groundY(X(i), Z(j)) : 0.f, Z(j)}; y[(size_t)i*nz + j] = p.y;
        for (const Collider& c : W->cols) if (p.x >= c.x0 && p.x <= c.x1 && p.z >= c.z0 && p.z <= c.z1){ state[(size_t)i*nz + j] = 2; blocked++; break; }
    }
    std::deque<int> q; int reached = 0;
    int si = (int)clampf((W->spawn.x - x0)/step, 0.f, (float)(nx - 1)), sj = (int)clampf((W->spawn.z - z0)/step, 0.f, (float)(nz - 1));
    state[(size_t)si*nz + sj] = 1; q.push_back(si*nz + sj);
    while (!q.empty()){
        int c = q.front(); q.pop_front(); reached++; int i = c/nz, j = c%nz;
        for (int d = 0; d < 4; d++){
            int a = i + (d == 0) - (d == 1), b = j + (d == 2) - (d == 3); if (a < 0 || a >= nx || b < 0 || b >= nz) continue;
            size_t n = (size_t)a*nz + b; if (state[n] != 0 || std::fabs(y[n] - y[(size_t)c]) > 0.2f) continue;
            state[n] = 1; q.push_back((int)n);
        }
    }
    int holes = 0; std::map<int, std::map<int, std::map<int, int>>> tiles; std::map<int, int> perZone, reachedIn; std::map<int, std::string> keys;
    for (int k = 0; k < W->nZones; k++) keys[k] = W->zones[k].key;
    for (int i = 0; i < nx; i++) for (int j = 0; j < nz; j++){
        size_t c = (size_t)i*nz + j; if (state[c] != 1) continue;
        float x = X(i), zz = Z(j), yy = y[c]; bool solid = false;
        auto it = g.cells.find(cellOf(V3{x, yy, zz}));
        if (it != g.cells.end()) for (int ti : it->second){
            const Tri& t = g.tris[ti]; if (std::fabs(t.n.y) < 0.3f) continue;         // a horizontal face only (the winding is not the facing)
            float det = (t.b.x - t.a.x)*(t.c.z - t.a.z) - (t.c.x - t.a.x)*(t.b.z - t.a.z); if (std::fabs(det) < 1e-9f) continue;
            float u = ((x - t.a.x)*(t.c.z - t.a.z) - (t.c.x - t.a.x)*(zz - t.a.z))/det, v = ((t.b.x - t.a.x)*(zz - t.a.z) - (x - t.a.x)*(t.b.z - t.a.z))/det;
            if (u < -1e-4f || v < -1e-4f || u + v > 1.f + 1e-4f) continue;
            float h = t.a.y + u*(t.b.y - t.a.y) + v*(t.c.y - t.a.y);
            if (h >= yy - 0.7f && h <= yy + 0.3f){ solid = true; break; }           // the band only rules out what stands far above or lies far below: a ceiling, a cellar
        }
        int k = 0; for (int kk = 1; kk < W->nZones; kk++){ const Zone& z = W->zones[kk]; if (x >= z.mn.x && x <= z.mx.x && zz >= z.mn.z && zz <= z.mx.z){ k = kk; break; } }
        reachedIn[k]++;
        if (solid) continue;
        holes++; perZone[k]++; tiles[k][(int)std::floor(x) + 64][((int)std::floor(zz) + 64)]++;
    }
    std::string where; for (auto& kz : reachedIn) where += (where.empty() ? "" : ", ") + std::string(keys[kz.first]) + " " + std::to_string(kz.second);
    printf("  %d standable points reached from the spawn (%s), %zu inside colliders\n", reached, where.c_str(), blocked);
    for (auto& kz : perZone){
        std::string where;
        for (auto& tx : tiles[kz.first]) for (auto& tz : tx.second) if (where.size() < 400) where += " (" + std::to_string(tx.first - 64) + ", " + std::to_string(tz.first - 64) + "):" + std::to_string(tz.second);
        finding("floor gap", keys[kz.first] + ": " + std::to_string(kz.second) + " standable points with no floor under them, by metre square:" + where);
    }
    if (!holes) printf("  ok  every point a visitor can stand on has a floor under it\n");
}
static float xzOverlap(const Box& a, const Box& b){ return std::max(0.f, std::min(a.hi.x,b.hi.x) - std::max(a.lo.x,b.lo.x)) * std::max(0.f, std::min(a.hi.z,b.hi.z) - std::max(a.lo.z,b.lo.z)); }
static void props(const std::vector<Box>& boxes, const std::vector<std::string>& names, const std::vector<Obb>& obbs){
    const size_t n = boxes.size();
    // intersecting each other: turned boxes on the floor, plain boxes in height
    int pairs = 0;
    for (size_t i = 0; i < n; i++) for (size_t j = i + 1; j < n; j++){
        const Box& a = boxes[i]; const Box& b = boxes[j];
        float px = std::min(a.hi.x,b.hi.x) - std::max(a.lo.x,b.lo.x), py = std::min(a.hi.y,b.hi.y) - std::max(a.lo.y,b.lo.y), pz = std::min(a.hi.z,b.hi.z) - std::max(a.lo.z,b.lo.z);
        if (px <= 0.02f || py <= 0.02f || pz <= 0.02f) continue;
        float flat = (obbs[i].ok && obbs[j].ok) ? obbOverlap(obbs[i], obbs[j]) : std::min(px, pz);   // cm of overlap on the floor, -1 when the turned boxes clear each other
        if (flat > 0.02f && flat*py*std::min(px, pz) > 2e-5f){
            pairs++; char s[320]; snprintf(s, sizeof s, "%s × %s  by %.0f cm on the floor × %.0f cm in height  at (%.2f, %.2f, %.2f)", names[i].c_str(), names[j].c_str(), flat*100, py*100, (a.c().x+b.c().x)*0.5f, (a.c().y+b.c().y)*0.5f, (a.c().z+b.c().z)*0.5f);
            finding("prop-in-prop", s);
        }
    }
    // against the world's own colliders (walls, built structures, and the boxes a world writes beside its props);
    // only a prop that gets a collider of its own is checked (a tabletop item is placed by hand, above the floor)
    int hit = 0;
    for (size_t i = 0; i < n; i++){
        const Box& b = boxes[i]; V3 sz = b.size(); if (!W->props[i].collide || sz.x > 3.f || sz.z > 3.f) continue;
        float best = 0.f; int bj = -1;
        for (size_t j = 0; j < W->cols.size(); j++){
            const Collider& c = W->cols[j]; Box cb; cb.lo = V3{c.x0, -1.f, c.z0}; cb.hi = V3{c.x1, 9.f, c.z1};
            float o = xzOverlap(b, cb); if (o > best){ best = o; bj = (int)j; }
        }
        float area = sz.x*sz.z;
        if (best > 1e-4f && best < area*0.5f){          // a turned prop's box is always larger than the box written for it; under half is a mismatch
            const Collider& c = W->cols[bj];
            // a collider that mostly lies inside the prop is its own box, written too small; one that cuts across it is a wall or another object's
            float cArea = (c.x1 - c.x0)*(c.z1 - c.z0); bool own = best > cArea*0.7f;
            hit++; char s[320]; snprintf(s, sizeof s, "%s at (%.2f, %.2f, %.2f): %s collider (%.2f, %.2f)–(%.2f, %.2f) covers %.0f%% of it", names[i].c_str(), b.c().x, b.c().y, b.c().z,
                own ? "its own" : "crosses a", c.x0, c.z0, c.x1, c.z1, best/area*100.f);
            finding(own ? "collider-small" : "prop-in-wall", s);
        }
    }
    // floating or sunk: the floor under it, or the prop under it
    int fl = 0;
    for (size_t i = 0; i < n; i++){
        const Box& b = boxes[i]; V3 c = b.c(); if (!W->props[i].collide) continue;   // a tabletop item rests on whatever the world built under it
        bool rests = false;
        for (size_t j = 0; j < n && !rests; j++){ if (j == i) continue; if (xzOverlap(b, boxes[j]) > 0.01f && std::fabs(boxes[j].hi.y - b.lo.y) < 0.02f) rests = true; }
        if (rests) continue;
        const float ground = W->groundY ? W->groundY(c.x, c.z) : 0.f;
        float dy = b.lo.y - ground;
        if (std::fabs(dy) > 0.03f && std::fabs(dy) < 2.f){ fl++; char s[320]; snprintf(s, sizeof s, "%s at (%.2f, %.2f, %.2f) %s the floor by %.1f cm", names[i].c_str(), c.x, c.y, c.z, dy > 0 ? "floats over" : "sinks into", std::fabs(dy)*100); finding("float/sink", s); }
    }
    printf("props: %zu, %d intersecting pairs, %d against colliders, %d off the floor\n", n, pairs, hit, fl);
}

// ---------------------------------------------------------------- seats
static void seats(const std::vector<Box>& boxes, const std::vector<std::string>& names){
    int bad = 0;
    for (const Seat& s : W->seats){
        if (s.id >= 0) continue;                                                     // a named seat: where the world sends the visitor (an instrument, a desk)
        int under = -1; float bd = 1e9f;
        for (size_t i = 0; i < boxes.size(); i++){
            const Box& b = boxes[i]; V3 sz = b.size(); if (!W->props[i].collide || sz.y > 1.4f || sz.y < 0.25f || sz.x > 2.6f || sz.z > 2.6f) continue;   // something to sit on
            float dx = std::max(std::max(b.lo.x - s.eye.x, s.eye.x - b.hi.x), 0.f), dz = std::max(std::max(b.lo.z - s.eye.z, s.eye.z - b.hi.z), 0.f), d = std::sqrt(dx*dx + dz*dz);
            if (d < bd){ bd = d; under = (int)i; }
        }
        char s2[320];
        if (under < 0 || bd > 0.6f) continue;                                        // a static seat: a log by the fire, a bench the world built itself
        // a seat's yaw is where the visitor looks (forward = sin, −cos); a model's front (+Z at yaw 0) turns to (−sin, cos): the two agree when they differ by 180°
        float yaw = W->props[under].yaw; float diff = std::remainder(s.yawDeg - (yaw + 180.f), 360.f);
        if (std::fabs(diff) > 30.f){ snprintf(s2, sizeof s2, "seat at (%.2f, %.2f, %.2f) looks %.0f° while the %s under it faces %.0f° (off by %.0f°)", s.eye.x, s.eye.y, s.eye.z, s.yawDeg, names[under].c_str(), yaw + 180.f, std::fabs(diff)); finding("seat-facing", s2); bad++; }
        // the eye should sit over the seat, not over its back or in front of it
        const Box& b = boxes[under]; V3 f = V3{-std::sin(yaw*0.0174533f), 0.f, std::cos(yaw*0.0174533f)};
        float along = (s.eye.x - b.c().x)*f.x + (s.eye.z - b.c().z)*f.z;
        if (along > 0.45f || along < -0.45f){ snprintf(s2, sizeof s2, "seat at (%.2f, %.2f, %.2f) sits %.0f cm %s the %s's centre", s.eye.x, s.eye.y, s.eye.z, std::fabs(along)*100, along > 0 ? "ahead of" : "behind", names[under].c_str()); finding("seat-offset", s2); bad++; }
    }
    printf("seats: %zu, %d to look at\n", W->seats.size(), bad);
}

// ---------------------------------------------------------------- the plan
static void plan(const std::vector<Box>& boxes, const std::vector<std::string>& names, const char* dir){
    for (int z = 0; z < W->nZones; z++){
        const Zone& zn = W->zones[z]; float x0 = zn.mn.x - 1.5f, x1 = zn.mx.x + 1.5f, z0 = zn.mn.z - 1.5f, z1 = zn.mx.z + 1.5f;
        float scale = 900.f/(x1 - x0); float Wd = (x1 - x0)*scale, Hd = (z1 - z0)*scale;
        std::string o = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 " + std::to_string((int)Wd) + " " + std::to_string((int)Hd) + "' font-family='Menlo, monospace' font-size='11'>\n";
        auto X = [&](float x){ return (x - x0)*scale; }; auto Z = [&](float zz){ return (zz - z0)*scale; };
        auto rect = [&](Box b, const char* fill, const char* stroke, const char* label){
            char s[512]; snprintf(s, sizeof s, "<rect x='%.1f' y='%.1f' width='%.1f' height='%.1f' fill='%s' stroke='%s' stroke-width='1'/>\n", X(b.lo.x), Z(b.lo.z), (b.hi.x-b.lo.x)*scale, (b.hi.z-b.lo.z)*scale, fill, stroke); o += s;
            if (label){ snprintf(s, sizeof s, "<text x='%.1f' y='%.1f' fill='#222' font-size='9'>%s</text>\n", X(b.lo.x) + 2, Z(b.lo.z) + 10, label); o += s; } };
        char s[512]; snprintf(s, sizeof s, "<rect width='100%%' height='100%%' fill='#fbf8f1'/>\n<text x='8' y='16' font-size='14' font-weight='bold' fill='#333'>%s (zone %d) — top down, north up; 1 m = %.0f px</text>\n", zn.label.c_str(), z, scale); o += s;
        for (int m = (int)(z0/2.f)*2; m <= (int)z1; m += 2){ snprintf(s, sizeof s, "<line x1='0' y1='%.1f' x2='100%%' y2='%.1f' stroke='#e8e2d4'/><text x='2' y='%.1f' fill='#999' font-size='9'>z %d</text>\n", Z((float)m), Z((float)m), Z((float)m) - 2, m); o += s; }
        for (int m = (int)(x0/2.f)*2; m <= (int)x1; m += 2){ snprintf(s, sizeof s, "<line x1='%.1f' y1='0' x2='%.1f' y2='100%%' stroke='#e8e2d4'/><text x='%.1f' y='30' fill='#999' font-size='9'>x %d</text>\n", X((float)m), X((float)m), X((float)m) + 2, m); o += s; }
        for (const Collider& c : W->cols){ if (c.x1 < x0 || c.x0 > x1 || c.z1 < z0 || c.z0 > z1) continue;   // only what lies on this sheet
            Box b; b.lo = V3{std::max(c.x0, x0), 0, std::max(c.z0, z0)}; b.hi = V3{std::min(c.x1, x1), 0, std::min(c.z1, z1)}; rect(b, "#cfcac0", "#9a9488", nullptr); }
        static const char* cols[] = {"#c0392b", "#2980b9", "#27ae60", "#8e44ad", "#d35400", "#16a085", "#b71c1c", "#1a237e"};
        for (size_t i = 0; i < boxes.size(); i++){
            const Box& b = boxes[i]; V3 c = b.c(); if (c.x < x0 || c.x > x1 || c.z < z0 || c.z > z1) continue;
            const Prop& p = W->props[i]; const char* col = cols[p.model % 8];
            snprintf(s, sizeof s, "<g transform='translate(%.1f,%.1f)'><rect x='%.1f' y='%.1f' width='%.1f' height='%.1f' fill='%s' fill-opacity='.55' stroke='%s'/><line x1='0' y1='0' x2='0' y2='%.1f' stroke='%s' stroke-width='2'/><text x='%.1f' y='%.1f' fill='#222' font-size='9' transform='rotate(0)'>%s</text></g>\n",
                X(c.x), Z(c.z), (b.lo.x - c.x)*scale, (b.lo.z - c.z)*scale, (b.hi.x-b.lo.x)*scale, (b.hi.z-b.lo.z)*scale, col, col, p.h*scale*0.5f, col, (b.hi.x-c.x)*scale + 3, 4.f, names[i].c_str());
            // the facing arrow: the model's front is +Z at yaw 0, turned by yaw about Y; on the plan (x right, z down) that is (sin, cos)
            o += s;
            snprintf(s, sizeof s, "<line x1='%.1f' y1='%.1f' x2='%.1f' y2='%.1f' stroke='%s' stroke-width='2' marker-end='url(#a)'/><circle cx='%.1f' cy='%.1f' r='2' fill='#fff'/>\n", X(c.x), Z(c.z), X(c.x - std::sin(p.yaw*0.0174533f)*p.h*0.7f), Z(c.z + std::cos(p.yaw*0.0174533f)*p.h*0.7f), col, X(c.x), Z(c.z)); o += s;
        }
        o += "<defs><marker id='a' markerWidth='6' markerHeight='6' refX='5' refY='3' orient='auto'><path d='M0,0 L6,3 L0,6 z' fill='#333'/></marker></defs>\n";
        o += "<text x='8' y='32' font-size='10' fill='#666'>grey: colliders · orange outlines: what E can reach · dotted: a seat, looking along the dash · arrows: a prop's front</text>\n";
        for (const Seat& st : W->seats){ if (st.eye.x < x0 || st.eye.x > x1 || st.eye.z < z0 || st.eye.z > z1) continue;
            float yaw = st.yawDeg*0.0174533f; snprintf(s, sizeof s, "<circle cx='%.1f' cy='%.1f' r='4' fill='#111'/><line x1='%.1f' y1='%.1f' x2='%.1f' y2='%.1f' stroke='#111' stroke-width='1' stroke-dasharray='3,2'/>\n", X(st.eye.x), Z(st.eye.z), X(st.eye.x), Z(st.eye.z), X(st.eye.x + std::sin(yaw)*1.2f), Z(st.eye.z - std::cos(yaw)*1.2f)); o += s; }
        for (const Interact& it : W->inters){ Box b; b.lo = V3{it.x0, 0, it.z0}; b.hi = V3{it.x1, 0, it.z1}; if (b.c().x < x0 || b.c().x > x1 || b.c().z < z0 || b.c().z > z1) continue; rect(b, "none", "#e67e22", nullptr); }
        if (z == 0 || (W->spawn.x > x0 && W->spawn.x < x1 && W->spawn.z > z0 && W->spawn.z < z1)){ snprintf(s, sizeof s, "<circle cx='%.1f' cy='%.1f' r='6' fill='#ffe0'/><text x='%.1f' y='%.1f' font-size='10'>spawn</text>\n", X(W->spawn.x), Z(W->spawn.z), X(W->spawn.x) + 8, Z(W->spawn.z) + 4); o += s; }
        o += "</svg>\n";
        std::string path = std::string(dir) + "/" + zn.key + ".svg"; FILE* f = fopen(path.c_str(), "w"); if (f){ fputs(o.c_str(), f); fclose(f); printf("plan: %s\n", path.c_str()); }
    }
}

int main(int argc, char** argv){
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2){ fprintf(stderr, "lint <world-dir> [--plan] [--all]\n"); return 2; }
    bool wantPlan = false, all = false;
    for (int i = 2; i < argc; i++){ if (!std::strcmp(argv[i], "--plan")) wantPlan = true; else if (!std::strcmp(argv[i], "--all")) all = true; }
    if (chdir(argv[1])){ fprintf(stderr, "lint: no such directory\n"); return 2; }
    setenv("DESSENDRE_CONTENT", "content", 1);
    W = &dessendreWorld();
    if (!W->init || !W->init("assets")){ fprintf(stderr, "lint: the world's init failed\n"); return 1; }
    matLoadAll("assets");
    MeshBuilder mb; if (W->dynReserve) W->dynReserve(); if (W->buildStatic) W->buildStatic(mb);
    printf("lint: %s — %zu vertices, %zu props, %zu colliders, %zu interactables, %zu seats\n", W->id, mb.v.size(), W->props.size(), W->cols.size(), W->inters.size(), W->seats.size());
    std::vector<GCpuModel> models(W->models.size());
    for (size_t i = 0; i < W->models.size(); i++) if (!gltfParse(std::string("assets/models/") + W->models[i].dir, W->models[i].dir, models[i])) models[i].ok = false;
    std::vector<Box> boxes; std::vector<std::string> names; std::vector<Obb> obbs;
    for (const Prop& p : W->props){
        Box b; Obb o; std::string name = W->models[std::max(0, p.model)].dir;
        if (p.model >= 0 && p.model < (int)W->models.size() && models[p.model].ok){
            const GCpuModel& m = models[p.model]; gltfBounds(m, p.pos, p.yaw, p.h, p.roll, p.node, b.lo, b.hi);
            // the turned footprint, as gltfPlace scales it
            V3 mn = m.bmin, mx = m.bmax; if (p.node >= 0 && p.node < (int)m.nodes.size() && m.nodes[p.node].has){ mn = m.nodes[p.node].bmin; mx = m.nodes[p.node].bmax; }
            bool rolled = p.roll != 0; float s = p.h / std::fmax(rolled ? mx.x - mn.x : mx.y - mn.y, 0.01f);
            o.ok = true; o.c = V2{p.pos.x, p.pos.z}; o.yaw = p.yaw*0.0174533f; o.half = V2{(rolled ? mx.y - mn.y : mx.x - mn.x)*s*0.5f, (mx.z - mn.z)*s*0.5f};
        } else b.add(p.pos);
        boxes.push_back(b); names.push_back(name); obbs.push_back(o);
    }
    Grid grid = buildGrid(mb);
    printf("\n-- coplanar faces (shimmer)\n"); coplanarFaces(grid, mb, all);
    printf("\n-- the floor\n"); floorGaps(grid);
    printf("\n-- props\n"); props(boxes, names, obbs);
    printf("\n-- seats\n"); seats(boxes, names);
    if (wantPlan){ printf("\n"); if (system("mkdir -p .build/lint") != 0) return 2; plan(boxes, names, ".build/lint"); }
    printf("\n%d finding%s\n", g_findings, g_findings == 1 ? "" : "s");
    return g_findings ? 1 : 0;
}

// gltf.h — glTF (gltf + bin + jpg) loading, CPU side: meshes and materials into plain arrays, and
// instance placement. The renderer uploads them (engine/gltf_gl.h); the light baker reads them natively.
#pragma once
#include "eng.h"
#include "json.h"
#include <algorithm>
#include <string>
#include <vector>

// stb_image is implemented once (engine/material.cpp)
extern "C" unsigned char* nx_stbi_load(const char* path, int* x, int* y, int* comp, int req);
extern "C" void nx_stbi_free(void* p);

// ---------------- accessor over the binary buffer ----------------
struct Acc { const uint8_t* d = nullptr; int compType = 5126, count = 0, ncomp = 0; size_t stride = 0; };
inline bool buildAcc(const J& accessors, const J& views, const std::string& bin, int idx, Acc& a){
    if (idx < 0) return false;
    const J& ac = accessors.at(idx);
    const J* cnt = ac.find("count"); const J* ty = ac.find("type"); const J* bv = ac.find("bufferView");
    if (!cnt || !ty || !bv) return false;
    const J& vw = views.at((size_t)bv->num);
    size_t off = (size_t)(vw.find("byteOffset") ? (*vw.find("byteOffset")).num : 0);
    if (off >= bin.size()) return false;
    a.d = (const uint8_t*)bin.data() + off;
    a.compType = (int)(ac.find("componentType") ? ac.find("componentType")->num : 5126);
    a.count = (int)cnt->num;
    std::string t = ty->s;
    a.ncomp = t == "SCALAR" ? 1 : t == "VEC2" ? 2 : t == "VEC3" ? 3 : 4;
    a.stride = (size_t)(vw.find("byteStride") ? (*vw.find("byteStride")).num : 0);
    if (!a.stride) a.stride = a.ncomp * (a.compType == 5126 ? 4 : a.compType == 5125 ? 4 : a.compType == 5123 ? 2 : 1);
    return a.count > 0;
}
inline size_t accElem(const Acc& a){ return a.compType == 5126 ? 4 : a.compType == 5125 ? 4 : a.compType == 5123 ? 2 : 1; }
inline float accGet(const Acc& a, int i, int c){
    const uint8_t* p = a.d + (size_t)i * a.stride + (size_t)c * accElem(a);
    if (a.compType == 5126) { float f; std::memcpy(&f, p, 4); return f; }
    if (a.compType == 5125) { uint32_t u; std::memcpy(&u, p, 4); return (float)u; }
    if (a.compType == 5123) { uint16_t u; std::memcpy(&u, p, 2); return (float)u; }
    if (a.compType == 5121) return (float)(*p) / 255.f;
    if (a.compType == 5122) { int16_t u; std::memcpy(&u, p, 2); return (float)u; }
    return (float)(*p);
}
inline uint32_t accIdx(const Acc& a, int i){
    const uint8_t* p = a.d + (size_t)i * a.stride;
    if (a.compType == 5125){ uint32_t u; std::memcpy(&u, p, 4); return u; }
    if (a.compType == 5123){ uint16_t u; std::memcpy(&u, p, 2); return u; }
    return *p;
}

// ---------------- the model on the CPU ----------------
struct GCpuPrim {
    std::vector<float> v;        // pos3 normal3 uv2 color4
    std::vector<uint32_t> idx;   // empty = not indexed
    int mat = -1, node = -1, anim = 0;      // anim: 1 = hour hand, 2 = minute hand
    M4 nm;                                   // node matrix; vertices stay in node space
};
struct GCpuMat {
    std::string baseFile, nmFile, armFile;  // relative to the model directory
    float baseFactor[4] = {1,1,1,1};
    bool blend = false, flame = false, glow = false;   // glow: glass around a flame; it emits, it does not reflect
    float emis[3] = {0,0,0};
};
struct GCpuNode { V3 bmin{0,0,0}, bmax{0,0,0}; bool has = false; };
struct GCpuModel {
    std::vector<GCpuPrim> prims;
    std::vector<GCpuMat> mats;
    std::vector<GCpuNode> nodes;
    V3 bmin{0,0,0}, bmax{0,0,0};
    bool ok = false;
    std::string dir;
};

inline M4 nodeMatrix(const J& n){
    if (auto m = n.find("matrix")){
        M4 r;
        for (int i = 0; i < 16; i++) r.m[i] = (float)m->at(i).num;
        return r;
    }
    V3 t{0,0,0}, s{1,1,1};
    float q[4] = {0,0,0,1};
    if (auto v = n.find("translation")) t = {(float)v->at(0).num, (float)v->at(1).num, (float)v->at(2).num};
    if (auto v = n.find("scale")) s = {(float)v->at(0).num, (float)v->at(1).num, (float)v->at(2).num};
    if (auto v = n.find("rotation")) { q[0]=(float)v->at(0).num; q[1]=(float)v->at(1).num; q[2]=(float)v->at(2).num; q[3]=(float)v->at(3).num; }
    float x=q[0], y=q[1], z=q[2], w=q[3];
    M4 R;
    R.m[0]=1-2*(y*y+z*z); R.m[4]=2*(x*y-z*w);   R.m[8]=2*(x*z+y*w);
    R.m[1]=2*(x*y+z*w);   R.m[5]=1-2*(x*x+z*z); R.m[9]=2*(y*z-x*w);
    R.m[2]=2*(x*z-y*w);   R.m[6]=2*(y*z+x*w);   R.m[10]=1-2*(x*x+y*y);
    return M4::mul(M4::translate(t), M4::mul(R, M4::scale(s)));
}

inline void gltfNode(const J& nodes, int ni, const M4& parent, const std::string& bin,
                     const J& accessors, const J& views, const J& meshes, GCpuModel& out, V3& bmin, V3& bmax, bool& first){
    const J& n = nodes.at(ni);
    M4 m = M4::mul(parent, nodeMatrix(n));
    GCpuNode& nb = out.nodes[ni];
    if (auto me = n.find("mesh")){
        const std::string name = n.find("name") ? n.find("name")->s : "";
        int anim = name.find("HourHand") != std::string::npos ? 1 : name.find("MinuteHand") != std::string::npos ? 2 : 0;
        const J& mesh = meshes.at((size_t)me->num);
        const J* prims = mesh.find("primitives");
        if (prims) for (auto& prim : prims->a){
            if (prim.find("mode") && (int)prim.find("mode")->num != 4) continue;
            const J* atj = prim.find("attributes"); if (!atj) continue;
            auto attr = [&](const char* k) -> int { if (const J* value = atj->find(k)) return (int)value->num; return -1; };
            Acc acP{}, acN{}, acU{}, acC{};
            if (!buildAcc(accessors, views, bin, attr("POSITION"), acP)) continue;
            bool okN = buildAcc(accessors, views, bin, attr("NORMAL"), acN);
            bool okU = buildAcc(accessors, views, bin, attr("TEXCOORD_0"), acU);
            bool okC = buildAcc(accessors, views, bin, attr("COLOR_0"), acC);
            float cs = okC ? (acC.compType == 5121 ? 1.f/255.f : acC.compType == 5123 ? 1.f/65535.f : 1.f) : 1.f;
            int cn = okC ? acC.ncomp : 0;
            GCpuPrim P; P.node = ni; P.anim = anim; P.nm = m;
            if (auto mi = prim.find("material")) P.mat = (int)mi->num;
            int vc = acP.count;
            P.v.resize((size_t)vc * 12);
            for (int i = 0; i < vc; i++){
                float px = accGet(acP,i,0), py = accGet(acP,i,1), pz = accGet(acP,i,2);
                float wx = m.m[0]*px + m.m[4]*py + m.m[8]*pz + m.m[12];
                float wy = m.m[1]*px + m.m[5]*py + m.m[9]*pz + m.m[13];
                float wz = m.m[2]*px + m.m[6]*py + m.m[10]*pz + m.m[14];
                float* f = &P.v[(size_t)i*12];
                f[0] = px; f[1] = py; f[2] = pz;
                f[3] = okN ? accGet(acN,i,0) : 0; f[4] = okN ? accGet(acN,i,1) : 1; f[5] = okN ? accGet(acN,i,2) : 0;
                f[6] = okU ? accGet(acU,i,0) : 0.f; f[7] = okU ? accGet(acU,i,1) : 0.f;
                f[8] = cn > 0 ? accGet(acC,i,0)*cs : 1.f; f[9] = cn > 1 ? accGet(acC,i,1)*cs : 1.f;
                f[10] = cn > 2 ? accGet(acC,i,2)*cs : 1.f; f[11] = cn > 3 ? accGet(acC,i,3)*cs : 1.f;
                if (first){ bmin = bmax = {wx, wy, wz}; first = false; }
                else {
                    bmin.x = std::fmin(bmin.x, wx); bmin.y = std::fmin(bmin.y, wy); bmin.z = std::fmin(bmin.z, wz);
                    bmax.x = std::fmax(bmax.x, wx); bmax.y = std::fmax(bmax.y, wy); bmax.z = std::fmax(bmax.z, wz);
                }
                if (nb.has){
                    nb.bmin.x = std::fmin(nb.bmin.x, wx); nb.bmin.y = std::fmin(nb.bmin.y, wy); nb.bmin.z = std::fmin(nb.bmin.z, wz);
                    nb.bmax.x = std::fmax(nb.bmax.x, wx); nb.bmax.y = std::fmax(nb.bmax.y, wy); nb.bmax.z = std::fmax(nb.bmax.z, wz);
                } else { nb.bmin = nb.bmax = {wx, wy, wz}; nb.has = true; }
            }
            Acc ai;
            bool indexed = buildAcc(accessors, views, bin, prim.find("indices") ? (int)prim.find("indices")->num : -1, ai);
            if (indexed){ P.idx.resize((size_t)ai.count); for (int i = 0; i < ai.count; i++) P.idx[(size_t)i] = accIdx(ai, i); }
            out.prims.push_back(std::move(P));
        }
    }
    if (auto ch = n.find("children"))
        for (auto& c : ch->a) gltfNode(nodes, (int)c.num, m, bin, accessors, views, meshes, out, bmin, bmax, first);
}

// reads <dir>/<name>_1k.gltf (+ .bin and the material texture paths)
inline bool gltfParse(const std::string& dir, const std::string& name, GCpuModel& out){
    std::string gp = dir + "/" + name + "_1k.gltf";
    std::string src = readFileStr(gp);
    if (src.empty()){ printf("gltf missing %s\n", gp.c_str()); return false; }
    JParser jp(src);
    J root = jp.val();
    const J* buf = root.find("buffers"); if (!buf || !buf->size()) return false;
    std::string buri = buf->at(0).find("uri") ? buf->at(0).find("uri")->s : "";
    std::string bin = readFileStr(dir + "/" + buri);
    if (bin.empty()){ printf("bin missing %s\n", buri.c_str()); return false; }
    const J *accessors = root.find("accessors"), *views = root.find("bufferViews"),
            *meshes = root.find("meshes"), *nodes = root.find("nodes"),
            *mats = root.find("materials"), *texs = root.find("textures"), *imgs = root.find("images");
    if (!accessors || !views || !meshes || !nodes) return false;
    out = GCpuModel{}; out.dir = dir;
    if (mats) for (auto& mj : mats->a){
        GCpuMat gm;
        std::string mname = mj.find("name") ? mj.find("name")->s : "";
        gm.flame = mname.find("flame") != std::string::npos;
        gm.glow = mname.find("glass") != std::string::npos && (mname.find("lantern") != std::string::npos || mname.find("lamp") != std::string::npos);
        if (auto am = mj.find("alphaMode")) gm.blend = am->s == "BLEND" || am->s == "MASK";
        if (auto ef = mj.find("emissiveFactor"))
            for (int i = 0; i < 3 && i < (int)ef->size(); i++) gm.emis[i] = (float)ef->at(i).num;
        auto fileOf = [&](const J* tj) -> std::string {
            if (!tj) return "";
            const J* ti = tj->find("index"); if (!ti) return "";
            const J* srcj = texs ? texs->at((size_t)ti->num).find("source") : nullptr; if (!srcj) return "";
            const J* im = imgs ? imgs->at((size_t)srcj->num).find("uri") : nullptr; if (!im) return "";
            return im->s;
        };
        if (auto pbr = mj.find("pbrMetallicRoughness")){
            if (auto bf = pbr->find("baseColorFactor"))
                for (int i = 0; i < 4 && i < (int)bf->size(); i++) gm.baseFactor[i] = (float)bf->at(i).num;
            gm.baseFile = fileOf(pbr->find("baseColorTexture"));
            gm.armFile = fileOf(pbr->find("metallicRoughnessTexture"));
        }
        gm.nmFile = fileOf(mj.find("normalTexture"));
        if (gm.baseFile.empty()) gm.baseFile = fileOf(mj.find("emissiveTexture"));
        if (gm.blend && !gm.flame && gm.baseFactor[3] > 0.99f) gm.baseFactor[3] = 0.35f;  // transmission glass: give it an alpha
        out.mats.push_back(gm);
    }
    if (out.mats.empty()) out.mats.push_back(GCpuMat{});
    const J* scenesArr = root.find("scenes");
    int sceneIdx = root.find("scene") ? (int)root.find("scene")->num : 0;
    if (!scenesArr || sceneIdx < 0 || sceneIdx >= (int)scenesArr->size()) return false;
    const J* sn = scenesArr->at((size_t)sceneIdx).find("nodes"); if (!sn) return false;
    out.nodes.assign(nodes->size(), GCpuNode{});
    V3 bmin{0,0,0}, bmax{0,0,0}; bool first = true;
    for (auto& ni : sn->a) gltfNode(*nodes, (int)ni.num, M4(), bin, *accessors, *views, *meshes, out, bmin, bmax, first);
    out.bmin = bmin; out.bmax = bmax; out.ok = !out.prims.empty();
    // a primitive whose material index is out of range would mis-bind: drop it
    out.prims.erase(std::remove_if(out.prims.begin(), out.prims.end(), [&](const GCpuPrim& p){ return p.mat >= (int)out.mats.size(); }), out.prims.end());
    return out.ok;
}

// a placed model: which model, where, how tall (the bbox bottom-centre lands on pos), yaw, optional roll and node
struct GInstance { int model = 0; V3 pos; float yaw = 0.f, h = 1.f; int roll = 0, node = -1; V3 dye{1.f, 1.f, 1.f}; bool castShadow = true; };
// instance placement: bbox bottom-centre lands on pos, scaled so the instance is `h` tall, yaw about Y.
// roll = 90 lays the model on its side (a row of books becomes a stack); node >= 0 instances one node only.
inline M4 gltfPlace(const GCpuModel& m, V3 pos, float yawDeg, float h, int roll = 0, int node = -1){
    V3 mn = m.bmin, mx = m.bmax;
    if (node >= 0 && node < (int)m.nodes.size() && m.nodes[node].has){ mn = m.nodes[node].bmin; mx = m.nodes[node].bmax; }
    bool rolled = roll != 0;
    float ext = std::fmax(rolled ? mx.x - mn.x : mx.y - mn.y, 0.01f);
    float s = h / ext;
    M4 C = rolled ? M4::translate({-mn.x, (mn.y + mx.y)*0.5f, -(mn.z + mx.z)*0.5f})
                  : M4::translate({-(mn.x + mx.x)*0.5f, -mn.y, -(mn.z + mx.z)*0.5f});
    M4 R2 = rolled ? M4::rotZ(1.5707963f) : M4();
    return M4::mul(M4::translate(pos), M4::mul(M4::rotY(yawDeg * 0.0174533f), M4::mul(R2, M4::mul(M4::scale({s,s,s}), C))));
}
// the instance's bounds in world space after placement: of the node when one is instanced, of the whole model otherwise
inline void gltfBounds(const GCpuModel& m, V3 pos, float yawDeg, float h, int roll, int node, V3& lo, V3& hi){
    M4 M = gltfPlace(m, pos, yawDeg, h, roll, node);
    V3 mn = m.bmin, mx = m.bmax;
    if (node >= 0 && node < (int)m.nodes.size() && m.nodes[node].has){ mn = m.nodes[node].bmin; mx = m.nodes[node].bmax; }
    lo = V3{1e9f, 1e9f, 1e9f}; hi = V3{-1e9f, -1e9f, -1e9f};
    for (int k = 0; k < 8; k++){ V3 c{k & 1 ? mx.x : mn.x, k & 2 ? mx.y : mn.y, k & 4 ? mx.z : mn.z}; V3 w = M.point(c);
        lo = V3{std::fmin(lo.x, w.x), std::fmin(lo.y, w.y), std::fmin(lo.z, w.z)}; hi = V3{std::fmax(hi.x, w.x), std::fmax(hi.y, w.y), std::fmax(hi.z, w.z)}; }
}
// the instance's footprint in the xz plane after placement (for colliders): x0, z0, x1, z1
inline void gltfFootprint(const GCpuModel& m, V3 pos, float yawDeg, float h, int roll, int node, float out[4]){
    V3 lo, hi; gltfBounds(m, pos, yawDeg, h, roll, node, lo, hi);
    out[0] = lo.x; out[1] = lo.z; out[2] = hi.x; out[3] = hi.z;
}
// the average colour (linear) of a material's base texture, for the light baker
inline bool gltfAverageColor(const GCpuModel& m, int mat, float* rgb){
    if (mat < 0 || mat >= (int)m.mats.size() || m.mats[mat].baseFile.empty()) return false;
    int w, h, c; unsigned char* px = nx_stbi_load((m.dir + "/" + m.mats[mat].baseFile).c_str(), &w, &h, &c, 3);
    if (!px) return false;
    double r = 0, g = 0, b = 0; size_t n = (size_t)w*h, step = std::max<size_t>(1, n / 20000);
    size_t cnt = 0;
    for (size_t i = 0; i < n; i += step){ r += px[i*3]/255.0; g += px[i*3+1]/255.0; b += px[i*3+2]/255.0; cnt++; }
    nx_stbi_free(px);
    auto lin = [](double v){ return v <= 0.04045 ? v/12.92 : std::pow((v + 0.055)/1.055, 2.4); };
    rgb[0] = (float)(lin(r/cnt) * m.mats[mat].baseFactor[0]); rgb[1] = (float)(lin(g/cnt) * m.mats[mat].baseFactor[1]); rgb[2] = (float)(lin(b/cnt) * m.mats[mat].baseFactor[2]);
    return true;
}

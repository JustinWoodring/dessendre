// gltf_gl.h — uploads a parsed glTF model (engine/gltf.h) to the GPU.
#pragma once
#include "gltf.h"
#include "gl_util.h"
#include <map>

struct GPrim {
    GLuint vao = 0, vbo = 0, ibo = 0; int count = 0;
    int mat = -1, node = -1, anim = 0;
    M4 nm;
};
struct GMat { GLuint base = 0, nm = 0, arm = 0; GCpuMat cpu; };
struct GModel {
    std::vector<GPrim> prims;
    std::vector<GMat> mats;
    std::vector<GCpuNode> nodes;
    V3 bmin{0,0,0}, bmax{0,0,0};
    bool ok = false;
    bool hasOpaque = false, hasBlend = false;
    GCpuModel cpu;                  // placement metadata after upload, not vertex or index data
};

// loads <dir>/<name>_1k.gltf and uploads it; textures are cached by file within the model
inline bool gltfLoadGL(const std::string& dir, const std::string& name, GModel& out, bool aniso){
    if (!gltfParse(dir, name, out.cpu)) return false;
    const GCpuModel& c = out.cpu;
    std::map<std::string, GLuint> cache;
    auto tex = [&](const std::string& rel, bool srgb) -> GLuint {
        if (rel.empty()) return 0;
        if (!cache.count(rel)){
            int w, h, comp; unsigned char* px = nx_stbi_load((dir + "/" + rel).c_str(), &w, &h, &comp, 4);
            if (!px){ printf("tex fail %s\n", rel.c_str()); cache[rel] = 0; return 0; }
            CpuTex t; t.alloc(w, h, true); std::memcpy(t.px.data(), px, (size_t)w*h*4); nx_stbi_free(px);
            cache[rel] = texUpload(t, srgb, aniso);
        }
        return cache[rel];
    };
    for (auto& cm : c.mats){
        GMat gm; gm.cpu = cm;
        gm.base = tex(cm.baseFile, true); gm.nm = tex(cm.nmFile, false); gm.arm = tex(cm.armFile, false);
        out.mats.push_back(gm);
    }
    out.nodes = c.nodes; out.bmin = c.bmin; out.bmax = c.bmax;
    for (auto& cp : c.prims){
        GPrim P; P.mat = cp.mat; P.node = cp.node; P.anim = cp.anim; P.nm = cp.nm; P.count = cp.idx.empty() ? (int)cp.v.size() / 12 : (int)cp.idx.size();
        glGenVertexArrays(1, &P.vao); glGenBuffers(1, &P.vbo);
        if (!cp.idx.empty()) glGenBuffers(1, &P.ibo);
        glBindVertexArray(P.vao);
        glBindBuffer(GL_ARRAY_BUFFER, P.vbo);
        glBufferData(GL_ARRAY_BUFFER, cp.v.size()*sizeof(float), cp.v.data(), GL_STATIC_DRAW);
        GLsizei st = 12 * sizeof(float);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, st, (void*)32);
        if (!cp.idx.empty()){
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, P.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, cp.idx.size()*sizeof(uint32_t), cp.idx.data(), GL_STATIC_DRAW);
        }
        glBindVertexArray(0);
        out.prims.push_back(P);
        if (P.mat >= 0 && P.mat < (int)out.mats.size()){
            if (out.mats[P.mat].cpu.blend) out.hasBlend = true; else out.hasOpaque = true;
        }
    }
    out.cpu.prims.clear();
    out.cpu.prims.shrink_to_fit();
    out.ok = !out.prims.empty();
    return out.ok;
}
inline void gltfFree(GModel& m){
    for (auto& p : m.prims){ if (p.vbo) glDeleteBuffers(1, &p.vbo); if (p.ibo) glDeleteBuffers(1, &p.ibo); if (p.vao) glDeleteVertexArrays(1, &p.vao); }
    for (auto& mt : m.mats){ if (mt.base) glDeleteTextures(1, &mt.base); if (mt.nm) glDeleteTextures(1, &mt.nm); if (mt.arm) glDeleteTextures(1, &mt.arm); }
    m = GModel{};
}

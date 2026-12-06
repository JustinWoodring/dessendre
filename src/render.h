// render.h — the forward renderer: shadowed analytic lights over a baked irradiance volume,
// image-based reflections, SSAO, light shafts, bloom, one tonemap. No DOM, no emscripten: the host
// creates the WebGL2 context and calls init()/draw().
#pragma once
#include "scene.h"
#include "material.h"
#include "gltf_gl.h"
#include <functional>
#include <map>
#include <span>

struct Camera { V3 pos; V3 at; float fov = 1.05f; };
class Renderer {
public:
    // compiles the programs, creates the targets, loads the environment map (an equirectangular .hdr)
    bool init(const char* envHdrPath, int shadowSize = 2048);
    // the static mesh, batched by material
    void setStatic(const MeshBuilder& mb);
    void setDetails(std::span<const DetailGroup> groups);
    // furniture: borrowed pointers, uploaded by the host
    // Furniture is fixed between calls; update the renderer if the host changes placements.
    void setFurniture(const std::vector<GModel>* models, const std::vector<GInstance>* inst);
    void setProbes(const ProbeAtlas& atlas);
    void setLights(const Light* lights, int count);
    void setZones(const Zone* zones, int count);
    // a shadow map: its slot, the light's view-projection, and its depth bias (constant, and per unit of slope)
    struct Shadow { int slot = -1; M4 lvp; float biasC = 0.0015f, biasS = 0.005f; };
    // only the slots given are rendered and bound
    void setShadows(std::span<const Shadow> slots);
    struct ShadowStats { int layers = 0, reused = 0, draws = 0, elements = 0; };
    const ShadowStats& shadowStats() const { return m_shadowStats; }
    void setDebug(int mode);             // 0 none · 1 scene raw · 2 depth · 3 occlusion · 4 shafts · 5 bloom
    void resize(int w, int h);
    void warmTextures();                // uploads every registered material now, so the CPU copies can go
    // draws one frame. `furnitureVisible(instance) -> bool` lets the host cull; nullptr draws all.
    void draw(const Camera& cam, const MeshBuilder& dynamic, const DynRanges& ranges, float time, const Grade& g,
              const std::function<bool(int)>& furnitureVisible = nullptr);
    int width() const { return m_w; } int height() const { return m_h; }
    bool hdr() const { return m_hdr; }
    ~Renderer();
private:
    struct Bounds {
        V3 lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
        void add(V3 p);
    };
    struct Frustum {
        struct Plane { V3 n; float d; } planes[6];
        explicit Frustum(const M4& vp);
        bool intersects(const Bounds& box) const;
        bool intersects(V3 center, float radius) const;
    };
    struct Chunk { Bounds bounds; int end = 0; };
    struct Batch { int mat; MeshBuf buf; Bounds bounds; std::vector<Chunk> chunks; bool cast; };
    std::vector<Batch> m_static;
    struct DetailRange { int first = 0, count = 0; };
    struct DetailDraw { int mat, first, count; };
    struct Detail {
        Bounds bounds, shadowBounds;
        V3 center;
        float start2, end2;
        DetailRange nearDraws, farDraws, shadow;
    };
    MeshBuf m_detailBuffer{};
    std::vector<Detail> m_details;
    std::vector<DetailDraw> m_detailDraws;
    const std::vector<GModel>* m_models = nullptr;
    const std::vector<GInstance>* m_inst = nullptr;
    struct Placement { Bounds bounds; size_t matrixStart; };
    std::vector<Placement> m_placements;
    std::vector<M4> m_primMatrices;
    std::map<std::string, GLuint> m_texCache;          // by source path
    struct MaterialTextures { GLuint base = 0, nm = 0, arm = 0; };
    std::vector<MaterialTextures> m_materialTextures;
    GLuint m_env = 0, m_probeTex = 0, m_flatWhite = 0, m_flatNM = 0, m_flatARM = 0, m_flatGrey = 0, m_flatBlack = 0;
    ProbeAtlas m_probes;
    int m_nzones = 0;
    // programs
    GLuint pSurf = 0, pDepth = 0, pShaft = 0, pSsao = 0, pAoBlur = 0, pBright = 0, pBlur = 0, pPost = 0;
    // targets
    GLuint m_fbo = 0, m_texC = 0, m_texD = 0, m_fboHalf = 0, m_texV = 0, m_fboAo[2] = {0,0}, m_texAo[2] = {0,0}, m_fboBloom[2] = {0,0}, m_texBloom[2] = {0,0};
    GLuint pReflection = 0, m_fboReflection = 0, m_texReflection = 0, m_texReflector = 0;
    std::vector<Bounds> m_reflectors;
    GLuint m_shadowTex = 0, m_shadowFbo[4] = {}, m_vaoEmpty = 0, m_dynVao = 0, m_dynVbo = 0, m_dynIbo = 0;
    struct DynBucket { int mat, range, start, count; bool indexed; };
    std::vector<DynBucket> m_dynBuckets;
    std::vector<uint32_t> m_dynIndices;
    std::vector<uint32_t> m_dynIndexScratch;
    std::vector<uint16_t> m_dynMaterials;             // one id per triangle, retained while topology is stable
    DynRanges m_dynLayout{};
    struct DynSpan { int first = 0, end = 0, count = 0, offset = 0; };
    std::vector<DynSpan> m_dynSpans;
    std::vector<Chunk> m_dynShadowBounds;
    int m_w = 0, m_h = 0, m_shadowSize = 2048, m_dynCap = 0;
    bool m_hdr = false, m_aniso = false;
    bool m_checked = false;
    int m_debug = 0;
    Shadow m_shadows[4];
    struct PixelRect {
        int x0=0,y0=0,x1=0,y1=0;
        bool empty() const { return x1<=x0 || y1<=y0; }
        void include(PixelRect other);
    };
    PixelRect dynamicShadowRect(const M4& vp, const Frustum& frustum) const;
    struct ShadowCache {
        M4 lvp;
        GLuint fbo = 0, depth = 0;
        PixelRect dynamicRect;
        bool valid = false;
    } m_shadowCache[4];
    ShadowStats m_shadowStats;
    std::vector<const Light*> m_lightOrder;
    // Surface material uniforms persist across draws and start at zero when the program is linked.
    struct IntUniform {
        GLint location = -1, value = 0;
        void set(GLint next){ if (value != next){ glUniform1i(location,next); value = next; } }
    };
    struct FloatUniform {
        GLint location = -1;
        GLfloat value = 0.f;
        void set(GLfloat next){ if (value != next){ glUniform1f(location,next); value = next; } }
    };
    struct Vec3Uniform {
        GLint location = -1;
        V3 value{};
        void set(V3 next){
            if (value.x != next.x || value.y != next.y || value.z != next.z){
                glUniform3f(location,next.x,next.y,next.z);
                value = next;
            }
        }
    };
    struct {
        int vp, m, time, base, nm, arm, eye, shadow, shadowMask, lvp, biasC, biasS, lp, lc, ls, ln, ndyn,
            probes, probeTexel, nzones, za, zb, zc, zlo, zhi, env, moonDir, skyGain, fogIn, fogOut, fogInK,
            fogOutK, enc, specGain, probeGain, debug;
        IntUniform hasnm, hasarm, proj, mode, inlay, alphaTest, additive;
        FloatUniform wind, opacity, scale, emis, rough, metal, sheen, inlayRough;
        Vec3Uniform tint, emisColor, inlayColor;
    } U{};
    GLint uDetailFade = -1;
    struct { int strength, view; } UR{};
    struct { int scene, depth, mask, res, proj, planes, enc; } UTrace{};
    struct {
        IntUniform active;
        int grass, rock, grassNormal, rockNormal;
        Vec3Uniform grassTint, rockTint;
        int aurora;
    } UT{};
    int uploadLights(const Frustum& frustum);
    struct { int lvp, m; } UD{};
    struct { int d, res, l, lc, gain; } UShaft{};
    struct { int d, res, proj, radius; } UAo{};
    struct { int t, d, res, dir; } UAoBlur{};
    struct { int t, res, enc; } UBright{};
    struct { int t, res, dir; } UBlur{};
    struct { int c, d, b, v, ao, mask, reflection, reflections, res, time, exposure, bloom, kuwahara, grain, zn, zf, enc, aoStrength, shafts, debug; } UP{};
    GLuint texFor(const CpuTex& t, const std::string& key, bool srgb);
    void resizeReflections();
    GLuint flat(GLuint& slot, float r, float g, float b, float a = 1.f);
    void applyMaterial(int mat, bool alphaTest);
    void drawStatic(int pass, const Frustum& frustum, bool reflections = false); // 0 opaque, 1 glass, 2 sky
    void drawDetails(const Frustum& frustum, V3 eye);
    void drawDetailShadows(const Frustum& frustum);
    void drawFurniture(int pass, const Frustum& frustum, const std::function<bool(int)>& visible); // -1 shadow, 0 opaque, 1 blended
    void drawChunks(GLuint vao, const std::vector<Chunk>& chunks, const Frustum& frustum, bool shadow);
    void drawDynamic(int which);                                        // 0 casters, 1 cards, 2 blend, 3 smoke
    void uploadDynamic(const MeshBuilder& dyn, const DynRanges& r, bool shadowBounds);
};

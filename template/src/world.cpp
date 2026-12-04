// The Parlour is a small Dessendre showcase: one room, a reading shelf, and two framed exhibits.
// The prints use image materials; the room uses procedural mesh and materials.
// A new world starts from this file (tools/new_world.sh): keep the shape, change the place.
//
// Order of things here: the room's numbers · materials · the house itself (one mesh) · what moves · the
// content · the verbs · the World, handed to the runtime by dessendreWorld() at the end.
#include <dessendre/browser.h>
#include <dessendre/dessendre.h>
#include "coast.h"
#include "telephone.h"
#include <array>
#include <optional>
#include <utility>
#include <algorithm>

// ---------------------------------------------------------------- the room, in metres
static constexpr float X0 = -3.f, X1 = 3.f, Z0 = -2.5f, Z1 = 2.5f;   // the floor's extent
static constexpr float H = 3.2f, WT = 0.25f;                          // the ceiling's height, a wall's thickness
static constexpr float DOOR_X0 = 0.6f, DOOR_X1 = 1.6f, DOOR_H = 2.25f;   // in the north wall
static constexpr float door_casing_width = .085f;
static constexpr float WIN_X0 = -0.2f, WIN_X1 = 1.4f, WIN_Y0 = 0.9f, WIN_Y1 = 2.4f;   // in the south wall
static constexpr float VIEW_X0 = -2.43f, VIEW_X1 = -0.48f, VIEW_Y0 = 1.06f, VIEW_Y1 = 2.61f;
static const V3 FIRE{-3.08f, 0.24f, 0.f};                             // the hearth's fire, in the west wall
static const V3 TABLE{-1.15f, 0.f, .03f};                            // hearth-side table, away from the walking lane
static const V3 CANDLE = TABLE + V3{-.10f, .78f, 0.f};                // foot of the candlestick
static const V3 LAMP{-2.09f, .81f, -2.16f};                           // foot of the console lamp
static const V3 pendant_position{.16f, 0.f, -.22f};                   // central fixture, independent of furniture
static const V3 pendant_bulb = pendant_position + V3{0.f, 2.24f, 0.f};
static const V3 pendant_switch{1.91f, 1.27f, Z0 + .025f};             // beside the open door
static const V3 window_table{-1.64f, 0.f, -2.165f};
static const V3 telephone_position = window_table + V3{.43f, .81f, .035f};
static const V3 MOON = norm(V3{-.64f,.155f,-.73f});                    // low in the north-west, through the picture window
static float rnd01(uint32_t s){ return thr(s, 0x9e3779b9u); }        // a deterministic 0..1 from a seed: the same books every build
static int candle_light_index = -1;
static constexpr int candle_action_id = 1;
static constexpr char candle_storage_key[] = "candle-lit";
static constexpr char light_candle_label[] = "<b>E</b> &nbsp;·&nbsp; Light the candle";
static constexpr char snuff_candle_label[] = "<b>E</b> &nbsp;·&nbsp; Snuff the candle";
static int pendant_light_index = -1;
static bool pendant_is_on = true;
static constexpr float pendant_intensity = .89f;
static constexpr int pendant_action_id = 2;
static constexpr char pendant_on_label[] = "<b>E</b> &nbsp;·&nbsp; Switch off the ceiling light";
static constexpr char pendant_off_label[] = "<b>E</b> &nbsp;·&nbsp; Switch on the ceiling light";
static CoastMaterials coast_materials;

static constexpr char atelier_print[] = "art/atelier-foyer.jpg";
static constexpr char dessendre_print[] = "art/dessendre-mark.png";
enum class ExhibitId { atelier, dessendre };
enum class ParlourModel { mantel_clock, brass_vase };

// ---------------------------------------------------------------- materials: the registration order is the id
enum Mat : int { M_PLASTER, M_FLOOR, M_WOOD, M_STONE, M_SOOT, M_BRASS, M_WAX, M_WOOL, M_SPINE_0, M_SPINE_1, M_SPINE_2, M_SPINE_3, M_SPINE_4,
                 M_GLASS, M_FLAME, M_GLOW, M_SKY, M_CEILING, M_TRIM, M_UPHOLSTERY, M_SHADE,
                 M_ATELIER_PRINT, M_DESSENDRE_PRINT, M_THROW, M_CUP, M_BULB_LIT, M_BAKELITE };

// a texture of one's own: boards along u, six to the tile, each with its tone and grain, a seam between
static void texPlanks(float u, float v, float* o){
    float board = std::floor(v*6.f), f = v*6.f - board;
    float tone = 0.55f + 0.35f*thr((uint32_t)board, 11u), grain = tfbm(u*0.7f + thr((uint32_t)board, 3u)*7.f, v*11.f, 64, 3);
    float seam = tsmooth(0.015f, 0.05f, std::fmin(f, 1.f - f));
    float k = tone*(0.75f + 0.45f*grain)*(0.3f + 0.7f*seam);
    o[0] = 0.42f*k; o[1] = 0.28f*k; o[2] = 0.16f*k; o[3] = 1.f;
}
static float plasterHeight(float u, float v){ return paperHeight(u, v)*.055f; }
static float plankHeight(float u, float v){ float b = std::floor(v*6.f), f = v*6.f - b; return tsmooth(0.015f, 0.05f, std::fmin(f, 1.f - f))*0.8f + 0.2f*tfbm(u*0.7f, v*11.f, 64, 2); }

static void texOak(float u, float v, float* o){
    const float grain = tfbm(u, v*12.f, 18, 3);
    const float streak = std::sin(2.f*PI*(v*31.f + 1.3f*tfbm(u, v, 7, 3)));
    const float k = .76f + .32f*grain + .07f*streak;
    o[0] = .40f*k; o[1] = .26f*k; o[2] = .15f*k; o[3] = 1.f;
}
static void texRug(float u, float v, float* o){
    const float edge = std::min(std::min(u, 1.f-u), std::min(v, 1.f-v));
    const bool pinstripe = (edge > .024f && edge < .032f) || (edge > .093f && edge < .103f);
    const bool border = edge < .118f;
    const float du = std::abs(u*7.f - std::floor(u*7.f) - .5f);
    const float dv = std::abs(v*6.f - std::floor(v*6.f) - .5f);
    const bool diamond = std::abs(du + dv - .30f) < .024f;
    const V3 dye = pinstripe ? V3{.70f,.54f,.33f} : border ? V3{.22f,.35f,.35f}
                   : diamond ? V3{.46f,.52f,.47f} : V3{.61f,.63f,.55f};
    const float yarn = .83f + .22f*woolWeave(u, v);
    o[0] = dye.x*yarn; o[1] = dye.y*yarn; o[2] = dye.z*yarn; o[3] = 1.f;
}

static void registerMaterials(){
    if (matCount()) return;
    const V3 WHITE{1.f, 1.f, 1.f};
    auto push = [](MatDef d){ matRegister(d); };
    push(matDefSynth("sage plaster", SynthSet{texPaper, plasterHeight, nullptr, nullptr, 256, 256, true}, V3{0.51f, 0.63f, 0.66f}, 0.92f, 0.f, 0.35f, PR_WORLD, MM_SURF));
    push(matDefSynth("floor", SynthSet{texPlanks, plankHeight, nullptr, nullptr, 512, 512, true}, V3{1.16f, 1.10f, 1.06f}, 0.52f, 0.f, 0.5f, PR_XZ, MM_SURF));
    push(matDefSynth("oak", SynthSet{texOak, nullptr, nullptr, nullptr, 256, 256, true}, WHITE, 0.63f, 0.f, 0.9f, PR_WORLD, MM_SURF));
    push(matDefSynth("limestone", SynthSet{texMarbleWhite, nullptr, nullptr, nullptr, 256, 256, true}, V3{0.65f, 0.64f, 0.62f}, 0.61f, 0.f, 0.8f, PR_WORLD, MM_SURF));
    push(matDefSynth("soot",    SynthSet{texMarbleBlack, nullptr, nullptr, nullptr, 128, 128, true}, V3{0.06f, 0.05f, 0.05f}, 0.95f, 0.f, 1.5f, PR_WORLD, MM_SURF));   // the firebox, blackened: the flames read against it
    push(matDefSynth("brass",   SynthSet{texBrass, brassHeight, brassRough, nullptr, 256, 256, true}, WHITE, -1.f, 1.f, 3.f, PR_WORLD, MM_SURF));
    push(matDefSynth("wax",     SynthSet{texWax, nullptr, nullptr, nullptr, 128, 128, true}, WHITE, 0.45f, 0.f, 4.f, PR_WORLD, MM_SURF));
    push(matDefSynth("woven rug", SynthSet{texRug, nullptr, nullptr, nullptr, 512, 512, false}, WHITE, 0.97f, 0.f, 1.f, PR_UV, MM_SURF));
    // the book spines: one surface, five dyes — oxblood, navy, forest, umber, black
    const V3 SPINE[5] = {{0.30f, 0.06f, 0.07f}, {0.06f, 0.08f, 0.20f}, {0.05f, 0.14f, 0.09f}, {0.20f, 0.12f, 0.05f}, {0.07f, 0.07f, 0.08f}};
    for (int k = 0; k < 5; k++){ push(matDefSynth("spine", SynthSet{texLeather, nullptr, nullptr, nullptr, 64, 64, true}, SPINE[k], 0.7f, 0.f, 8.f, PR_WORLD, MM_SURF)); matSetTint(M_SPINE_0 + k, SPINE[k]); }
    push(matDefSynth("glass",   SynthSet{nullptr, nullptr, nullptr, nullptr, 4, 4, true}, V3{0.85f, 0.90f, 0.95f}, 0.04f, 0.f, 1.f, PR_UV, MM_GLASS, 0.f, true));
    push(matDefSynth("flame",   SynthSet{texFlame, nullptr, nullptr, nullptr, 128, 256, false}, WHITE, 1.f, 0.f, 1.f, PR_UV, MM_UNLIT, 1.25f, true));
    push(matDefSynth("glow",    SynthSet{texGlow, nullptr, nullptr, nullptr, 128, 128, false}, V3{1.f, 0.72f, 0.40f}, 1.f, 0.f, 1.f, PR_UV, MM_UNLIT, 0.16f, true));
    push(matDefSynth("sky",     SynthSet{nullptr, nullptr, nullptr, nullptr, 4, 4, true}, WHITE, 1.f, 0.f, 1.f, PR_UV, MM_SKY, 1.f));   // the engine's procedural night, by direction
    push(matDefSynth("ivory ceiling", SynthSet{texPaper, nullptr, nullptr, nullptr, 128, 128, true}, V3{.77f,.78f,.78f}, .94f, 0.f, .3f, PR_WORLD, MM_SURF));
    push(matDefSynth("painted joinery", SynthSet{texPaper, nullptr, nullptr, nullptr, 128, 128, true}, V3{.25f,.37f,.38f}, .59f, 0.f, .6f, PR_WORLD, MM_SURF));
    MatDef upholstery = matDefSynth("blue-green upholstery", SynthSet{texCanvas, nullptr, nullptr, nullptr, 256, 256, true}, V3{.28f,.55f,.61f}, .83f, 0.f, 2.f, PR_WORLD, MM_SURF);
    upholstery.sheen = .17f; push(upholstery);
    push(matDefSynth("lit linen", SynthSet{texCanvas, nullptr, nullptr, nullptr, 128, 128, true}, V3{1.f,.86f,.73f}, .84f, 0.f, 2.f, PR_WORLD, MM_EMISSIVE, .33f));
    push(matDefFiles("The Atelier print", atelier_print, nullptr, nullptr, WHITE, .9f, 0.f, 1.f,
                     PR_UV, MM_EMISSIVE, .32f));
    push(matDefFiles("Dessendre mark", dessendre_print, nullptr, nullptr, WHITE, .9f, 0.f, 1.f,
                     PR_UV, MM_EMISSIVE, .38f));
    // Keep the textile colour in albedo rather than a high-frequency bump map.
    push(matDefSynth("rust wool throw", SynthSet{texCanvas, nullptr, nullptr, nullptr, 256, 256, true},
                     V3{.67f,.29f,.18f}, .94f, 0.f, 1.3f, PR_WORLD, MM_SURF));
    push(matDefSynth("cream stoneware", SynthSet{texPaper, nullptr, nullptr, nullptr, 128, 128, true},
                     V3{.78f,.65f,.49f}, .46f, 0.f, 1.f, PR_WORLD, MM_SURF));
    push(matDefSynth("lit pendant bulb", SynthSet{texWhite, nullptr, nullptr, nullptr, 4, 4, false},
                     V3{1.f,.81f,.60f}, .48f, 0.f, 1.f, PR_UV, MM_EMISSIVE, 2.8f));
    push(matDefSynth("black-brown Bakelite", SynthSet{texWhite, nullptr, nullptr, nullptr, 4, 4, false},
                     V3{.17f,.105f,.075f}, .30f, 0.f, 1.f, PR_UV, MM_SURF));
    coast_materials = register_coast_materials();
    matDefMut(M_FLOOR).reflection = .07f;
    for (int m : {M_FLAME, M_GLOW}) matDefMut(m).additive = true;
}

// ---------------------------------------------------------------- the house, as one mesh
struct Hole { float a0, a1, y0, y1; };
// a wall along x between z0 and z1, from the floor to the ceiling, cut by rectangular holes (x0, x1, y0, y1)
static void wallX(MeshBuilder& mb, float x0, float x1, float z0, float z1, std::vector<Hole> holes, int mat){
    std::vector<float> cuts{x0, x1}; for (auto& h : holes){ cuts.push_back(h.a0); cuts.push_back(h.a1); }
    std::sort(cuts.begin(), cuts.end());
    for (size_t i = 0; i + 1 < cuts.size(); i++){
        float a = cuts[i], b = cuts[i+1]; if (b - a < 1e-4f) continue; float m = (a + b)*0.5f;
        std::vector<Hole> in; for (auto& h : holes) if (h.a0 <= m && h.a1 >= m) in.push_back(h);
        std::sort(in.begin(), in.end(), [](const Hole& p, const Hole& q){ return p.y0 < q.y0; });
        float y = 0.f; for (auto& h : in){ if (h.y0 > y + 1e-4f) mb.box({a, y, z0}, {b, h.y0, z1}, mat); y = std::max(y, h.y1); }
        if (H > y + 1e-4f) mb.box({a, y, z0}, {b, H, z1}, mat);
    }
}
// a wall along z between x0 and x1: the same wall built along x and turned a quarter. The turn maps z to -x, so the
// thickness is built from -x1 to -x0 to land where it is asked for (the hearth's slot is cut where the hearth stands)
static void wallZ(MeshBuilder& mb, float z0, float z1, float x0, float x1, std::vector<Hole> holes, int mat){
    MeshBuilder t; wallX(t, z0, z1, -x1, -x0, holes, mat);
    mb.add(t, M4::rotY(-1.5707963f));
}
// The joinery is built in local XY and turned to the wall, like a piece of furniture.
static void panelling(MeshBuilder& mb, V3 origin, float run, int panels, float yaw){
    MeshBuilder strip;
    strip.box({0,.12f,0}, {run,.91f,.022f}, M_TRIM);
    strip.box({0,.89f,.019f}, {run,.938f,.053f}, M_TRIM);
    strip.box({0,.934f,.025f}, {run,.950f,.060f}, M_TRIM);
    const float bay = run/panels;
    for (int i = 0; i < panels; i++){
        const float a = i*bay + .075f, b = (i+1)*bay - .075f;
        for (float x : {a, b-.023f}) strip.box({x,.21f,.019f}, {x+.023f,.83f,.040f}, M_TRIM);
        for (float y : {.21f,.807f}) strip.box({a+.023f,y,.019f}, {b-.023f,y+.023f,.040f}, M_TRIM);
    }
    mb.add(strip, M4::mul(M4::translate(origin), M4::rotY(yaw)));
}

struct WallPrint {
    V3 centre;
    V3 inward; // Unit normal pointing away from the wall.
    float half_width;
    float half_height;
    int material;
    ExhibitId exhibit;
    const char* prompt;
};

static void hang_print(MeshBuilder& mesh, World& world, const WallPrint& print) {
    const V3 right{print.inward.z, 0.f, -print.inward.x};
    const auto corners = [&](float depth, float rim) {
        const V3 centre = print.centre + print.inward * depth;
        const V3 half_width = right * (print.half_width + rim);
        const V3 half_height{0.f, print.half_height + rim, 0.f};
        return std::array{centre - half_width + half_height, centre + half_width + half_height,
                          centre + half_width - half_height, centre - half_width - half_height};
    };
    const auto surface = corners(.026f, 0.f);
    mesh.quad(surface[0], surface[1], surface[2], surface[3], print.inward, 0, 0, 1, 1,
              print.material);
    const auto rail = [&](float outer_depth, float outer_rim, float inner_depth, float inner_rim,
                          int material) {
        const auto outer = corners(outer_depth, outer_rim);
        const auto inner = corners(inner_depth, inner_rim);
        for (std::size_t side = 0; side < outer.size(); ++side) {
            const std::size_t next = (side + 1) % outer.size();
            const V3 normal = norm(cross(outer[next] - outer[side], inner[side] - outer[side]));
            mesh.quad(outer[side], outer[next], inner[next], inner[side], normal, 0, 0, 1, 1,
                      material);
        }
    };
    rail(0.f, .081f, .041f, .081f, M_WOOD);
    rail(.041f, .081f, .066f, .051f, M_WOOD);
    rail(.066f, .051f, .066f, .019f, M_WOOD);
    rail(.066f, .019f, .026f, 0.f, M_BRASS);

    const auto frame = corners(0.f, .081f);
    const V3 near_corner = frame[2] + print.inward * .15f;
    world.inters.push_back({std::min(frame[0].x, near_corner.x), near_corner.y,
                           std::min(frame[0].z, near_corner.z), std::max(frame[0].x, near_corner.x),
                           frame[0].y, std::max(frame[0].z, near_corner.z), AC_EXAMINE,
                           std::to_underlying(print.exhibit), print.prompt});
}

// Both pieces use turned profiles for curved furniture without importing a model.
static void coffeeTable(MeshBuilder& mb){
    static const V2 pedestal[] = {{0,0},{.23f,0},{.25f,.027f},{.24f,.067f},{.16f,.085f},{.105f,.13f},
        {.07f,.21f},{.061f,.48f},{.10f,.59f},{.16f,.63f},{.18f,.69f}};
    static const V2 top[] = {{0,.687f},{.453f,.687f},{.493f,.716f},{.50f,.738f},{.489f,.76f},{0,.76f}};
    mb.lathe(TABLE, pedestal, (int)std::size(pedestal), 24, M_WOOD);
    mb.lathe(TABLE, top, (int)std::size(top), 48, M_WOOD);
}

static void tableLamp(MeshBuilder& mb){
    static const V2 base[] = {{0,0},{.12f,0},{.128f,.019f},{.118f,.037f},{.057f,.052f},{.024f,.082f},
                           {.019f,.42f},{.043f,.44f},{0,.455f}};
    static const V2 shade[] = {{.236f,.405f},{.146f,.655f},{.138f,.655f},{.225f,.405f},{.236f,.405f}};
    mb.lathe(LAMP, base, (int)std::size(base), 24, M_BRASS);
    mb.lathe(LAMP, shade, (int)std::size(shade), 24, M_SHADE);
    mb.torus(LAMP + V3{0,.405f,0}, .231f, .006f, 24, 6, M_BRASS);
    mb.torus(LAMP + V3{0,.655f,0}, .142f, .005f, 24, 6, M_BRASS);
}

static void add_doorway(MeshBuilder& mesh, World& world) {
    constexpr float jamb_inset = .038f;
    constexpr float inside_edge = Z0 + .052f;
    constexpr float outside_edge = Z0 - WT - .026f;
    constexpr float head_bottom = DOOR_H - jamb_inset;
    constexpr float left_jamb = DOOR_X0 + jamb_inset;
    constexpr float right_jamb = DOOR_X1 - jamb_inset;
    constexpr int vertical_faces = 0b001111;

    // The solid lining overlaps the plaster reveal. Its exposed faces are inside
    // the opening, never on the wall's jamb or soffit planes.
    mesh.boxFaces({DOOR_X0 - door_casing_width, 0.f, outside_edge},
                  {left_jamb, head_bottom, inside_edge}, M_WOOD, vertical_faces);
    mesh.boxFaces({right_jamb, 0.f, outside_edge},
                  {DOOR_X1 + door_casing_width, head_bottom, inside_edge}, M_WOOD, vertical_faces);
    mesh.box({DOOR_X0 - door_casing_width, head_bottom, outside_edge},
             {DOOR_X1 + door_casing_width, DOOR_H + .082f, inside_edge}, M_WOOD);
    mesh.boxFaces({left_jamb, -.01f, outside_edge - .038f},
                  {right_jamb, .027f, inside_edge + .074f}, M_STONE, vertical_faces | 0b100000);

    // Hinge the leaf just inside the jamb. The knob, panel faces, and hinges all
    // stand off the slab, and its collider follows the open leaf.
    constexpr float leaf_left = left_jamb - .006f;
    constexpr float leaf_right = leaf_left + .048f;
    constexpr float leaf_hinge = inside_edge + .018f;
    constexpr float leaf_end = Z0 + .93f;
    mesh.box({leaf_left, .035f, leaf_hinge}, {leaf_right, head_bottom - .045f, leaf_end}, M_WOOD);
    for (const V2 panel : {V2{.22f, .96f}, V2{1.16f, 1.96f}}) {
        mesh.box({leaf_right - .008f, panel.x, leaf_hinge + .10f},
                 {leaf_right + .011f, panel.y, leaf_end - .11f}, M_TRIM);
    }
    for (float height : {.38f, 1.81f}) {
        mesh.cyl({left_jamb + .006f, height, inside_edge + .008f}, .016f, .086f, 8, M_BRASS);
    }
    mesh.sphere({leaf_right + .027f, 1.055f, leaf_end - .09f}, .034f, 8, 12, M_BRASS);
    world.cols.push_back({leaf_left, leaf_hinge, leaf_right + .037f, leaf_end});
}

static void add_table_setting(MeshBuilder& mesh) {
    const V3 cup = TABLE + V3{.20f, .763f, .145f};
    const std::array cup_profile{V2{0.f, 0.f}, V2{.045f, 0.f}, V2{.062f, .064f},
                                 V2{.058f, .071f}, V2{.053f, .065f}, V2{.039f, .01f},
                                 V2{0.f, .01f}};
    mesh.lathe(cup, cup_profile.data(), cup_profile.size(), 24, M_CUP);
    mesh.disc(cup + V3{0.f, .048f, 0.f}, .048f, 24, M_SPINE_3);
    MeshBuilder handle;
    handle.torus({}, .023f, .006f, 12, 6, M_CUP);
    mesh.add(handle, M4::mul(M4::translate(cup + V3{.070f, .038f, 0.f}), M4::rotX(PI*.5f)));

    MeshBuilder notebook;
    notebook.box({-.105f, 0.f, -.072f}, {.105f, .032f, .072f}, M_SPINE_1);
    notebook.boxFaces({-.095f, .006f, -.074f}, {.095f, .026f, .056f}, M_WAX, 1);
    mesh.add(notebook, M4::mul(M4::translate(TABLE + V3{-.21f, .764f, .23f}), M4::rotY(.22f)));
}

static void drape_throw(MeshBuilder& chair) {
    // Chair-local profile: from the cushion, over the arm, then down the outside.
    const std::array cross_section{V2{.19f, .522f}, V2{.27f, .636f}, V2{.323f, .689f},
                                   V2{.379f, .683f}, V2{.409f, .604f}, V2{.428f, .348f}};
    const std::array folds{0.f, .009f, -.003f, .012f, -.004f, .004f, 0.f};
    const auto point = [&](std::size_t fold, std::size_t row) {
        const V2 section = cross_section[row];
        const float along = -.229f + .072f * static_cast<float>(fold);
        return V3{along, section.y + folds[fold], -section.x - folds[fold] * .65f};
    };
    for (std::size_t row = 0; row + 1 < cross_section.size(); ++row) {
        for (std::size_t fold = 0; fold + 1 < folds.size(); ++fold) {
            const V3 a = point(fold, row), b = point(fold, row + 1);
            const V3 c = point(fold + 1, row + 1), d = point(fold + 1, row);
            chair.quad(a, d, c, b, norm(cross(d - a, b - a)), 0, 0, 1, 1, M_THROW);
        }
    }
}

static void window(MeshBuilder& mb, float x0, float x1, float y0, float y1, float z, float toward){
    const float mid = (x0+x1)*.5f, rail = (y0+y1)*.5f;
    auto sash = [&](float a, float b, float low, float high){
        mb.box({a,low,z-.032f}, {b,high,z+.032f}, M_WOOD);
    };
    for (float y : {y0,y1-.05f}) sash(x0,x1,y,y+.05f);
    for (float x : {x0,mid-.025f,x1-.05f}) sash(x,x+.05f,y0+.05f,y1-.05f);
    sash(x0+.05f,mid-.025f,rail-.022f,rail+.022f);
    sash(mid+.025f,x1-.05f,rail-.022f,rail+.022f);
    // One glazing plane, with the viewing normal toward the room.
    const float left = toward > 0 ? x0 : x1, right = toward > 0 ? x1 : x0;
    mb.quad({left,y1,z},{right,y1,z},{right,y0,z},{left,y0,z}, {0,0,toward}, 0,0,1,1,M_GLASS);
    const float nose = z + toward*(WT*.5f+.081f);
    // The sill caps the plaster reveal rather than sharing its top plane.
    mb.box({x0-.07f,y0-.046f,std::min(z-.043f,nose)}, {x1+.07f,y0+.012f,std::max(z+.043f,nose)}, M_WOOD);
}

static void dress_hearth(MeshBuilder& mesh) {
    for (float side : {-1.f, 1.f}) {
        const float z = side * .91f;
        mesh.box({X0 + .01f, .034f, z - .146f}, {X0 + .187f, .13f, z + .146f}, M_STONE);
        mesh.box({X0 + .02f, .13f, z - .105f}, {X0 + .127f, 1.32f, z + .105f}, M_STONE);
        mesh.box({X0 + .01f, 1.32f, z - .14f}, {X0 + .176f, 1.41f, z + .14f}, M_STONE);
        for (float offset : {-.062f, 0.f, .062f}) {
            mesh.cyl({X0 + .126f, .143f, z + offset}, .025f, 1.163f, 9, M_STONE);
        }
        // The pair of brass andirons sits in front of the logs.
        const V3 andiron{X0 + .122f, .032f, side * .43f};
        mesh.cyl(andiron, .060f, .025f, 12, M_BRASS);
        mesh.cyl(andiron + V3{0.f, .024f, 0.f}, .025f, .228f, 12, M_BRASS);
        mesh.sphere(andiron + V3{0.f, .252f, 0.f}, .043f, 8, 12, M_BRASS);
    }
    mesh.box({X0 + .026f, 1.221f, -.69f}, {X0 + .064f, 1.356f, .69f}, M_STONE);
}

static void mount_pendant_switch(MeshBuilder& mesh, World& world) {
    mesh.box(pendant_switch + V3{-.064f, -.092f, -.025f},
             pendant_switch + V3{ .064f,  .092f,  .014f}, M_BRASS);
    mesh.box(pendant_switch + V3{-.052f, -.080f, .012f},
             pendant_switch + V3{ .052f,  .080f, .030f}, M_CUP);
    world.inters.push_back({pendant_switch.x - .116f, pendant_switch.y - .13f, Z0,
                            pendant_switch.x + .116f, pendant_switch.y + .13f, Z0 + .19f,
                            AC_CUSTOM, pendant_action_id, pendant_on_label});
}

static void build_pendant(MeshBuilder& mesh) {
    const auto at = [](float y) { return pendant_position + V3{0.f, y, 0.f}; };
    mesh.cyl(at(H - .054f), .085f, .054f, 20, M_BRASS);
    mesh.cyl(at(2.48f), .012f, H - 2.48f, 10, M_BRASS);
    const std::array shade{V2{.30f, 0.f}, V2{.283f, .018f}, V2{.212f, .067f}, V2{.124f, .157f},
                           V2{.064f, .259f}, V2{.044f, .273f}, V2{.037f, .264f}, V2{.062f, .248f},
                           V2{.12f, .149f}, V2{.28f, .008f}, V2{.30f, 0.f}};
    mesh.lathe(at(2.22f), shade.data(), shade.size(), 36, M_BRASS);
}

static void buildHouse(MeshBuilder& mb){
    World& w = dessendreWorld();
    // the floor and the ceiling, the ground the window looks over
    mb.box({X0 - WT, -0.3f, Z0 - WT}, {X1 + WT, 0.f, Z1 + WT}, M_FLOOR);
    mb.box({X0 - WT, H, Z0 - WT}, {X1 + WT, H + 0.2f, Z1 + WT}, M_CEILING);
    mb.rect(2, -.02f, -60.f, 60.f, -2.76f, 60.f, 1.f, M_STONE);
    mb.sphere({0.f, 0.f, 0.f}, 200.f, 24, 36, M_SKY);
    build_coast(mb, coast_materials);
    // The north wall has the entry and the picture window; the south has a smaller sash.
    wallX(mb, X0 - WT, X1 + WT, Z0 - WT, Z0, {{DOOR_X0,DOOR_X1,0.f,DOOR_H},
          {VIEW_X0,VIEW_X1,VIEW_Y0,VIEW_Y1}}, M_PLASTER);
    wallX(mb, X0 - WT, X1 + WT, Z1, Z1 + WT, {{WIN_X0, WIN_X1, WIN_Y0, WIN_Y1}}, M_PLASTER);
    wallZ(mb, Z0, Z1, X1, X1 + WT, {}, M_PLASTER);
    wallZ(mb, Z0, Z1, X0 - WT, X0, {{-1.1f, 1.1f, 0.f, 1.42f}}, M_PLASTER);
    // skirting boards
    mb.box({X0, 0.f, Z0}, {DOOR_X0 - door_casing_width, .14f, Z0 + .02f}, M_WOOD);
    mb.box({DOOR_X1 + door_casing_width, 0.f, Z0}, {X1, .14f, Z0 + .02f}, M_WOOD);
    mb.box({X0, 0.f, Z1 - .02f}, {X1, .14f, Z1}, M_WOOD);
    mb.box({X0, 0.f, Z0}, {X0 + 0.02f, 0.14f, Z1}, M_WOOD); mb.box({X1 - 0.02f, 0.f, Z0}, {X1, 0.14f, Z1}, M_WOOD);
    panelling(mb, {X0+.025f,0,Z0+.003f}, DOOR_X0-X0-.073f, 3, 0.f);
    panelling(mb, {DOOR_X1+.11f,0,Z0+.003f}, X1-DOOR_X1-.136f, 1, 0.f);
    panelling(mb, {X0+.003f,0,-1.12f}, 1.32f, 1, PI*.5f);
    panelling(mb, {X0+.003f,0,Z1-.031f}, 1.34f, 1, PI*.5f);
    // A continuous cornice, with nonoverlapping runs at the corners.
    for (float z : {Z0, Z1-.074f}) mb.box({X0,H-.10f,z}, {X1,H,z+.074f}, M_CEILING);
    for (float x : {X0, X1-.074f}) mb.box({x,H-.10f,Z0+.074f}, {x+.074f,H,Z1-.074f}, M_CEILING);
    add_doorway(mb, w);
    mount_pendant_switch(mb, w);
    // the window: glass in the wall's depth, a muntin cross, a sill
    window(mb, VIEW_X0, VIEW_X1, VIEW_Y0, VIEW_Y1, Z0-WT*.5f, 1.f);
    window(mb, WIN_X0, WIN_X1, WIN_Y0, WIN_Y1, Z1+WT*.5f, -1.f);
    // the hearth fills the slot: a stone breast standing 4 cm proud of the plaster, a firebox cut into it,
    // a wooden mantel, a hearthstone, logs — the faces of stone and plaster meet only at their edges
    const float XP = X0 + 0.04f;                                                                     // the breast's face
    for (float z : {-1.10f,.70f}) mb.box({X0-WT,0,z}, {XP,1.42f,z+.40f}, M_STONE);
    mb.box({X0-WT,1.15f,-.70f}, {XP,1.42f,.70f}, M_STONE);
    mb.box({X0 - WT, 0.f, -0.7f}, {X0 - WT + 0.03f, 1.15f, 0.7f}, M_SOOT);                            // the firebox's back
    mb.box({X0 - WT, 0.f, -0.7f}, {XP, 0.02f, 0.7f}, M_SOOT);                                          // its floor, a centimetre under the hearthstone
    for (float s : {-1.f, 1.f}) mb.box({X0 - WT, 0.03f, s*0.7f - (s > 0.f ? 0.03f : 0.f)}, {XP, 1.15f, s*0.7f + (s > 0.f ? 0.f : 0.03f)}, M_SOOT);   // its sides
    mb.box({X0 - WT, 1.12f, -0.7f}, {XP, 1.15f, 0.7f}, M_SOOT);                                        // its throat
    mb.box({X0,1.41f,-1.16f}, {X0+.15f,1.475f,1.16f}, M_WOOD);
    mb.box({X0-.012f,1.475f,-1.22f}, {X0+.23f,1.535f,1.22f}, M_WOOD);
    dress_hearth(mb);
    w.props = {
        {.model = std::to_underlying(ParlourModel::mantel_clock), .pos = {X0 + .137f, 1.535f, 1.00f},
         .yaw = 90.f, .h = .224f, .collide = false},
        {.model = std::to_underlying(ParlourModel::brass_vase), .pos = {X0 + .136f, 1.535f, -1.02f},
         .yaw = 90.f, .h = .25f, .collide = false},
    };
    hang_print(mb, w, WallPrint{
        .centre = {X0, 2.21f, 0.f}, .inward = {1.f, 0.f, 0.f},
        .half_width = .84f, .half_height = .525f, .material = M_ATELIER_PRINT,
        .exhibit = ExhibitId::atelier, .prompt = "<b>E</b> &nbsp;·&nbsp; Examine the Atelier",
    });
    hang_print(mb, w, WallPrint{
        .centre = {2.25f, 1.98f, Z0}, .inward = {0.f, 0.f, 1.f},
        .half_width = .44f, .half_height = .44f, .material = M_DESSENDRE_PRINT,
        .exhibit = ExhibitId::dessendre, .prompt = "<b>E</b> &nbsp;·&nbsp; Examine the Dessendre mark",
    });
    mb.box({X0, 0.f, -1.05f}, {X0 + 0.35f, 0.03f, 1.05f}, M_STONE);                                   // the hearthstone
    for (int k = 0; k < 3; ++k) {
        MeshBuilder log;
        log.cyl({0.f, -.30f, 0.f}, .058f, .60f, 9, M_WOOD);
        mb.add(log, M4::mul(M4::translate({X0 - .12f + .1f*(k/2), .094f + .09f*(k%2), 0.f}),
                            M4::rotX(-PI*.5f)));
    }
    w.cols.push_back({X0 - WT, -1.1f, X0 + .19f, -.70f});
    w.cols.push_back({X0 - WT, .70f, X0 + .19f, 1.1f});
    w.cols.push_back({X0 - WT, -.70f, X0 + .35f, .70f});
    // Gather the seat and table on one rug. Keep the door-to-shelf aisle clear.
    mb.boxFaces({-2.48f, .006f, -1.43f}, {-.22f, .013f, 2.22f}, M_WOOL, 32);
    // Round oak table and the existing interactive candle.
    coffeeTable(mb);
    mb.cyl(CANDLE - V3{0,.02f,0}, .064f, .02f, 16, M_BRASS);
    mb.cyl(CANDLE, .029f, .05f, 16, M_BRASS);
    mb.cyl(CANDLE + V3{0,.045f,0}, .017f, .19f, 12, M_WAX);
    add_table_setting(mb);
    build_pendant(mb);
    w.cols.push_back({TABLE.x-.50f,TABLE.z-.50f,TABLE.x+.50f,TABLE.z+.50f});
    // The upholstered chair sits to one side of the fire so the hearth stays in view.
    const V3 CHAIR{-1.72f, 0.f, 1.42f};
    constexpr float chairYaw = -39.f;
    MeshBuilder chair;
    for (float x : {-.305f,.305f}) for (float z : {-.30f,.30f})
        chair.frustum({x,0,z}, .06f,.06f,.088f,.088f,.215f,M_WOOD);
    chair.frustum({0,.20f,0}, .72f,.73f,.77f,.78f,.18f,M_WOOD);
    chair.frustum({-.05f,.36f,0}, .62f,.71f,.65f,.72f,.063f,M_UPHOLSTERY);
    chair.frustum({-.05f,.423f,0}, .65f,.72f,.60f,.67f,.066f,M_UPHOLSTERY);
    MeshBuilder back;
    back.frustum({0,0,0}, .16f,.75f,.18f,.79f,.51f,M_UPHOLSTERY);
    back.frustum({0,.51f,0}, .18f,.79f,.135f,.73f,.057f,M_UPHOLSTERY);
    chair.add(back, M4::mul(M4::translate({.29f,.39f,0}),M4::rotZ(-.17f)));
    for (float z : {-.341f,.341f}){
        chair.frustum({-.21f,.36f,z}, .075f,.065f,.083f,.078f,.252f,M_WOOD);
        chair.ellipsoid({.01f,.625f,z}, {.369f,.055f,.058f}, 8, 16, M_UPHOLSTERY);
    }
    drape_throw(chair);
    mb.add(chair,M4::mul(M4::translate(CHAIR),M4::rotY((-90.f-chairYaw)*PI/180.f)));
    w.cols.push_back({CHAIR.x-.56f,CHAIR.z-.56f,CHAIR.x+.56f,CHAIR.z+.56f});
    w.seats.push_back({V3{CHAIR.x, 1.15f, CHAIR.z}, chairYaw});
    // The low console leaves the whole picture window clear above it.
    for (float x : {-.59f, .59f}) for (float z : {-.165f, .165f})
        mb.frustum(window_table + V3{x, 0.f, z}, .044f, .044f, .070f, .064f, .752f, M_WOOD);
    mb.box(window_table + V3{-.651f, .68f, -.205f}, window_table + V3{.651f, .769f, .205f}, M_WOOD);
    mb.frustum(window_table + V3{0.f, .763f, 0.f}, 1.36f, .448f, 1.40f, .48f, .047f, M_WOOD);
    tableLamp(mb);
    build_telephone(mb, telephone_position, M_BAKELITE, M_BRASS, M_CUP);
    w.cols.push_back({window_table.x - .70f, window_table.z - .24f,
                      window_table.x + .70f, window_table.z + .24f});
    w.inters.push_back({telephone_position.x - .21f, telephone_position.y - .025f,
                        telephone_position.z - .15f, telephone_position.x + .21f,
                        telephone_position.y + .30f, telephone_position.z + .19f,
                        AC_CURATOR, 0, "<b>E</b> &nbsp;·&nbsp; Call the Host"});
    // The first book lives next to the shelves instead of in the doorway.
    const V3 LECT{2.24f, 0.f, 1.95f};
    mb.box({LECT.x - .25f, 0.f, LECT.z - .20f}, {LECT.x + .25f, .06f, LECT.z + .20f}, M_WOOD);
    mb.box({LECT.x - .04f, .06f, LECT.z - .04f}, {LECT.x + .04f, 1.f, LECT.z + .04f}, M_WOOD);
    { MeshBuilder t; t.box({-0.28f, -0.02f, -0.2f}, {0.28f, 0.f, 0.2f}, M_WOOD); t.box({-0.25f, 0.f, -0.17f}, {0.f, 0.035f, 0.17f}, M_WAX); t.box({0.f, 0.f, -0.17f}, {0.25f, 0.035f, 0.17f}, M_WAX);
      mb.add(t, M4::mul(M4::translate(V3{LECT.x, 1.02f, LECT.z}), M4::rotZ(0.3f))); }                  // the desk slanted toward the room
    w.cols.push_back({LECT.x - 0.25f, LECT.z - 0.2f, LECT.x + 0.25f, LECT.z + 0.2f});
    const auto introduction = std::ranges::find(w.entries, "journals/first", &MdEntry::file);
    const int entry_index = static_cast<int>(introduction - w.entries.begin());
    w.inters.push_back({LECT.x - 0.35f, 0.9f, LECT.z - 0.3f, LECT.x + 0.35f, 1.25f,
                        LECT.z + 0.3f, introduction == w.entries.end() ? AC_INDEX : AC_JOURNAL,
                        entry_index, "<b>E</b> &nbsp;·&nbsp; Read — Begin here"});
    // the shelf of books on the east wall
    const float SX = X1 - 0.32f;
    mb.box({SX + 0.30f, 0.f, -1.6f}, {X1, 1.9f, 1.6f}, M_WOOD);                                    // its back, against the wall
    for (float z : {-1.60f,1.52f}) mb.box({SX,.05f,z}, {SX+.30f,1.86f,z+.08f}, M_WOOD);
    mb.box({SX, 0.f, -1.6f}, {SX+.30f,.05f,1.6f}, M_WOOD); mb.box({SX,1.86f,-1.6f}, {SX+.30f,1.9f,1.6f}, M_WOOD);
    for (float y : {0.5f,0.95f,1.4f}) mb.box({SX,y,-1.52f}, {SX+.30f,y+.04f,1.52f}, M_WOOD);
    uint32_t seed = 3u;
    for (float y : {0.05f, 0.54f, 0.99f, 1.44f}){ float z = -1.48f; int k = 0;
        while (z < 1.3f){
            const uint32_t book = seed + 7u*(uint32_t)k;
            const float hgt = .22f + .10f*rnd01(book), wd = .03f + .025f*rnd01(book+1u);
            mb.box({SX+.03f,y,z}, {SX+.23f,y+hgt,z+wd-.004f}, M_SPINE_0+(k+(int)seed)%5);
            z += wd; k++;
        }
        seed += 11u;
    }
    w.cols.push_back({SX, -1.6f, X1, 1.6f});
    w.inters.push_back({SX - 0.1f, 0.f, -1.6f, SX + 0.35f, 1.9f, 1.6f, AC_INDEX, 0,
                        "<b>E</b> &nbsp;·&nbsp; Browse the Dessendre reading shelf"});
    // what E can reach at the candle and the door
    w.inters.push_back({CANDLE.x-.22f,.74f,CANDLE.z-.20f,CANDLE.x+.22f,1.15f,CANDLE.z+.20f,
                        AC_CUSTOM, candle_action_id, light_candle_label});
    w.inters.push_back({DOOR_X0 - 0.1f, 0.f, Z0 - 0.1f, DOOR_X1 + 0.1f, DOOR_H, Z0 + 0.3f, AC_SLEEP, 0, "<b>E</b> &nbsp;·&nbsp; Leave the parlour"});
    w.inters.push_back({CHAIR.x - 0.5f, 0.3f, CHAIR.z - 0.5f, CHAIR.x + 0.5f, 1.2f, CHAIR.z + 0.5f, AC_SIT, 0, "<b>E</b> &nbsp;·&nbsp; Sit by the fire"});
    // the walls keep the visitor in
    w.cols.push_back({X0 - WT, Z0 - WT, X1 + WT, Z0}); w.cols.push_back({X0 - WT, Z1, X1 + WT, Z1 + WT}); w.cols.push_back({X1, Z0, X1 + WT, Z1}); w.cols.push_back({X0 - WT, Z0, X0 - WT + 0.02f, Z1});
}

// ---------------------------------------------------------------- the light
static const Zone ZONES[2] = {
    {V3{-20, -6.f, -25}, V3{20, 7, 20}, "THE COAST", "night", 1.5f},
    {V3{X0, 0, Z0}, V3{X1, H, Z1}, "THE PARLOUR", "parlour", 0.3f},
};
static bool build_lights(World& world) {
    const Light fireplace{
        .pos = FIRE, .col = V3{1.f, .62f, .30f}, .radius = 4.f, .intensity = 2.4f,
        .flicker = true, .dynamic = true, .shadow = 0, .sideways = true, .name = "fire",
    };
    // The low hearth spill warms the chair without lifting the indoor ambient light.
    const Light hearth_spill{
        .pos = V3{X0 + .46f, .49f, .02f}, .col = V3{1.f, .51f, .26f}, .radius = 2.45f,
        .intensity = .55f, .flicker = true, .dynamic = true, .name = "hearth spill",
    };
    const Light pendant{
        .pos = pendant_bulb - V3{0.f, .088f, 0.f}, .col = V3{1.f, .80f, .60f}, .radius = 4.6f,
        .intensity = 0.f, .dynamic = true, .shadow = 1, .name = "pendant",
    };
    const Light candle{
        .pos = CANDLE + V3{0, .27f, 0}, .col = V3{1.f, .78f, .45f}, .radius = 1.6f,
        .intensity = .9f, .flicker = true, .dynamic = true, .name = "candle",
    };
    const Light moonlight{
        .col = V3{.50f, .66f, 1.f}, .radius = 1.f, .intensity = .74f, .dynamic = true,
        .shadow = 2, .directional = true, .dir = MOON, .name = "moon",
    };
    const Light reading_lamp{
        .pos = LAMP + V3{0, .37f, .04f}, .col = V3{1.f, .83f, .64f}, .radius = 2.75f,
        .intensity = 1.43f, .dynamic = true, .shadow = 3, .name = "reading lamp",
    };

    if (!dessendre::add_light(world, fireplace)) {
        return false;
    }
    const std::optional<int> pendant_slot = dessendre::add_light(world, pendant);
    if (!pendant_slot) {
        return false;
    }
    pendant_light_index = *pendant_slot;
    const std::optional<int> candle_slot = dessendre::add_light(world, candle);
    if (!candle_slot) {
        return false;
    }
    candle_light_index = *candle_slot;
    return dessendre::add_light(world, moonlight) && dessendre::add_light(world, reading_lamp) &&
           dessendre::add_light(world, hearth_spill);
}

// ---------------------------------------------------------------- what moves: two fires
static void flame(MeshBuilder& dst, V3 p, float s, float ph, float t, float yaw){
    float fl = 0.8f + 0.45f*std::sin(t*11.f + ph) + 0.2f*std::sin(t*27.f + ph*2.f);
    dst.sprite(p, 0.075f*s, 0.24f*s*fl, yaw, M_FLAME);
    dst.sprite(p + V3{0, 0.03f, 0}, 0.045f*s, 0.16f*s*fl, yaw, M_FLAME);
}
static bool candle_is_lit = false;

static MeshBuilder pendant_state_mesh(bool on) {
    MeshBuilder mesh;
    mesh.sphere(pendant_bulb, .052f, 8, 12, on ? M_BULB_LIT : M_BAKELITE);
    const float lever_height = on ? .026f : -.026f;
    mesh.box(pendant_switch + V3{-.015f, lever_height - .022f, .026f},
             pendant_switch + V3{ .015f, lever_height + .022f, .069f}, M_BAKELITE);
    return mesh;
}

static void buildDynamic(MeshBuilder& dst, float t, float camYaw, const DynState& st, DynRanges& ranges){
    dst.clear(); const float yaw = camYaw;
    // Reuse the two opaque fixture poses; the ceiling light and bulb change together.
    static const MeshBuilder fixture_on = pendant_state_mesh(true);
    static const MeshBuilder fixture_off = pendant_state_mesh(false);
    const MeshBuilder& fixture = pendant_is_on ? fixture_on : fixture_off;
    dst.v.insert(dst.v.end(), fixture.v.begin(), fixture.v.end());
    ranges.cast = ranges.cards = static_cast<int>(dst.v.size());
    for (int k = 0; k < 9; ++k) {
        const auto seed = static_cast<uint32_t>(k);
        const float angle = k * .897f + .3f;
        const float radius = .08f + .20f * rnd01(seed * 9u + 1u);
        const float scale = 1.75f + .78f * rnd01(seed * 5u + 2u);
        flame(dst, FIRE + V3{-.05f + std::cos(angle) * radius * .4f, 0.f,
                              std::sin(angle) * radius}, scale, 1.1f * k, t, yaw);
    }
    if (candle_is_lit) flame(dst, CANDLE + V3{0,.27f,0}, .45f, 2.f, t, yaw);
    // a glow centred on its light: the engine's sprite() centres a quad on the point it is given
    auto halo = [&](V3 p, float s){ dst.sprite(p, s, s, yaw, M_GLOW); };
    halo(FIRE + V3{0.f, .30f, 0.f}, 1.08f);
    if (candle_is_lit) halo(CANDLE + V3{0,.27f,0}, .30f);
    ranges.blend = (int)dst.v.size();
}

// ---------------------------------------------------------------- the content
static void install_exhibits(World& world) {
    // Keep these in ExhibitId order: an interaction stores the exhibit's index.
    world.exhibits = {
        Exhibit{
            .id = "atelier", .title = "The Atelier", .subtitle = "A website you can walk through",
            .image = std::string{"/assets/"} + atelier_print,
            .caption = "The foyer of Justin Woodring’s portfolio, rendered by Dessendre.",
            .md = "The Atelier is both a personal site and Dessendre’s flagship world. Its shelves, "
                  "salon, and workbench give writing and research a place without taking away their "
                  "ordinary web addresses.\n\n"
                  "The Parlour shows the smallest version of that idea. The Atelier’s engineering "
                  "guide follows one article from a Markdown file to both a web page and a physical "
                  "workbench.",
            .links = {{"Explore the Atelier project", "https://github.com/JustinWoodring/atelier"},
                      {"Read the engineering guide",
                       "https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md"}},
        },
        Exhibit{
            .id = "dessendre", .title = "The Dessendre mark", .subtitle = "A threshold, not a page",
            .image = std::string{"/assets/"} + dessendre_print,
            .caption = "An arch, a warm light, and three steps into a new place.",
            .md = "Dessendre (pronounced *dess on druh*) is a C++26 engine for walkable 3D worlds "
                  "on the web. The same first-person tools can make a game, an exhibition, or a "
                  "website with rooms.\n\n"
                  "This room is the starter world. The reading shelf explains how it is put "
                  "together; the build guide shows how to make it your own.",
            .links = {{"Dessendre source", "https://github.com/JustinWoodring/dessendre"},
                      {"Build a world",
                       "https://github.com/JustinWoodring/dessendre/blob/main/docs/BUILDING_A_WORLD.md"}},
        },
    };
}

static bool init(const char* assetRoot){
    registerMaterials();
    World& w = dessendreWorld();
    constexpr std::array sources{MdSource{"journals", "journal", true}};
    const char* content_root = std::getenv("DESSENDRE_CONTENT");
    const std::string root = content_root ? content_root : "/content";
    loadMarkdown(root, sources, w.entries);
    w.readEntries.assign(w.entries.size(), false);
    install_exhibits(w);
    std::string why;
    if (!personaParse(readFileStr(root + "/curator.md"), w.persona, &why)) printf("parlour: curator.md: %s\n", why.c_str());
    w.persona.clerkName = "The Clerk"; w.persona.visitorName = "Visitor"; w.persona.askPlaceholder = "Ask the Host…"; w.persona.endName = "The Keeper";
    return build_lights(w);
}
static void set_candle_lit(bool lit, Host& host) {
    candle_is_lit = lit;
    host.setLightBase(candle_light_index, lit ? 0.9f : 0.f);
    dessendre::set_action_label(dessendreWorld(), host, candle_action_id,
                               lit ? snuff_candle_label : light_candle_label);
}

static void on_action(int action_id, Host& host) {
    if (action_id == pendant_action_id) {
        pendant_is_on = !pendant_is_on;
        host.setLightBase(pendant_light_index, pendant_is_on ? pendant_intensity : 0.f);
        dessendre::set_action_label(dessendreWorld(), host, pendant_action_id,
                                   pendant_is_on ? pendant_on_label : pendant_off_label);
        host.toast(pendant_is_on ? "The ceiling light is on." : "The ceiling light is off.");
        return;
    }
    if (action_id != candle_action_id) {
        return;
    }
    set_candle_lit(!candle_is_lit, host);
    if (candle_is_lit) {
        host.bell();
    }
    host.toast(candle_is_lit ? "The candle is lit." : "The candle is out.");
    // Storage may be disabled. The room still responds to the action.
    (void)dessendre::browser::storage_set(dessendreWorld().id, candle_storage_key,
                                         candle_is_lit ? "on" : "off");
}

static void tick(float, Host& host) {
    static bool needs_initial_light_state = true;
    if (!std::exchange(needs_initial_light_state, false)) {
        return;
    }
    // Begin with the pendant on in the browser, not in the baked light.
    host.setLightBase(pendant_light_index, pendant_intensity);
    const auto saved = dessendre::browser::storage_get(dessendreWorld().id, candle_storage_key);
    set_candle_lit(saved && *saved == "on", host);
}
static int zoneAt(V3 p){ return p.x > X0 && p.x < X1 && p.z > Z0 && p.z < Z1 && p.y < H ? 1 : 0; }

World& dessendreWorld(){
    static World w = []{
        World w;
        w.id = "parlour"; w.title = "The Parlour";
        w.spawn = {1.58f, 0.f, 1.43f}; w.spawnYaw = -66.f*PI/180.f;
        w.grade.exposure = 1.75f; w.grade.probeGain = 1.2f; w.grade.skyGain = 0.14f; w.grade.moonDir = MOON;
        w.zones = ZONES; w.nZones = 2;
        w.models = {{"mantel_clock_01"}, {"brass_vase_01"}};
        w.shelves = {{"journal", "Dessendre readings"}};
        w.init = init;
        w.buildStatic = buildHouse;
        w.buildDynamic = buildDynamic;
        w.zoneAt = zoneAt;
        w.onAction = on_action;
        w.tick = tick;
        w.footstep = [](float, float, int z) -> const char* { return z == 1 ? "wood" : "stone"; };
        return w;
    }();
    return w;
}

// world.cpp — The Parlour: Dessendre's smallest world, and the shape of every one. One room, a fire, a table,
// a chair, a candle, a shelf of books and one page to read, built only from the engine (no downloaded assets).
// A new world starts from this file (tools/new_world.sh): keep the shape, change the place.
//
// Order of things here: the room's numbers · materials · the house itself (one mesh) · what moves · the
// content · the verbs · the World, handed to the runtime by dessendreWorld() at the end.
#include <dessendre/dessendre.h>
#include <algorithm>
#include <cstring>

// ---------------------------------------------------------------- the room, in metres
static constexpr float X0 = -3.f, X1 = 3.f, Z0 = -2.5f, Z1 = 2.5f;   // the floor's extent
static constexpr float H = 3.2f, WT = 0.25f;                          // the ceiling's height, a wall's thickness
static constexpr float DOOR_X0 = 0.6f, DOOR_X1 = 1.6f, DOOR_H = 2.25f;   // in the north wall
static constexpr float WIN_Z0 = -0.2f, WIN_Z1 = 1.4f, WIN_Y0 = 0.9f, WIN_Y1 = 2.4f;   // in the south wall
static const V3 FIRE{-3.08f, 0.24f, 0.f};                             // the hearth's fire, in the west wall
static const V3 TABLE{0.2f, 0.f, -0.3f};                              // the table, under the pendant
static const V3 CANDLE{0.2f, 0.78f, -0.3f};                           // on the table
static const V3 MOON = norm(V3{-0.45f, 0.62f, 0.64f});                // toward the moon: south-west, over the window
static float rnd01(uint32_t s){ return thr(s, 0x9e3779b9u); }        // a deterministic 0..1 from a seed: the same books every build
static int g_candleLight = -1;                                        // the candle's light, which the verb switches

// ---------------------------------------------------------------- materials: the registration order is the id
enum Mat : int { M_PLASTER, M_FLOOR, M_WOOD, M_STONE, M_SOOT, M_BRASS, M_WAX, M_WOOL, M_SPINE_0, M_SPINE_1, M_SPINE_2, M_SPINE_3, M_SPINE_4,
                 M_GLASS, M_FLAME, M_GLOW, M_SKY, M_COUNT };

// a texture of one's own: boards along u, six to the tile, each with its tone and grain, a seam between
static void texPlanks(float u, float v, float* o){
    float board = std::floor(v*6.f), f = v*6.f - board;
    float tone = 0.55f + 0.35f*thr((uint32_t)board, 11u), grain = tfbm(u*0.7f + thr((uint32_t)board, 3u)*7.f, v*11.f, 64, 3);
    float seam = tsmooth(0.015f, 0.05f, std::fmin(f, 1.f - f));
    float k = tone*(0.75f + 0.45f*grain)*(0.3f + 0.7f*seam);
    o[0] = 0.42f*k; o[1] = 0.28f*k; o[2] = 0.16f*k; o[3] = 1.f;
}
static float plasterHeight(float u, float v){ return paperHeight(u, v)*0.2f; }     // the paper's tooth, whispered: a wall is smoother than a page
static float plankHeight(float u, float v){ float b = std::floor(v*6.f), f = v*6.f - b; return tsmooth(0.015f, 0.05f, std::fmin(f, 1.f - f))*0.8f + 0.2f*tfbm(u*0.7f, v*11.f, 64, 2); }

static void registerMaterials(){
    if (matCount()) return;
    const V3 WHITE{1.f, 1.f, 1.f};
    auto push = [](MatDef d){ matRegister(d); };
    push(matDefSynth("plaster", SynthSet{texPaper, plasterHeight, nullptr, nullptr, 256, 256, true}, V3{0.58f, 0.52f, 0.44f}, 0.9f, 0.f, 0.35f, PR_WORLD, MM_SURF));
    push(matDefSynth("floor",   SynthSet{texPlanks, plankHeight, nullptr, nullptr, 512, 512, true}, WHITE, 0.55f, 0.f, 0.5f, PR_XZ, MM_SURF));
    push(matDefSynth("wood",    SynthSet{texLeather, leatherHeight, nullptr, nullptr, 256, 256, true}, V3{0.30f, 0.19f, 0.10f}, 0.5f, 0.f, 3.f, PR_WORLD, MM_SURF));
    push(matDefSynth("stone",   SynthSet{texMarbleBlack, nullptr, nullptr, nullptr, 256, 256, true}, V3{0.45f, 0.45f, 0.5f}, 0.5f, 0.f, 1.5f, PR_WORLD, MM_SURF));
    push(matDefSynth("soot",    SynthSet{texMarbleBlack, nullptr, nullptr, nullptr, 128, 128, true}, V3{0.06f, 0.05f, 0.05f}, 0.95f, 0.f, 1.5f, PR_WORLD, MM_SURF));   // the firebox, blackened: the flames read against it
    push(matDefSynth("brass",   SynthSet{texBrass, brassHeight, brassRough, nullptr, 256, 256, true}, WHITE, -1.f, 1.f, 3.f, PR_WORLD, MM_SURF));
    push(matDefSynth("wax",     SynthSet{texWax, nullptr, nullptr, nullptr, 128, 128, true}, WHITE, 0.45f, 0.f, 4.f, PR_WORLD, MM_SURF));
    push(matDefSynth("wool",    SynthSet{texWool, woolHeight, nullptr, nullptr, 256, 256, true}, V3{0.55f, 0.14f, 0.12f}, 0.95f, 0.f, 2.f, PR_WORLD, MM_SURF));
    // the book spines: one surface, five dyes — oxblood, navy, forest, umber, black
    const V3 SPINE[5] = {{0.30f, 0.06f, 0.07f}, {0.06f, 0.08f, 0.20f}, {0.05f, 0.14f, 0.09f}, {0.20f, 0.12f, 0.05f}, {0.07f, 0.07f, 0.08f}};
    for (int k = 0; k < 5; k++){ push(matDefSynth("spine", SynthSet{texLeather, nullptr, nullptr, nullptr, 64, 64, true}, SPINE[k], 0.7f, 0.f, 8.f, PR_WORLD, MM_SURF)); matSetTint(M_SPINE_0 + k, SPINE[k]); }
    push(matDefSynth("glass",   SynthSet{nullptr, nullptr, nullptr, nullptr, 4, 4, true}, V3{0.85f, 0.90f, 0.95f}, 0.04f, 0.f, 1.f, PR_UV, MM_GLASS, 0.f, true));
    push(matDefSynth("flame",   SynthSet{texFlame, nullptr, nullptr, nullptr, 128, 256, false}, WHITE, 1.f, 0.f, 1.f, PR_UV, MM_UNLIT, 1.25f, true));
    push(matDefSynth("glow",    SynthSet{texGlow, nullptr, nullptr, nullptr, 128, 128, false}, V3{1.f, 0.72f, 0.40f}, 1.f, 0.f, 1.f, PR_UV, MM_UNLIT, 0.16f, true));
    push(matDefSynth("sky",     SynthSet{nullptr, nullptr, nullptr, nullptr, 4, 4, true}, WHITE, 1.f, 0.f, 1.f, PR_UV, MM_SKY, 1.f));   // the engine's procedural night, by direction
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
// a table or a chair's legs: four square posts
static void legs(MeshBuilder& mb, V3 c, float w, float d, float h, float s, int mat){
    for (float sx : {-1.f, 1.f}) for (float sz : {-1.f, 1.f}) mb.box({c.x + sx*w*0.5f - s*0.5f, c.y, c.z + sz*d*0.5f - s*0.5f}, {c.x + sx*w*0.5f + s*0.5f, c.y + h, c.z + sz*d*0.5f + s*0.5f}, mat);
}

static void buildHouse(MeshBuilder& mb){
    World& w = dessendreWorld();
    // the floor and the ceiling, the ground the window looks over
    mb.box({X0 - WT, -0.3f, Z0 - WT}, {X1 + WT, 0.f, Z1 + WT}, M_FLOOR);
    mb.box({X0 - WT, H, Z0 - WT}, {X1 + WT, H + 0.2f, Z1 + WT}, M_PLASTER);
    mb.rect(2, -0.02f, -60.f, 60.f, -60.f, 60.f, 1.f, M_STONE);
    mb.sphere({0, 0, 0}, 200.f, 24, 36, M_SKY);                                                        // the night, seen through the window
    // the four walls: the door in the north, the window in the south, the hearth in the west
    wallX(mb, X0 - WT, X1 + WT, Z0 - WT, Z0, {{DOOR_X0, DOOR_X1, 0.f, DOOR_H}}, M_PLASTER);
    wallX(mb, X0 - WT, X1 + WT, Z1, Z1 + WT, {{WIN_Z0, WIN_Z1, WIN_Y0, WIN_Y1}}, M_PLASTER);
    wallZ(mb, Z0, Z1, X1, X1 + WT, {}, M_PLASTER);
    wallZ(mb, Z0, Z1, X0 - WT, X0, {{-1.1f, 1.1f, 0.f, H}}, M_PLASTER);              // the west wall leaves a slot for the hearth
    // skirting boards
    mb.box({X0, 0.f, Z0}, {X1, 0.14f, Z0 + 0.02f}, M_WOOD); mb.box({X0, 0.f, Z1 - 0.02f}, {X1, 0.14f, Z1}, M_WOOD);
    mb.box({X0, 0.f, Z0}, {X0 + 0.02f, 0.14f, Z1}, M_WOOD); mb.box({X1 - 0.02f, 0.f, Z0}, {X1, 0.14f, Z1}, M_WOOD);
    // the door: its casing, and the leaf standing open into the room
    for (float x : {DOOR_X0, DOOR_X1}) mb.box({x - 0.03f, 0.f, Z0 - WT - 0.01f}, {x + (x == DOOR_X0 ? 0.03f : 0.03f) + 0.06f, DOOR_H + 0.06f, Z0 + 0.02f}, M_WOOD);
    mb.box({DOOR_X0 - 0.03f, DOOR_H, Z0 - WT - 0.01f}, {DOOR_X1 + 0.09f, DOOR_H + 0.06f, Z0 + 0.02f}, M_WOOD);
    mb.box({DOOR_X0, 0.f, Z0}, {DOOR_X0 + 0.05f, DOOR_H - 0.02f, Z0 + 0.95f}, M_WOOD);          // the leaf, hinged at DOOR_X0, swung into the room
    mb.sphere(V3{DOOR_X0 + 0.06f, 1.05f, Z0 + 0.85f}, 0.03f, 8, 8, M_BRASS);
    w.cols.push_back({DOOR_X0, Z0, DOOR_X0 + 0.08f, Z0 + 0.95f});
    // the window: glass in the wall's depth, a muntin cross, a sill
    mb.quad({WIN_Z0, WIN_Y0, Z1 + WT*0.5f}, {WIN_Z1, WIN_Y0, Z1 + WT*0.5f}, {WIN_Z1, WIN_Y1, Z1 + WT*0.5f}, {WIN_Z0, WIN_Y1, Z1 + WT*0.5f}, {0,0,-1}, 0,0,1,1, M_GLASS);
    float wm = (WIN_Z0 + WIN_Z1)*0.5f, wym = (WIN_Y0 + WIN_Y1)*0.5f;
    mb.box({WIN_Z0, WIN_Y0, Z1 + WT*0.5f - 0.02f}, {WIN_Z1, WIN_Y0 + 0.05f, Z1 + WT*0.5f + 0.02f}, M_WOOD);
    mb.box({WIN_Z0, WIN_Y1 - 0.05f, Z1 + WT*0.5f - 0.02f}, {WIN_Z1, WIN_Y1, Z1 + WT*0.5f + 0.02f}, M_WOOD);
    mb.box({WIN_Z0, WIN_Y0, Z1 + WT*0.5f - 0.02f}, {WIN_Z0 + 0.05f, WIN_Y1, Z1 + WT*0.5f + 0.02f}, M_WOOD);
    mb.box({WIN_Z1 - 0.05f, WIN_Y0, Z1 + WT*0.5f - 0.02f}, {WIN_Z1, WIN_Y1, Z1 + WT*0.5f + 0.02f}, M_WOOD);
    mb.box({wm - 0.02f, WIN_Y0, Z1 + WT*0.5f - 0.02f}, {wm + 0.02f, WIN_Y1, Z1 + WT*0.5f + 0.02f}, M_WOOD);
    mb.box({WIN_Z0, wym - 0.02f, Z1 + WT*0.5f - 0.02f}, {WIN_Z1, wym + 0.02f, Z1 + WT*0.5f + 0.02f}, M_WOOD);
    mb.box({WIN_Z0 - 0.08f, WIN_Y0 - 0.05f, Z1 - 0.08f}, {WIN_Z1 + 0.08f, WIN_Y0, Z1 + WT}, M_WOOD);   // the sill
    // the hearth fills the slot: a stone breast standing 4 cm proud of the plaster, a firebox cut into it,
    // a wooden mantel, a hearthstone, logs — the faces of stone and plaster meet only at their edges
    const float XP = X0 + 0.04f;                                                                     // the breast's face
    mb.box({X0 - WT, 0.f, -1.1f}, {XP, H, -0.7f}, M_STONE); mb.box({X0 - WT, 0.f, 0.7f}, {XP, H, 1.1f}, M_STONE);
    mb.box({X0 - WT, 1.15f, -0.7f}, {XP, H, 0.7f}, M_STONE);                                         // above the firebox
    mb.box({X0 - WT, 0.f, -0.7f}, {X0 - WT + 0.03f, 1.15f, 0.7f}, M_SOOT);                            // the firebox's back
    mb.box({X0 - WT, 0.f, -0.7f}, {XP, 0.02f, 0.7f}, M_SOOT);                                          // its floor, a centimetre under the hearthstone
    for (float s : {-1.f, 1.f}) mb.box({X0 - WT, 0.03f, s*0.7f - (s > 0.f ? 0.03f : 0.f)}, {XP, 1.15f, s*0.7f + (s > 0.f ? 0.f : 0.03f)}, M_SOOT);   // its sides
    mb.box({X0 - WT, 1.12f, -0.7f}, {XP, 1.15f, 0.7f}, M_SOOT);                                        // its throat
    mb.box({X0, 1.45f, -1.25f}, {X0 + 0.2f, 1.52f, 1.25f}, M_WOOD);                                   // the mantel shelf
    mb.box({X0, 0.f, -1.05f}, {X0 + 0.35f, 0.03f, 1.05f}, M_STONE);                                   // the hearthstone
    for (int k = 0; k < 3; k++){ MeshBuilder t; t.cyl({0.f, -0.3f, 0.f}, 0.05f, 0.6f, 8, M_WOOD); mb.add(t, M4::mul(M4::translate(V3{X0 - 0.12f + 0.1f*(k/2), 0.09f + 0.09f*(k%2), 0.f}), M4::rotX(-1.5707963f))); }   // logs along the wall, inside the box
    w.cols.push_back({X0 - WT, -1.1f, X0 + 0.02f, -0.7f}); w.cols.push_back({X0 - WT, 0.7f, X0 + 0.02f, 1.1f}); w.cols.push_back({X0 - WT, -0.7f, X0 + 0.35f, 0.7f});
    // the rug before the fire
    mb.box({-2.3f, 0.f, -1.3f}, {0.3f, 0.012f, 1.3f}, M_WOOL);
    // the table and its candle
    mb.box({TABLE.x - 0.6f, 0.72f, TABLE.z - 0.4f}, {TABLE.x + 0.6f, 0.76f, TABLE.z + 0.4f}, M_WOOD); legs(mb, TABLE, 1.1f, 0.7f, 0.72f, 0.06f, M_WOOD);
    mb.cyl({CANDLE.x - 0.05f, 0.76f, CANDLE.z}, 0.07f, 0.02f, 12, M_BRASS); mb.cyl({CANDLE.x - 0.05f, 0.78f, CANDLE.z}, 0.025f, 0.06f, 12, M_BRASS);
    mb.cyl({CANDLE.x - 0.05f, 0.84f, CANDLE.z}, 0.018f, 0.22f, 12, M_WAX);
    // a pendant over the table: a rod, a brass shade, a bulb
    mb.cyl({TABLE.x, 2.25f, TABLE.z}, 0.008f, H - 2.25f, 6, M_BRASS);
    { static const V2 SHADE[] = {{0.02f, 0.20f}, {0.06f, 0.16f}, {0.20f, 0.0f}, {0.19f, -0.01f}, {0.05f, 0.15f}}; mb.lathe({TABLE.x, 2.05f, TABLE.z}, SHADE, 5, 20, M_BRASS); }
    mb.sphere(V3{TABLE.x, 2.06f, TABLE.z}, 0.035f, 8, 8, M_GLOW);
    w.cols.push_back({TABLE.x - 0.6f, TABLE.z - 0.4f, TABLE.x + 0.6f, TABLE.z + 0.4f});
    // the chair, facing the fire
    const V3 CHAIR{-1.2f, 0.f, 0.f};
    mb.box({CHAIR.x - 0.24f, 0.44f, CHAIR.z - 0.24f}, {CHAIR.x + 0.24f, 0.48f, CHAIR.z + 0.24f}, M_WOOD); legs(mb, CHAIR, 0.42f, 0.42f, 0.44f, 0.045f, M_WOOD);
    mb.box({CHAIR.x + 0.20f, 0.48f, CHAIR.z - 0.24f}, {CHAIR.x + 0.24f, 1.0f, CHAIR.z + 0.24f}, M_WOOD);   // the back, behind a sitter facing west
    mb.box({CHAIR.x - 0.24f, 0.48f, CHAIR.z - 0.24f}, {CHAIR.x + 0.20f, 0.52f, CHAIR.z + 0.24f}, M_WOOL);  // the cushion
    w.cols.push_back({CHAIR.x - 0.26f, CHAIR.z - 0.26f, CHAIR.x + 0.26f, CHAIR.z + 0.26f});
    w.seats.push_back({V3{CHAIR.x, 1.15f, CHAIR.z}, -90.f});                                       // a sitter looks where the chair looks: west
    // the lectern with the Journal open on it
    const V3 LECT{1.4f, 0.f, -1.2f};
    mb.box({LECT.x - 0.25f, 0.f, LECT.z - 0.2f}, {LECT.x + 0.25f, 0.06f, LECT.z + 0.2f}, M_WOOD); mb.box({LECT.x - 0.04f, 0.06f, LECT.z - 0.04f}, {LECT.x + 0.04f, 1.0f, LECT.z + 0.04f}, M_WOOD);
    { MeshBuilder t; t.box({-0.28f, -0.02f, -0.2f}, {0.28f, 0.f, 0.2f}, M_WOOD); t.box({-0.25f, 0.f, -0.17f}, {0.f, 0.035f, 0.17f}, M_WAX); t.box({0.f, 0.f, -0.17f}, {0.25f, 0.035f, 0.17f}, M_WAX);
      mb.add(t, M4::mul(M4::translate(V3{LECT.x, 1.02f, LECT.z}), M4::rotZ(0.3f))); }                  // the desk slanted toward the room
    w.cols.push_back({LECT.x - 0.25f, LECT.z - 0.2f, LECT.x + 0.25f, LECT.z + 0.2f});
    w.inters.push_back({LECT.x - 0.35f, 0.9f, LECT.z - 0.3f, LECT.x + 0.35f, 1.25f, LECT.z + 0.3f, AC_JOURNAL, 0, "<b>E</b> &nbsp;·&nbsp; Read — the Journal"});
    // the shelf of books on the east wall
    const float SX = X1 - 0.32f;
    mb.box({SX + 0.30f, 0.f, -1.6f}, {X1, 1.9f, 1.6f}, M_WOOD);                                    // its back, against the wall
    mb.box({SX, 0.f, -1.6f}, {X1, 0.04f, -1.52f}, M_WOOD); mb.box({SX, 0.f, 1.52f}, {X1, 0.04f, 1.6f}, M_WOOD);
    mb.box({SX, 0.f, -1.6f}, {SX + 0.32f, 0.05f, 1.6f}, M_WOOD); mb.box({SX, 1.86f, -1.6f}, {SX + 0.32f, 1.9f, 1.6f}, M_WOOD);
    for (float y : {0.5f, 0.95f, 1.4f}) mb.box({SX, y, -1.52f}, {SX + 0.32f, y + 0.04f, 1.52f}, M_WOOD);
    uint32_t seed = 3u;
    for (float y : {0.05f, 0.54f, 0.99f, 1.44f}){ float z = -1.48f; int k = 0;
        while (z < 1.3f){ float hgt = 0.22f + 0.1f*rnd01(seed + (uint32_t)(z*97.f) + (uint32_t)(y*131.f)), wd = 0.03f + 0.025f*rnd01(seed + (uint32_t)(z*53.f));
            mb.box({SX + 0.03f, y, z}, {SX + 0.03f + 0.2f, y + hgt, z + wd - 0.004f}, M_SPINE_0 + (k*7 + (int)(z*13.f)) % 5); z += wd; k++; } seed += 11u; }
    w.cols.push_back({SX, -1.6f, X1, 1.6f});
    w.inters.push_back({SX - 0.1f, 0.f, -1.6f, SX + 0.35f, 1.9f, 1.6f, AC_INDEX, 0, "<b>E</b> &nbsp;·&nbsp; The shelf — what there is to read"});
    // what E can reach at the candle and the door
    w.inters.push_back({CANDLE.x - 0.25f, 0.74f, CANDLE.z - 0.2f, CANDLE.x + 0.25f, 1.15f, CANDLE.z + 0.2f, AC_CUSTOM, 1, "<b>E</b> &nbsp;·&nbsp; Light the candle"});
    w.inters.push_back({DOOR_X0 - 0.1f, 0.f, Z0 - 0.1f, DOOR_X1 + 0.1f, DOOR_H, Z0 + 0.3f, AC_SLEEP, 0, "<b>E</b> &nbsp;·&nbsp; Leave the parlour"});
    w.inters.push_back({CHAIR.x - 0.5f, 0.3f, CHAIR.z - 0.5f, CHAIR.x + 0.5f, 1.2f, CHAIR.z + 0.5f, AC_SIT, 0, "<b>E</b> &nbsp;·&nbsp; Sit by the fire"});
    // the walls keep the visitor in
    w.cols.push_back({X0 - WT, Z0 - WT, X1 + WT, Z0}); w.cols.push_back({X0 - WT, Z1, X1 + WT, Z1 + WT}); w.cols.push_back({X1, Z0, X1 + WT, Z1}); w.cols.push_back({X0 - WT, Z0, X0 - WT + 0.02f, Z1});
}

// ---------------------------------------------------------------- the light
static const Zone ZONES[2] = {
    {V3{-20, -0.5f, -20}, V3{20, 6, 20}, "THE NIGHT", "night", 1.5f},
    {V3{X0, 0, Z0}, V3{X1, H, Z1}, "THE PARLOUR", "parlour", 0.3f},
};
static void buildLights(){
    World& w = dessendreWorld();
    auto light = [&](V3 pos, V3 col, float radius, float intensity, bool flicker, int shadow, const char* name, bool sideways = false){
        Light& L = w.lights[w.nlights++]; L.pos = pos; L.col = col; L.radius = radius; L.intensity = intensity; L.flicker = flicker; L.dynamic = true; L.shadow = shadow; L.name = name; L.sideways = sideways; return w.nlights - 1; };
    light(FIRE, V3{1.f, 0.62f, 0.30f}, 4.f, 2.4f, true, 0, "fire", true);
    light(V3{TABLE.x, 2.02f, TABLE.z}, V3{1.f, 0.80f, 0.52f}, 4.5f, 1.1f, false, 1, "pendant");
    light(V3{CANDLE.x - 0.05f, CANDLE.y + 0.14f, CANDLE.z}, V3{1.f, 0.78f, 0.45f}, 1.6f, 0.9f, true, -1, "candle");
    Light& m = w.lights[w.nlights++]; m.pos = {0,0,0}; m.col = V3{0.50f, 0.62f, 1.f}; m.radius = 1.f; m.intensity = 0.6f; m.dynamic = true; m.shadow = 2; m.directional = true; m.dir = MOON; m.name = "moon";
}

// ---------------------------------------------------------------- what moves: two fires
static void flame(MeshBuilder& dst, V3 p, float s, float ph, float t, float yaw){
    float fl = 0.8f + 0.45f*std::sin(t*11.f + ph) + 0.2f*std::sin(t*27.f + ph*2.f);
    dst.sprite(p, 0.075f*s, 0.24f*s*fl, yaw, M_FLAME);
    dst.sprite(p + V3{0, 0.03f, 0}, 0.045f*s, 0.16f*s*fl, yaw, M_FLAME);
}
static bool g_candleLit = false;
static void buildDynamic(MeshBuilder& dst, float t, float camYaw, const DynState& st, DynRanges& ranges){
    dst.clear(); const float yaw = camYaw;
    ranges.cast = ranges.cards = 0;                                        // nothing here casts: flames and glows are blended
    for (int k = 0; k < 9; k++){ float a = k*0.897f + 0.3f, rr = 0.08f + 0.2f*rnd01((uint32_t)k*9u + 1u); flame(dst, FIRE + V3{-0.05f + std::cos(a)*rr*0.4f, 0.0, std::sin(a)*rr}, 2.6f + 1.2f*rnd01((uint32_t)k*5u + 2u), 1.1f*(float)k, t, yaw); }
    if (g_candleLit) flame(dst, V3{CANDLE.x - 0.05f, CANDLE.y + 0.11f, CANDLE.z}, 0.45f, 2.f, t, yaw);
    // a glow centred on its light: the engine's sprite() centres a quad on the point it is given
    auto halo = [&](V3 p, float s){ dst.sprite(p, s, s, yaw, M_GLOW); };
    halo(FIRE + V3{0.f, 0.35f, 0.f}, 1.4f);                       // at the fire's depth: seen obliquely, the quad stays within the breast
    if (g_candleLit) halo(V3{CANDLE.x - 0.05f, CANDLE.y + 0.25f, CANDLE.z}, 0.3f);
    ranges.blend = (int)dst.v.size();
}

// ---------------------------------------------------------------- the content
static bool init(const char* assetRoot){
    registerMaterials();
    World& w = dessendreWorld();
    const MdSource sources[1] = { {"journals", "journal", true} };
    const char* contentRoot = std::getenv("DESSENDRE_CONTENT"); std::string root = contentRoot ? contentRoot : "/content";
    loadMarkdown(root.c_str(), sources, 1, w.entries);
    w.readEntries.assign(w.entries.size(), false);
    std::string why;
    if (!personaParse(readFileStr(root + "/curator.md"), w.persona, &why)) printf("parlour: curator.md: %s\n", why.c_str());
    w.persona.clerkName = "The Clerk"; w.persona.visitorName = "Visitor"; w.persona.askPlaceholder = "Ask the Host…"; w.persona.endName = "The Keeper";
    buildLights();
    for (int i = 0; i < w.nlights; i++) if (!std::strcmp(w.lights[i].name, "candle")) g_candleLight = i;
    return true;
}
// the verbs that are this world's own: the candle
static void onAction(int arg, Host& host){
    if (arg == 1){
        g_candleLit = !g_candleLit; host.setLightBase(g_candleLight, g_candleLit ? 0.9f : 0.f); if (g_candleLit) host.bell();
        host.toast(g_candleLit ? "The candle is lit." : "The candle is out.");
        for (Interact& it : dessendreWorld().inters) if (it.type == AC_CUSTOM && it.arg == 1) it.label = g_candleLit ? "<b>E</b> &nbsp;·&nbsp; Snuff the candle" : "<b>E</b> &nbsp;·&nbsp; Light the candle";
        host.refreshPrompt();
    }
}
static void tick(float, Host& host){ static bool first = true; if (!first) return; first = false; host.setLightBase(g_candleLight, 0.f); }   // the candle begins unlit
static int zoneAt(V3 p){ return p.x > X0 && p.x < X1 && p.z > Z0 && p.z < Z1 && p.y < H ? 1 : 0; }

World& dessendreWorld(){
    static World w = []{
        World w;
        w.id = "parlour"; w.title = "The Parlour";
        w.spawn = V3{2.2f, 0.f, 0.6f}; w.spawnYaw = -83.f;                    // inside the door, facing the fire
        w.grade.exposure = 2.0f; w.grade.probeGain = 1.2f; w.grade.skyGain = 0.11f; w.grade.moonDir = MOON;
        w.zones = ZONES; w.nZones = 2;
        w.shelves = {{"journal", "Journal"}};
        w.init = init; w.buildStatic = buildHouse; w.buildDynamic = buildDynamic; w.zoneAt = zoneAt; w.onAction = onAction; w.tick = tick;
        w.footstep = [](float, float, int z) -> const char* { return z == 1 ? "wood" : "stone"; };
        return w;
    }();
    return w;
}

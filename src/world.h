// world.h — the contract. A world fills one World (a description of a place and its content) and implements
// dessendreWorld(); the runtime (runtime.cpp) does everything else: the page, the player, the loop, the
// overlays, the guide's voice and the clerk. Nothing here knows GL, the DOM or emscripten.
#pragma once
#include "scene.h"
#include "content.h"
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

inline constexpr int MAX_LIGHTS = 40;

struct Collider { float x0, z0, x1, z1; };                 // an XZ box the visitor cannot walk into
inline constexpr float VISITOR_RADIUS = .30f;
struct ActorBounds { V3 feet; float radius; };            // a moving actor's footprint
struct PropBounds { V3 lo, hi; };                         // world-space box of a collidable prop

// What facing a thing and pressing E does. The first eight are the runtime's own; AC_CUSTOM hands `arg`
// to World::onAction, so a world can add its own verbs (light a candle, sit at an instrument).
enum ActType : int { AC_NONE = 0, AC_JOURNAL, AC_INDEX, AC_EXAMINE, AC_CURATOR, AC_SIT, AC_SLEEP, AC_PHONOGRAPH, AC_CUSTOM };
//   AC_JOURNAL    arg = an entry       open it as a book
//   AC_INDEX      —                   the shelves
//   AC_EXAMINE    arg = an exhibit     the object, full-screen, with the guide's text
//   AC_CURATOR    —                   speak with the guide
//   AC_SIT        —                   the nearest seat within 2.6 m
//   AC_SLEEP      —                   the end card; its return button goes to the spawn
//   AC_PHONOGRAPH —                   the gramophone on or off
//   AC_CUSTOM     arg = the world's   World::onAction
struct Interact { float x0, y0, z0, x1, y1, z1; int type; int arg; std::string label; bool enabled = true; };

// a seat: where the eye comes to rest and where it looks. id < 0: an ordinary seat, found by AC_SIT.
// id >= 0: a named seat a world sends the visitor to through Host::sit(id); while seated there, the
// number keys 1–8 reach World::onSeatKey.
struct Seat { V3 eye; float yawDeg; int id = -1; float pitch = 0.f; };

// one glTF prop, as the renderer and the baker place it: height is the normalisation target in metres,
// the model's front is +Z at yaw 0. collide: its bounding box becomes a collider (unless it is very large).
struct Prop { int model; V3 pos; float yaw, h; int roll = 0; int node = -1; V3 dye{1.f, 1.f, 1.f}; bool collide = true; };
struct WorldModel { const char* dir; bool castShadow = true; };   // a folder under <assets>/models

// an exhibit: an object examined full-screen. The image and the caption on the left, the markdown on the
// right, the links below. speak: what the guide reads aloud when it opens ("" = silence).
// lineKey: a spoken line (by key, from the persona) said, not read, when it opens.
struct Exhibit {
    std::string id, title, subtitle, image, caption, md, speak, lineKey;
    std::vector<std::pair<std::string, std::string>> links;       // label, href
};

// the guide: who speaks, from what brief, with what lines. A world usually fills this from one markdown
// file (see runtime.cpp: parsePersona); every field can also be set in code.
struct Persona {
    std::string name = "The Guide", clerkName = "The Clerk", visitorName = "Visitor", askPlaceholder = "Ask the guide…";
    std::string character;                                    // voice and identity instructions, not indexed as house facts
    std::string brief;                                        // historical notes and sources of house facts
    std::string currentWork;                                  // overview paragraph followed by active project notes
    std::string archivedWork;                                 // optional authoritative archive notes
    std::map<std::string, std::string> lines;                 // spoken lines by key: greeting, read_all, sleep, piano…
    std::vector<std::pair<std::string, std::string>> cards;   // the card tray on the end card: label, href
    std::map<std::string, std::array<std::string, 3>> suggestions;   // by zone key: the three questions offered
    std::map<std::string, std::string> enterLine;             // by zone key: said once, on first entry
    std::string endName;                                      // the end card's name (its paragraph is the line "end_card", its farewell "sleep")
    // a question the house answers from its own brief before it searches: a paragraph holding the needle,
    // quoted in its first two sentences and credited. allOf: every word must be in the question; anyOf: one of them.
    struct Faq { std::vector<std::string> allOf, anyOf; std::string needle, credit; };
    std::vector<Faq> faqs;
};

// what the world's buildDynamic knows about the moment
struct DynState {
    V3 player, eye, look;
    int zone;
    bool guideConversation = false;
    float guideReplyAge = -1.f;   // seconds since the guide answered in this conversation; -1 before a reply
};

struct Host;

struct World {
    const char* id = "world";                 // the storage namespace and the bake's content variable
    const char* title = "A Dessendre world";
    V3 spawn{0, 0, 0}; float spawnYaw = 0.f;  // where the visitor arrives (feet)
    const char* envHdr = "";                  // an equirectangular .hdr under the asset root ("" = a black sky)
    Grade grade;                              // the look: exposure, gains, fog, the moon

    // ---- the scene. The runtime reads all of it every frame; a world may change any of it between frames.
    std::vector<Collider> cols;
    std::vector<ActorBounds> actors;                      // updated by stepActors, solid to the visitor
    std::vector<PropBounds> propBounds;                   // runtime-populated for prepareActors users
    std::vector<Interact> inters;
    std::vector<Seat> seats;
    std::vector<Prop> props;                  // filled before init returns or during buildStatic; placed once
    std::vector<WorldModel> models;           // by index, as Prop::model refers to them
    Light lights[MAX_LIGHTS]; int nlights = 0;
    const Zone* zones = nullptr; int nZones = 1;   // zone 0 is the outdoors; each zone's key names its bed, suggestions, enter line

    // ---- the content
    std::vector<MdEntry> entries;             // the library: what AC_JOURNAL opens and what the shelves list
    std::vector<std::pair<std::string, std::string>> shelves;   // kind, label, in display order; kinds not listed are not shelved
    std::vector<bool> readEntries;            // the read ledger, kept across visits
    std::vector<Exhibit> exhibits;
    Persona persona;

    // ---- the hooks
    std::function<bool(const char* assetRoot)> init;         // register materials, load content, fill the lists. false = fatal
    std::function<void(MeshBuilder&)> buildStatic;           // the house, once, into one mesh
    std::function<void(std::vector<DetailGroup>&, DetailPass)> buildDetails; // optional opaque scenery with distance LOD
    // what moves, every frame: flames, figures, flags. Fill ranges as the dynamic mesh is laid out:
    // [0, cast) opaque and shadow-casting · [cast, cards) alpha-tested · [cards, blend) alpha-blended ·
    // [blend, …) smoke, drawn last. The runtime sets ranges.total.
    std::function<void(MeshBuilder&, float t, float camYaw, const DynState&, DynRanges& ranges)> buildDynamic;
    std::function<void()> dynReserve;                        // optional: reserve the dynamic mesh's capacity once
    std::function<void(const MeshBuilder&)> prepareActors;  // once with the static mesh, before prop placement
    std::function<void(float dt, const DynState&)> stepActors; // after visitor movement, before drawing
    std::function<float(float x, float z)> groundY;          // the floor under a visitor's feet
    std::function<int(V3 p)> zoneAt;                         // 0 = outdoors
    std::function<const char*(float x, float z, int zone)> footstep;   // marble · wood · carpet · grass · stone
    std::function<void(int arg, Host&)> onAction;            // AC_CUSTOM
    std::function<void(int seatId, int digit, Host&)> onSeatKey;   // 1–8 while seated at a named seat
    std::function<void(float dt, Host&)> tick;               // optional, every frame after the move
    // A world may own the view outright, as a presentation does: return the camera for this frame.
    // The visitor then neither walks nor steers the view, and `eye` drives what is drawn and shadowed.
    std::function<Camera(float dt)> camera;
};

// what the runtime offers to a world's hooks
struct Host {
    virtual ~Host() = default;
    virtual void say(const std::string& text, bool speak) = 0;   // the guide's subtitle; spoken too when speak
    virtual void toast(const std::string& text) = 0;
    virtual void bell() = 0;
    virtual void pageTurn() = 0;
    virtual void pianoNote(int midi) = 0;
    virtual void musicToggle() = 0;
    virtual void sit(int seatId) = 0;
    virtual void stand() = 0;
    virtual void openJournal(int entry) = 0;
    virtual void openIndex() = 0;
    virtual void openExhibit(int exhibit) = 0;
    virtual void openCurator() = 0;
    virtual void openPanel(const char* id) = 0;     // a world-owned <dialog> in the page
    virtual void endCard() = 0;
    virtual const char* line(const char* key, const char* fallback) = 0;   // a spoken line by key
    virtual void refreshPrompt() = 0;                            // after changing an Interact's label
    virtual bool lite() const = 0;
    virtual void setLite(bool on) = 0;
    virtual void setLightBase(int index, float intensity) = 0;   // a light the world switches or dims
};

namespace dessendre {

// A light index refers to a fixed renderer slot. Never alias the last light on overflow.
[[nodiscard]] inline std::optional<int> add_light(World& world, const Light& light) {
    if (world.nlights < 0 || world.nlights >= MAX_LIGHTS) {
        return std::nullopt;
    }
    const int light_index = world.nlights;
    world.lights[light_index] = light;
    ++world.nlights;
    return light_index;
}

// Change every box that represents this custom action, then refresh the live prompt once.
inline void set_action_label(World& world, Host& host, int action_id, std::string_view label) {
    bool changed = false;
    for (Interact& interaction : world.inters) {
        if (interaction.type == AC_CUSTOM && interaction.arg == action_id &&
            interaction.label != label) {
            interaction.label = label;
            changed = true;
        }
    }
    if (changed) {
        host.refreshPrompt();
    }
}

} // namespace dessendre

// every world defines this once; the runtime's main() calls it (the runtime appends prop colliders to it)
World& dessendreWorld();

// fills a Persona from one markdown file: "## Spoken lines" (key = "text"), "## The card tray" (- [label](href)),
// "## Suggestions" (zone = "a", "b", "c"), "## Enter lines" (zone = "text"), "## From the brief"
// (- all of: w1, w2 → "needle" — credit · - any of: …); every other line is the brief. Returns false on a bad line.
bool personaParse(const std::string& md, Persona& p, std::string* why = nullptr);

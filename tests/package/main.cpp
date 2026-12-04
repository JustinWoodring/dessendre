#include <dessendre/browser.h>
#include <dessendre/dessendre.h>

static_assert(__cplusplus > 202302L, "The Dessendre target must propagate C++26");

int main() {
    float light[] = {1.f, 1.f, 1.f};
    SkyImage{}.sample({0.f, 1.f, 0.f}, light);
    if (light[0] != 0.f || light[1] != 0.f || light[2] != 0.f) {
        return 1;
    }
    if (dateLabel("2026-05-23") != "May 2026") {
        return 2;
    }
    Persona persona;
    if (!personaParse("# The Guide\nWelcome.\n", persona) || persona.brief != "Welcome.\n") {
        return 3;
    }
    if (matRegister(MatDef{}) != 0 || matCount() != 1) {
        return 4;
    }
    namespace browser = dessendre::browser;
    const auto stored = browser::storage_get("package-check", "key");
    if (browser::available() || stored || stored.error().code != browser::ErrorCode::unavailable) {
        return 5;
    }
    World world;
    for (int light_index = 0; light_index < MAX_LIGHTS; ++light_index) {
        if (dessendre::add_light(world, Light{.intensity = 1.f}) != light_index) {
            return 6;
        }
    }
    if (dessendre::add_light(world, Light{.intensity = 2.f}) || world.nlights != MAX_LIGHTS ||
        world.lights[MAX_LIGHTS - 1].intensity != 1.f) {
        return 7;
    }
    return 0;
}

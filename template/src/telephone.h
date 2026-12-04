#pragma once

#include <array>

// Tabletop is y = 0; the dial faces the visitor on the +Z side.
inline void build_telephone(MeshBuilder& mesh, V3 position, int body_material, int brass_material, int face_material) {
    constexpr float slope = .55f;
    constexpr float crown = .105f;
    const V3 dial_normal = norm({0.f, 1.f, slope});
    const V3 dial_down{0.f, -dial_normal.z, dial_normal.y};

    // Chamfered Bakelite shell, rising at the back to carry the handset.
    const auto shell_ring = [&](float width, float depth, float height, float pitch) {
        constexpr float corner = .020f;
        const V2 outline[] = {{-width + corner, -depth}, {width - corner, -depth},
                              {width, -depth + corner}, {width, depth - corner},
                              {width - corner, depth}, {-width + corner, depth},
                              {-width, depth - corner}, {-width, -depth + corner}};
        std::array<V3, 8> ring;
        for (int i = 0; i < 8; ++i)
            ring[i] = position + V3{outline[i].x, height - pitch * outline[i].y, outline[i].y};
        return ring;
    };
    const auto foot = shell_ring(.131f, .111f, 0.f, 0.f);
    const auto skirt = shell_ring(.140f, .120f, .013f, 0.f);
    const auto shoulder = shell_ring(.133f, .113f, .093f, slope);
    const auto top = shell_ring(.120f, .100f, crown, slope);
    const auto shell_band = [&](const auto& lower, const auto& upper) {
        for (int i = 0; i < 8; ++i) {
            const int j = (i + 1) % 8;
            const V3 normal = norm(cross(upper[i] - lower[i], lower[j] - lower[i]));
            mesh.quad(lower[i], lower[j], upper[j], upper[i], normal, 0, 0, 1, 1, body_material);
        }
    };
    shell_band(foot, skirt);
    shell_band(skirt, shoulder);
    shell_band(shoulder, top);
    for (int i = 1; i < 7; ++i)
        mesh.tri(top[0], top[i + 1], top[i], dial_normal, body_material);

    constexpr float dial_z = .022f;
    const V3 dial = position + V3{0.f, crown - slope * dial_z, dial_z};
    const auto dial_disc = [&](V3 center, float radius, float height, int segments, int material) {
        const V3 raised = dial_normal * height;
        V3 radial{1.f, 0.f, 0.f};
        for (int i = 1; i <= segments; ++i) {
            const float angle = 2.f * PI * i / segments;
            const V3 next = i == segments ? V3{1.f, 0.f, 0.f}
                                          : V3{std::cos(angle), 0.f, 0.f} + dial_down * std::sin(angle);
            const V3 a = center + radial * radius;
            const V3 b = center + next * radius;
            if (height > 0.f)
                mesh.quadN(a, radial, b, next, b + raised, next, a + raised, radial, material);
            mesh.tri(center + raised, b + raised, a + raised, dial_normal, material);
            radial = next;
        }
    };
    dial_disc(dial - dial_normal * .001f, .083f, .006f, 36, brass_material);
    dial_disc(dial + dial_normal * .005f, .078f, .004f, 36, face_material);
    // Dark insets suggest the finger holes; the gap leaves room for the brass finger stop.
    for (int i = 0; i < 10; ++i) {
        const float a = (.25f + .165f * i) * PI;
        const V3 center = dial + V3{.057f * std::cos(a), 0.f, 0.f}
                              + dial_down * (.057f * std::sin(a));
        dial_disc(center + dial_normal * .0094f, .011f, 0.f, 12, body_material);
    }
    dial_disc(dial + dial_normal * .009f, .026f, .002f, 24, brass_material);
    dial_disc(dial + dial_normal * .0114f, .019f, 0.f, 24, face_material);
    dial_disc(dial + V3{.055f, 0.f, 0.f} + dial_down * .016f + dial_normal * .009f,
              .008f, .005f, 12, brass_material);

    constexpr float receiver_z = -.067f;
    const V2 receiver[] = {{0.f, 0.f}, {.034f, 0.f}, {.041f, .007f}, {.041f, .019f},
                           {.036f, .034f}, {.023f, .049f}, {0.f, .052f}};
    for (float x : {-.107f, .107f}) {
        mesh.ellipsoid(position + V3{x, .153f, receiver_z}, {.026f, .021f, .033f}, 6, 12, body_material);
        mesh.lathe(position + V3{x, .167f, receiver_z}, receiver, 7, 20, body_material);
    }

    // Sweep a small oval tube along each centerline, sharing the ring normals between spans.
    const auto tube = [&](const auto& centers, float side_radius, float cross_radius) {
        constexpr int sides = 8;
        const int count = std::size(centers);
        std::array<V3, sides> previous, previous_normals;
        for (int i = 0; i < count; ++i) {
            const V3 tangent = centers[std::min(i + 1, count - 1)] - centers[std::max(i - 1, 0)];
            const V3 across = norm(cross(V3{0.f, 0.f, 1.f}, tangent));
            const V3 side = norm(cross(tangent, across));
            std::array<V3, sides> ring, normals;
            for (int j = 0; j < sides; ++j) {
                const float a = 2.f * PI * j / sides;
                const V3 u = side * std::cos(a), v = across * std::sin(a);
                ring[j] = position + centers[i] + u * side_radius + v * cross_radius;
                normals[j] = norm(u * cross_radius + v * side_radius);
            }
            if (i > 0) {
                for (int j = 0; j < sides; ++j) {
                    const int k = (j + 1) % sides;
                    mesh.quadN(previous[j], previous_normals[j], previous[k], previous_normals[k],
                               ring[k], normals[k], ring[j], normals[j], body_material);
                }
            }
            previous = ring;
            previous_normals = normals;
        }
    };
    const V3 grip[] = {{-.112f, .201f, receiver_z}, {-.087f, .216f, receiver_z},
                       {-.057f, .226f, receiver_z}, {0.f, .230f, receiver_z},
                       {.057f, .226f, receiver_z}, {.087f, .216f, receiver_z},
                       {.112f, .201f, receiver_z}};
    tube(grip, .019f, .013f);

    const V3 cord[] = {{-.140f, .183f, -.066f}, {-.155f, .148f, -.067f},
                       {-.164f, .083f, -.056f}, {-.168f, .025f, -.035f},
                       {-.161f, .006f, -.008f}, {-.146f, .006f, -.008f},
                       {-.132f, .011f, -.026f}};
    tube(cord, .004f, .004f);
}

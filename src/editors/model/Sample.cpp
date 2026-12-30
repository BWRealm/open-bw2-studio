#include "StudioBridge.h"
#include "Sample.h"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace studio {
namespace {
constexpr float tau = 2 * std::numbers::pi_v<float>;
constexpr Point timber{0.39f, 0.215f, 0.142f}, russet{0.87f, 0.34f, 0.16f}, copper{0.2f, 0.53f, 0.48f};
constexpr Point canvas{1.0f, 0.86f, 0.57f}, plaster{0.98f, 0.83f, 0.62f};
constexpr Point up{0, 1, 0}, front{0, 0, 1}, right{1, 0, 0};

Point CircleAt(float angle) { return {std::sin(angle), 0, std::cos(angle)}; }

struct Builder {
    Scene scene;
    unsigned lod = 1;

    void PartOf(std::string name, std::string material, Point tint) {
        const auto at = static_cast<unsigned>(scene.indices.size());
        const auto id = static_cast<unsigned>(scene.materials.size());
        scene.materials.push_back({std::move(material), tint, {}});
        scene.parts.push_back({std::move(name), id, lod, at, 0, false});
    }

    void Quad(Point a, Point b, Point c, Point d) {
        Point n = (b - a) ^ (d - a);
        sdk::Normalize(n);
        const auto at = static_cast<unsigned>(scene.vertices.size());
        scene.vertices.insert(scene.vertices.end(), {{a, n, 0, 0}, {b, n, 1, 0}, {c, n, 1, 1}, {d, n, 0, 1}});
        scene.indices.insert(scene.indices.end(), {at, at + 1, at + 2, at, at + 2, at + 3});
        scene.parts.back().count += 6;
    }

    void Box(Point p, Point x, Point y, Point z) {
        Quad(p - x - y + z, p + x - y + z, p + x + y + z, p - x + y + z);
        Quad(p + x - y - z, p - x - y - z, p - x + y - z, p + x + y - z);
        Quad(p + x - y + z, p + x - y - z, p + x + y - z, p + x + y + z);
        Quad(p - x - y - z, p - x - y + z, p - x + y + z, p - x + y - z);
        Quad(p - x + y + z, p + x + y + z, p + x + y - z, p - x + y - z);
        Quad(p - x - y - z, p + x - y - z, p + x - y + z, p - x - y + z);
    }

    void Drum(Point p, float r, float top, float height, int sides) {
        Point q = p + up * height;
        for (int i = 0; i < sides; ++i) {
            const Point a = CircleAt(tau * (i - 0.5f) / sides), b = CircleAt(tau * (i + 0.5f) / sides);
            Quad(p + a * r, p + b * r, q + b * top, q + a * top);
            const auto mid = (a + b) * (0.5f * top);
            Quad(q, q + a * top, q + mid, q + b * top);
            Quad(p, p + b * r, p + (a + b) * (0.5f * r), p + a * r);
        }
    }
};

void Island(Builder& b) {
    b.PartOf("Cliffs", "Basalt", {0.38f, 0.43f, 0.47f});
    b.Drum({0, -0.9f, 0}, 2.35f, 3.02f, 0.82f, 12);
    for (int i = 0; i < 18; ++i) {
        const auto edge = CircleAt(i * tau / 18);
        b.Drum(edge * 2.57f - up * (0.74f + 0.12f * std::sin(i * 2.0f)), 0.5f, 0.4f, 0.58f, 5);
    }
    b.PartOf("Meadow", "Moss", {0.49f, 0.69f, 0.32f});
    b.Drum({0, -0.19f, 0}, 3.06f, 2.92f, 0.25f, 18);
    b.PartOf("Path", "Limestone", {0.81f, 0.73f, 0.59f});
    for (int i = 0; i < 5; ++i) b.Drum({0.09f * std::sin(i * 1.8f), 0.06f, 1.24f + 0.36f * i}, 0.26f, 0.23f, 0.08f, 6);
}

void Trees(Builder& b) {
    const Point places[] = {{-1.8f, 0, -1.34f}, {-2.3f, 0, 0.12f}, {-1.42f, 0, 1.39f},
                                       {1.94f, 0, -1.42f}, {2.39f, 0, -0.4f}, {1.8f, 0, 1.28f}};
    const float heights[] = {2.4f, 1.65f, 1.05f, 2.3f, 1.7f, 0.9f};
    b.PartOf("Trunks and fence", "Oak", timber);
    for (auto p : places) b.Drum(p, 0.1f, 0.07f, 0.7f, 6);
    for (int side : {-1, 1}) {
        for (int i = 0; i < 5; ++i) {
            const float a = side * (0.23f + i * 0.19f);
            const auto normal = CircleAt(a);
            b.Box(normal * 2.59f + up * 0.28f, right * 0.055f, up * 0.26f, front * 0.055f);
            if (i == 4) continue;
            auto next = CircleAt(a + side * 0.19f);
            b.Box((normal + next) * 1.295f + up * 0.38f, (next - normal) * (1.3f * side), up * 0.052f, normal * 0.033f);
        }
    }
    for (int layer = 0; layer < 3; ++layer) {
        b.PartOf("Pines " + std::to_string(layer + 1), "Needles", Point{0.13f, 0.44f, 0.31f} * (0.78f + layer * 0.26f));
        for (std::size_t i = 0; i < std::size(places); ++i) {
            float h = heights[i];
            b.Drum(places[i] + up * ((0.17f + layer * 0.2f) * h), h * (0.28f - 0.045f * layer), 0.015f, h * 0.51f, 7);
        }
    }
}

void Tower(Builder& b) {
    const int sides = b.lod == 1 ? 16 : 8;
    b.PartOf("Tower", "Plaster", plaster);
    b.Drum(up * 0.06f, 1.12f, 0.75f, 4.0f, sides);
    b.PartOf("Beams", "Walnut", timber);
    b.Drum(up * 0.06f, 1.14f, 1.14f, 0.18f, sides);
    b.Drum(up * 1.64f, 1.05f, 1.05f, 0.12f, sides);
    b.Drum(up * 3.91f, 0.98f, 1.05f, 0.14f, sides);
    b.Box({0, 0.7f, 1.06f}, right * 0.4f, up * 0.61f, front * 0.07f);
    b.PartOf("Entrance", "Painted wood", copper);
    b.Box({0, 0.65f, 1.14f}, right * 0.31f, up * 0.53f, front * 0.03f);
    b.PartOf("Roof", "Terracotta", russet);
    const int layers = b.lod == 1 ? 5 : 1;
    for (int i = 0; i < layers; ++i) {
        const float t = float(i) / layers;
        b.Drum(up * (4.03f + t * 1.27f), 1.12f - t, 1.03f - t - 1.0f / layers, 1.27f / layers, sides);
    }
    b.PartOf("Spire", "Copper", copper);
    b.Drum(up * 5.08f, 0.21f, 0.075f, 0.32f, 10);
    b.Drum(up * 5.38f, 0.045f, 0.035f, 0.51f, 8);
    b.Quad({0, 5.55f, 0}, {0.75f, 5.71f, 0.02f}, {0.4f, 5.78f, 0.08f}, {0, 5.9f, 0});
}

void Balcony(Builder& b) {
    b.PartOf("Balcony", "Oak", timber);
    b.Drum(up * 2.68f, 1.17f, 1.2f, 0.125f, 16);
    for (int i = 0; i < 16; ++i) {
        auto n = CircleAt(i * tau / 16);
        auto t = up ^ n;
        b.Box(n * 1.11f + up * 3, t * 0.034f, up * 0.24f, n * 0.034f);
        b.Box(n * 1.11f + up * 3.23f, t * 0.24f, up * 0.035f, n * 0.04f);
    }
    b.PartOf("Windows", "Indigo", {0.13f, 0.25f, 0.29f});
    for (int i = 0; i < 8; ++i) {
        auto n = CircleAt(i * tau / 8);
        b.Box(n * 0.91f + up * 2.21f, (up ^ n) * 0.15f, up * 0.27f, n * 0.05f);
    }
    b.PartOf("Glass", "Amber", {1, 0.69f, 0.22f});
    for (int i = 0; i < 8; ++i) {
        auto n = CircleAt(i * tau / 8);
        b.Box(n * 0.97f + up * 2.21f, (up ^ n) * 0.095f, up * 0.21f, n * 0.012f);
    }
}

void Sails(Builder& b) {
    const Point hub{0, 3.66f, 1.5f};
    b.PartOf("Axle", "Chestnut", timber);
    b.Box({0, 3.66f, 1.16f}, right * 0.16f, up * 0.16f, front * 0.43f);
    for (int i = 0; i < 4; ++i) {
        const auto a = i * tau / 4 + 0.48f;
        const Point x{std::cos(a), std::sin(a), 0};
        const Point y{-x.y, x.x, 0};
        b.PartOf("Sail " + std::to_string(i + 1), "Canvas", canvas);
        b.Box(hub + x * 1.54f + y * 0.23f, x * 0.86f, y * 0.23f, front * 0.024f);
        b.PartOf("Frame " + std::to_string(i + 1), "Chestnut", timber);
        b.Box(hub + x * 1.24f, x * 1.23f, y * 0.052f, front * 0.055f);
        if (b.lod > 1) continue;
        b.Box(hub + x * 1.54f + y * 0.46f, x * 0.9f, y * 0.028f, front * 0.04f);
        for (int j = 0; j < 6; ++j) {
            b.Box(hub + x * (0.68f + j * 0.344f) + y * 0.23f, x * 0.022f, y * 0.26f, front * 0.04f);
        }
    }
    b.PartOf("Hub", "Copper", copper);
    b.Box(hub + front * 0.11f, right * 0.16f, up * 0.16f, front * 0.07f);
}
}  // namespace

Scene Windmill() {
    Builder b;
    Island(b);
    Tower(b);
    Balcony(b);
    Trees(b);
    Sails(b);
    b.lod = 2;
    b.PartOf("Ground", "Grass", {0.49f, 0.69f, 0.32f});
    b.Drum({0, -0.8f, 0}, 2.5f, 3, 0.86f, 8);
    Tower(b);
    Sails(b);
    auto& scene = b.scene;
    scene.title = "Windmill";
    scene.location = "Studio  /  Built-in sample";
    scene.format = "Sample";
    scene.hasUv = true;
    scene.markers.push_back({"Door", {0, 0.24f, 1.27f}});
    scene.markers.push_back({"Axle", {0, 3.66f, 1.68f}});
    scene.markers.push_back({"Flag", {0, 5.9f, 0}});
    scene.circles.push_back({0, 0, 1.18f});
    for (int i = 0; i < 8; ++i) scene.hull.push_back(CircleAt(i * tau / 8) * 2.9f + up * 0.07f);
    scene.Measure();
    return std::move(scene);
}
}  // namespace studio

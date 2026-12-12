// Genera la decoracion de un nivel de ejemplo y la imprime en JSON (para dibujarla).
//   g++ -std=c++20 -Isrc src/Engine.cpp tools/preview.cpp -o preview && ./preview cave
#include "Engine.hpp"
#include <cstdio>
#include <map>

using namespace engine;

int main(int argc, char** argv) {
    std::vector<Cell> level;
    auto block = [&](int cx, int cy) { level.push_back({ cx * 30.f + 15, cy * 30.f + 105, 30, 30, 0 }); };
    auto spike = [&](int cx, int cy) { level.push_back({ cx * 30.f + 15, cy * 30.f + 105, 6, 12, 1 }); };
    for (int x : { 4, 5, 6, 7 }) block(x, 0);
    spike(8, 0); spike(9, 0);
    for (int x : { 11, 12, 13 }) { block(x, 1); block(x, 0); }
    for (int x : { 17, 18, 19, 20, 21 }) block(x, 3);
    spike(19, 0); spike(20, 0);
    for (int x : { 24, 25 }) for (int y : { 0, 1, 2 }) block(x, y);
    spike(27, 0);
    for (int x = 30; x < 36; ++x) block(x, 6);
    block(31, 0); block(32, 0); spike(32, 1);

    std::map<std::string, Spec> specs;
    Spec s;
    s = {}; s.block = "bevel"; s.line = "double"; s.surface = "crystals"; s.ceiling = "crystals";
    s.backdrop = "pillars"; s.air = "particles"; s.supports = "beams";
    s.bg = { 10, 20, 55 }; s.primary = { 50, 80, 200 }; s.accent = { 60, 225, 255 }; s.glowColor = { 40, 140, 255 };
    specs["cave"] = s;
    s = {}; s.block = "panels"; s.line = "thick"; s.surface = "grass"; s.ceiling = "chains";
    s.backdrop = "mountains"; s.air = "clouds"; s.supports = "none";
    s.bg = { 35, 60, 70 }; s.primary = { 60, 120, 60 }; s.accent = { 150, 240, 110 }; s.glowColor = { 190, 255, 140 };
    specs["nature"] = s;
    s = {}; s.block = "frame"; s.line = "double"; s.surface = "spikes"; s.ceiling = "chains";
    s.backdrop = "gears"; s.air = "gears"; s.supports = "chains";
    s.bg = { 40, 12, 8 }; s.primary = { 180, 70, 30 }; s.accent = { 255, 170, 40 }; s.glowColor = { 255, 90, 20 };
    specs["lava"] = s;
    s = {}; s.block = "stripes"; s.line = "thin"; s.surface = "none"; s.ceiling = "none";
    s.backdrop = "city"; s.air = "pulses"; s.supports = "beams";
    s.bg = { 18, 5, 35 }; s.primary = { 120, 30, 150 }; s.accent = { 255, 60, 200 }; s.glowColor = { 255, 40, 180 };
    specs["neon"] = s;

    auto out = generate(specs[argc > 1 ? argv[1] : "cave"], level, level, 7, 100000);
    auto rgb = [](Tint c) { std::printf("[%d,%d,%d]", c.r, c.g, c.b); };
    std::printf("{\"bg\":"); rgb(out.background);
    std::printf(",\"ground\":"); rgb(out.ground);
    std::printf(",\"line\":"); rgb(out.groundLine);
    std::printf(",\"glowOpacity\":%f,\"colors\":[", out.glowOpacity);
    for (int i = 0; i < CHANNELS; ++i) { if (i) std::printf(","); rgb(out.colors[i]); }
    std::printf("],\"level\":[");
    for (size_t i = 0; i < level.size(); ++i)
        std::printf("%s[%d,%f,%f]", i ? "," : "", level[i].type ? 8 : 1, level[i].x, level[i].y);
    std::printf("],\"items\":[");
    for (size_t i = 0; i < out.items.size(); ++i) {
        auto& t = out.items[i];
        std::printf("%s[%d,%f,%f,%f,%f,%f,%d,%d,%d,%d]", i ? "," : "", t.id, t.x, t.y, t.rot, t.sx, t.sy,
                    t.flipY ? 1 : 0, t.channel, t.zlayer, t.zorder);
    }
    std::printf("]}\n");
}

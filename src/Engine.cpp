#include "Engine.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

namespace engine {
namespace {
    constexpr float CELL = 30.f, GROUND = 90.f;
    // Capas Z de GD
    constexpr int B4 = -3, B3 = -1, B2 = 1, B1 = 3, T1 = 5;

    Tint mix(Tint a, Tint b, float t) {
        auto f = [&](int x, int y) { return static_cast<int>(x + (y - x) * t + .5f); };
        return { f(a.r, b.r), f(a.g, b.g), f(a.b, b.b) };
    }
    float luma(Tint c) { return .299f * c.r + .587f * c.g + .114f * c.b; }

    using Grid = std::pair<int, int>;
    Grid gridOf(float x, float y) {
        return { static_cast<int>(std::floor(x / CELL)), static_cast<int>(std::floor((y - GROUND) / CELL)) };
    }

    struct Ctx {
        Spec const& base;
        std::mt19937 rng;
        std::set<Grid> solids, occupied;
        std::vector<Item> detail, extra; // detail = bloques (prioridad), extra = ambiente
        Style spec;

        float rand() { return std::uniform_real_distribution<float>(0.f, 1.f)(rng); }
        float range(float a, float b) { return a + (b - a) * rand(); }
        int choose(std::vector<int> const& v) { return v[rng() % v.size()]; }

        void add(std::vector<Item>& to, int id, float x, float y, int ch, int zl, int zo,
                 float rot = 0, float sx = 1, float sy = 1, bool flip = false) {
            to.push_back({ id, x, y, rot, sx, sy, flip, ch, zl, zo });
        }

        // hueco libre de gameplay alrededor, para no estorbar la lectura
        bool clear(float x, float y, int radius) const {
            auto g = gridOf(x, y);
            for (int i = -radius; i <= radius; ++i)
                for (int j = -radius; j <= radius; ++j)
                    if (occupied.count({ g.first + i, g.second + j })) return false;
            return true;
        }

        // Linea en un lado de una caja (0 arriba, 1 derecha, 2 abajo, 3 izquierda)
        void edge(Cell const& c, int side, int ch, float inset, float thick, int zo) {
            static constexpr float dx[] = { 0, 1, 0, -1 }, dy[] = { 1, 0, -1, 0 };
            float half = (side % 2 ? c.w : c.h) / 2 - inset - .8f * thick;
            float len = (side % 2 ? c.h : c.w) / CELL;
            add(detail, 468, c.x + dx[side] * half, c.y + dy[side] * half, ch, T1, zo,
                side * 90.f, len, thick);
        }

        void block(Cell const& c, int open) {
            auto g = gridOf(c.x, c.y);
            bool full = c.w > 28 && c.w < 32 && c.h > 28 && c.h < 32;
            if (full) {
                bool inner = open == 0;
                // interior mas oscuro: da volumen a las estructuras grandes
                add(detail, 211, c.x, c.y, inner ? SHADE : FILL, T1, 4);
                bool sparse = !inner || (g.first + g.second) % 2 == 0;
                if (spec.block == "bevel" && !inner) add(detail, 259, c.x, c.y, DETAIL, T1, 5, 0, .8f, .8f);
                else if (spec.block == "bricks" && sparse) add(detail, 233, c.x, c.y, inner ? FILL : SHADE, T1, 5, 0, .9f, .9f);
                else if (spec.block == "frame" && sparse) add(detail, 496, c.x, c.y, inner ? FILL : ACCENT, T1, 5, 0, .45f, .45f);
                else if (spec.block == "stripes") {
                    add(detail, 468, c.x - 5, c.y + 5, inner ? FILL : SHADE, T1, 5, -45, .65f, 2.5f);
                    add(detail, 468, c.x + 5, c.y - 5, inner ? FILL : SHADE, T1, 5, -45, .65f, 2.5f);
                }
                else if (spec.block == "dots" && sparse) add(detail, 1764, c.x, c.y, inner ? FILL : ACCENT, T1, 5);
                else if (spec.block == "panels" && sparse) add(detail, 211, c.x, c.y, inner ? FILL : SHADE, T1, 5, 0, .6f, .6f);
                else if (spec.block == "bevel" && sparse) add(detail, 496, c.x, c.y, DETAIL, T1, 5, 0, .4f, .4f);
            }
            for (int side = 0; side < 4; ++side) {
                if (!(open & (1 << side))) continue;
                edge(c, side, LINE, 0.f, spec.line == "thick" ? 2.4f : 1.1f, 9);
                if (spec.line == "double" && full) edge(c, side, ACCENT, 4.f, .8f, 8);
            }
        }

        // Halo redondo hecho con cuatro cuartos de degradado
        void halo(std::vector<Item>& to, float x, float y, float size, int ch, int zl) {
            float k = size / CELL, d = size / 2;
            add(to, 1012, x - d, y + d, ch, zl, 0, 0, k, k);
            add(to, 1012, x + d, y + d, ch, zl, 0, 90, k, k);
            add(to, 1012, x + d, y - d, ch, zl, 0, 180, k, k);
            add(to, 1012, x - d, y - d, ch, zl, 0, 270, k, k);
        }

        // Halo hacia fuera, con las esquinas rematadas
        void glow(Cell const& c, int open) {
            float ox = c.w / 2 + 10, oy = c.h / 2 + 10;
            if (open & 1) add(detail, 503, c.x, c.y + oy, GLOW, B2, 0, 0, c.w / CELL);
            if (open & 2) add(detail, 503, c.x + ox, c.y, GLOW, B2, 0, 90, c.h / CELL);
            if (open & 4) add(detail, 503, c.x, c.y - oy, GLOW, B2, 0, 180, c.w / CELL);
            if (open & 8) add(detail, 503, c.x - ox, c.y, GLOW, B2, 0, 270, c.h / CELL);
            if ((open & 9) == 9) add(detail, 504, c.x - ox, c.y + oy, GLOW, B2, 0, 0);
            if ((open & 3) == 3) add(detail, 504, c.x + ox, c.y + oy, GLOW, B2, 0, 90);
            if ((open & 6) == 6) add(detail, 504, c.x + ox, c.y - oy, GLOW, B2, 0, 180);
            if ((open & 12) == 12) add(detail, 504, c.x - ox, c.y - oy, GLOW, B2, 0, 270);
        }

        // Adorno apoyado sobre una superficie, en grupos irregulares
        void surface(float x, float top, int column) {
            auto const& s = spec.surface;
            if (s == "none") return;
            // ritmo: grupos y huecos en vez de lo mismo en cada bloque
            float wave = std::sin(column * .9f) + std::sin(column * .37f + 1.7f);
            if (wave < 1.2f - 2.6f * base.density) return;
            auto put = [&](int id, float half, float scale, float dx, int ch) {
                add(extra, id, x + dx, top + half * scale - 1, ch, B1, 2, 0, rand() < .5f ? -scale : scale, scale);
            };
            if (s == "grass") {
                for (int i = 0; i < 2; ++i)
                    put(choose({ 406, 414, 906 }), 7.f, range(.8f, 1.3f), i * 13.f - 7 + range(-3, 3), ACCENT);
            }
            else if (s == "bushes") put(choose({ 908, 909 }), 8.5f, range(.8f, 1.3f), range(-5, 5), ACCENT);
            else if (s == "crystals") put(choose({ 3086, 3088 }), 11.f, range(.5f, 1.f), range(-6, 6), rand() < .35f ? ACCENT : DETAIL);
            else if (s == "spikes") put(21, 6.5f, range(.6f, .75f), 0, MID);
            else if (s == "thorns") put(choose({ 123, 126 }), 12.f, range(.7f, 1.f), range(-5, 5), MID);
            else if (s == "water") add(extra, 157, x, top + 6, GLOW, B1, 1, 0, 1, .5f);
        }

        void ceiling(float x, float bottom, int column, int room) {
            auto const& s = spec.ceiling;
            if (s == "none" || room < 2 || rand() > .25f + .4f * base.density) return;
            float scale = range(.6f, 1.f);
            if (s == "chains") {
                scale = std::min(scale, (room - 1) * CELL / 70.f);
                add(extra, 41, x, bottom - 35 * scale, DETAIL, B1, 1, 0, scale, scale, true);
            }
            else if (s == "spikes") {
                for (int i = -1; i <= 1; ++i) {
                    float k = i ? .45f : .8f;
                    add(extra, 151, x + i * 8, bottom - 20 * k * scale, MID, B1, 1, 0, k * scale, k * scale, true);
                }
            }
            else if (s == "crystals") add(extra, 3086, x, bottom - 12 * scale, DETAIL, B1, 1, 0, scale, scale, true);
        }

        // Columnas finas desde una plataforma flotante hasta el suelo
        void support(Cell const& c) {
            if (spec.supports == "none") return;
            auto g = gridOf(c.x, c.y);
            if (g.first % 4 != 0 || g.second < 1) return;
            for (int j = 0; j < g.second; ++j)
                if (occupied.count({ g.first, j })) return;
            float length = c.y - c.h / 2 - GROUND;
            if (length <= 0 || length > 12 * CELL) return;
            if (spec.supports == "chains") {
                for (float y = c.y - c.h / 2 - 35; y > GROUND - 20; y -= 66)
                    add(extra, 41, c.x, y, DETAIL, B2, -2);
                return;
            }
            float mid = GROUND + length / 2;
            add(extra, 211, c.x, mid, MID, B2, -3, 0, .3f, length / CELL);
            add(extra, 468, c.x - 5, mid, LINE, B2, -2, 90, length / CELL, .8f);
            add(extra, 468, c.x + 5, mid, LINE, B2, -2, 90, length / CELL, .8f);
            add(extra, 211, c.x, GROUND + 4, MID, B2, -1, 0, .7f, .27f);
        }

        // Fondo: siluetas grandes con poco contraste para dar profundidad
        void backdrop(float minX, float maxX, float maxY) {
            auto const& s = spec.backdrop;
            if (s == "none") return;
            float tall = std::max(maxY - GROUND, 5 * CELL);
            int i = 0;
            for (float x = minX - 2 * CELL; x <= maxX + 2 * CELL; ++i) {
                float h = tall * range(.45f, 1.15f);
                if (s == "pillars") {
                    float w = range(.8f, 1.8f);
                    add(extra, 211, x, GROUND + h / 2, FAR, B4, 0, 0, w, h / CELL);
                    add(extra, 211, x, GROUND + h + 5, FAR, B4, 1, 0, w + .5f, .35f);
                    add(extra, 468, x, GROUND + h + 10, MID, B4, 2, 0, w + .5f, 2);
                    for (float y = GROUND + 45; y < GROUND + h - 30; y += 60)
                        add(extra, 496, x, y, MID, B4, 2, 0, .45f, .45f);
                    x += range(5, 8) * CELL;
                }
                else if (s == "city") {
                    float w = range(1.5f, 3.f);
                    add(extra, 211, x, GROUND + h / 2, i % 2 ? FAR : MID, B4, i % 2, 0, w, h / CELL);
                    for (float y = GROUND + 20; y < GROUND + h - 15; y += 24)
                        for (float dx = -w * 10; dx <= w * 10; dx += 20)
                            if (rand() < .18f) add(extra, 917, x + dx, y, rand() < .2f ? ACCENT : DETAIL, B3, 0);
                    x += w * CELL + range(0, 2) * CELL;
                }
                else if (s == "mountains") {
                    float k = range(1.8f, 3.2f);
                    add(extra, 18, x, GROUND + 20 * k, i % 2 ? FAR : MID, B4, i % 2, 0, k, k);
                    x += 64 * k * range(1.1f, 1.6f);
                }
                else if (s == "gears") {
                    float k = range(1.2f, 3.f), y = GROUND + h * range(.3f, 1.f);
                    add(extra, 211, x, (y + GROUND) / 2, FAR, B4, 0, 0, .4f, (y - GROUND) / CELL);
                    add(extra, 86, x, y, i % 2 ? FAR : MID, B4, 1, 0, k, k);
                    x += range(4, 7) * CELL;
                }
                else if (s == "rings") {
                    float k = range(1.f, 2.6f), y = GROUND + h * range(.4f, 1.f);
                    add(extra, 236, x, y, FAR, B4, 0, 0, k, k);
                    add(extra, 236, x, y, MID, B4, 1, 0, k * .6f, k * .6f);
                    x += range(4, 7) * CELL;
                }
                else if (s == "crystals") {
                    float k = range(2.f, 5.f);
                    add(extra, 3086, x, GROUND + 12 * k, i % 2 ? FAR : MID, B4, 0, range(-12, 12), k, k);
                    x += range(3, 6) * CELL;
                }
                else { // clouds
                    float k = range(1.2f, 2.4f);
                    add(extra, 129, x, GROUND + h * range(.3f, 1.1f), i % 2 ? FAR : MID, B4, 0, 0, k, k);
                    x += range(3, 6) * CELL;
                }
            }
        }

        // Deco aerea: detalle pequeño cerca, pieza grande de vez en cuando
        void air(float minX, float maxX, float maxY) {
            if (spec.air == "none") return;
            float top = maxY + 6 * CELL;
            for (float x = minX; x <= maxX; x += 2 * CELL) {
                if (rand() < .5f * base.density) {
                    float px = x + range(-20, 20), py = range(GROUND + 45, top);
                    if (clear(px, py, 1)) {
                        float k = range(.5f, 1.1f);
                        add(extra, rand() < .7f ? 1764 : 917, px, py, DETAIL, B2, 2, range(0, 45), k, k);
                    }
                }
            }
            for (float x = minX + 3 * CELL; x <= maxX; x += range(6, 10) * CELL) {
                for (int attempt = 0; attempt < 6; ++attempt) {
                    float y = range(GROUND + 75, top);
                    if (!clear(x, y, 2)) continue;
                    float k = range(.7f, 1.2f);
                    auto const& a = spec.air;
                    if (a == "clouds") add(extra, choose({ 129, 130, 131 }), x, y, MID, B2, -4, 0, k, k);
                    else if (a == "pulses") add(extra, choose({ 50, 51, 53 }), x, y, DETAIL, B2, 1, 0, k * .6f, k * .6f);
                    else if (a == "gears") add(extra, 87, x, y, MID, B2, -1, 0, k, k);
                    else if (a == "swirls") add(extra, 1058, x, y, MID, B2, -1, 0, k, k);
                    else {
                        // "rings" y "particles": rombo de luz
                        int id = a == "rings" ? 236 : 496;
                        add(extra, id, x, y, MID, B2, -1, 45, k * .5f, k * .5f);
                        add(extra, 1764, x, y, DETAIL, B2, 0);
                    }
                    halo(extra, x, y, 34 * k, GLOW, B3);
                    break;
                }
            }
        }
    };
}

Output generate(Spec const& spec, std::vector<Cell> const& targets,
                std::vector<Cell> const& all, unsigned seed, int limit) {
    Output out;
    Ctx ctx { spec, std::mt19937(seed), {}, {}, {}, {}, spec };

    // Jerarquia de color: fondo oscuro, bloques medios, bordes muy claros
    Tint bg = spec.bg;
    while (luma(bg) > 75) bg = mix(bg, { 0, 0, 0 }, .2f);
    Tint white { 255, 255, 255 }, black { 0, 0, 0 };
    out.colors[FILL] = mix(spec.primary, black, .45f);
    out.colors[SHADE] = mix(spec.primary, black, .68f);
    out.colors[LINE] = mix(spec.accent, white, .7f);
    out.colors[DETAIL] = mix(spec.primary, black, .15f);
    out.colors[ACCENT] = spec.accent;
    out.colors[GLOW] = spec.glowColor;
    out.colors[FAR] = mix(bg, spec.primary, .22f);
    out.colors[MID] = mix(bg, spec.primary, .48f);
    out.glowOpacity = .25f + .5f * spec.glow;
    out.background = bg;
    out.ground = mix(spec.primary, black, .6f);
    out.groundLine = out.colors[LINE];

    if (targets.empty()) return out;

    for (auto const& c : all) {
        ctx.occupied.insert(gridOf(c.x, c.y));
        if (c.type == 0) ctx.solids.insert(gridOf(c.x, c.y));
    }

    float minX = 1e9f, maxX = -1e9f, maxY = -1e9f;
    std::vector<Cell> sorted = targets;
    std::sort(sorted.begin(), sorted.end(), [](Cell const& a, Cell const& b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    });

    // Tramos: el primero es el estilo principal y luego las variaciones
    std::vector<Style> styles { spec };
    styles.insert(styles.end(), spec.sections.begin(), spec.sections.end());
    float start = sorted.front().x, length = sorted.back().x - start + 1;
    // cada tramo necesita al menos 40 bloques de largo para notarse
    int parts = std::clamp(static_cast<int>(length / (40 * CELL)), 1, static_cast<int>(styles.size()));
    float partLength = length / parts;

    for (auto const& c : sorted) {
        ctx.spec = styles[std::min(parts - 1, static_cast<int>((c.x - start) / partLength))];
        minX = std::min(minX, c.x); maxX = std::max(maxX, c.x); maxY = std::max(maxY, c.y);
        auto g = gridOf(c.x, c.y);
        if (c.type == 1) {
            // halo de color detras del pincho: se ve el peligro
            ctx.add(ctx.detail, 1011, c.x, c.y - 3, GLOW, B2, 1, 0, 1.2f, .9f);
            continue;
        }
        if (c.type != 0) continue;

        bool full = c.h > 28;
        // bits: 1 arriba, 2 derecha, 4 abajo, 8 izquierda
        int open = 15;
        if (full) {
            if (ctx.solids.count({ g.first, g.second + 1 })) open &= ~1;
            if (ctx.solids.count({ g.first + 1, g.second })) open &= ~2;
            if (ctx.solids.count({ g.first, g.second - 1 }) || g.second == 0) open &= ~4;
            if (ctx.solids.count({ g.first - 1, g.second })) open &= ~8;
        }
        ctx.block(c, open);
        if (spec.glow > .05f) ctx.glow(c, open);
        if ((open & 1) && !ctx.occupied.count({ g.first, g.second + 1 }))
            ctx.surface(c.x, c.y + c.h / 2, g.first);
        if ((open & 4)) {
            int room = 0;
            while (room < 6 && g.second - room - 1 >= 0 && !ctx.occupied.count({ g.first, g.second - room - 1 })) ++room;
            ctx.ceiling(c.x, c.y - c.h / 2, g.first, room);
            ctx.support(c);
        }
    }

    // Detalle en el suelo libre, aire y fondo de cada tramo
    auto styleAt = [&](float x) {
        return styles[std::clamp(static_cast<int>((x - start) / partLength), 0, parts - 1)];
    };
    for (int col = gridOf(minX, GROUND).first; col <= gridOf(maxX, GROUND).first; ++col) {
        if (ctx.occupied.count({ col, 0 })) continue;
        ctx.spec = styleAt(col * CELL + 15);
        if (col % 2 == 0) ctx.surface(col * CELL + 15, GROUND, col);
    }

    for (int i = 0; i < parts; ++i) {
        ctx.spec = styles[i];
        float from = start + i * partLength, to = i == parts - 1 ? maxX : from + partLength - CELL;
        ctx.air(from, to, maxY);
        ctx.backdrop(from, to, maxY);
    }

    // Si hay limite, primero los bloques y despues el ambiente
    out.items = std::move(ctx.detail);
    out.items.insert(out.items.end(), ctx.extra.begin(), ctx.extra.end());
    if (static_cast<int>(out.items.size()) > limit) out.items.resize(limit);
    return out;
}
}

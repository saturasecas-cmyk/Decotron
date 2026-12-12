#include "Deco.hpp"
#include <Geode/binding/ColorAction.hpp>
#include <Geode/binding/GJEffectManager.hpp>
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <unordered_set>

using namespace geode::prelude;

namespace deco {
namespace {
    constexpr float CELL = 30.f;
    // Claves del formato de objeto de GD
    constexpr int ID = 1, X = 2, Y = 3, ROT = 6, COLOR = 21, DETAIL = 22, ZLAYER = 24,
                  ZORDER = 25, EDITOR_LAYER = 20, LINKED = 108, NO_TOUCH = 121,
                  SCALE_X = 128, SCALE_Y = 129;

    std::vector<std::vector<Ref<GameObject>>> s_history;
    std::optional<Sample> s_sample;

    using Cell = std::pair<int, int>;
    Cell cellOf(CCPoint p) {
        return { static_cast<int>(std::floor(p.x / CELL)), static_cast<int>(std::floor(p.y / CELL)) };
    }

    // Bloques, pinchos y rampas "de verdad": la deco (atravesable) no cuenta
    bool isGameplay(GameObject* o) {
        if (o->m_isNoTouch) return false;
        auto t = o->m_objectType;
        return t == GameObjectType::Solid || t == GameObjectType::Hazard || t == GameObjectType::Slope;
    }

    bool inZone(std::optional<CCRect> const& zone, CCPoint p) {
        return !zone || zone->containsPoint(p);
    }

    std::vector<GameObject*> allObjects(LevelEditorLayer* editor) {
        std::vector<GameObject*> out;
        for (auto obj : CCArrayExt<GameObject*>(editor->m_objects)) out.push_back(obj);
        return out;
    }

    Fields parseFields(std::string const& str) {
        Fields out;
        auto parts = string::split(str, ",");
        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            auto key = numFromString<int>(parts[i]);
            if (key) out.push_back({ key.unwrap(), parts[i + 1] });
        }
        return out;
    }

    std::string field(Fields const& f, int key) {
        for (auto& [k, v] : f) if (k == key) return v;
        return "";
    }

    void setField(Fields& f, int key, std::string value) {
        for (auto& [k, v] : f) {
            if (k == key) { v = std::move(value); return; }
        }
        f.push_back({ key, std::move(value) });
    }

    float numField(Fields const& f, int key) {
        return numFromString<float>(field(f, key)).unwrapOr(0.f);
    }

    std::string join(Fields const& f) {
        std::string out;
        for (auto& [k, v] : f) {
            if (!out.empty()) out += ',';
            out += fmt::format("{},{}", k, v);
        }
        return out;
    }

    Fields fieldsOf(LevelEditorLayer* editor, GameObject* o) {
        auto f = parseFields(std::string(o->getSaveString(editor)));
        std::erase_if(f, [](auto const& p) { return p.first == LINKED; });
        return f;
    }

    // Las coordenadas guardadas no coinciden con las del editor: medimos el desfase
    CCPoint saveOffset(LevelEditorLayer* editor, GameObject* o) {
        auto f = fieldsOf(editor, o);
        return { o->getPositionX() - numField(f, X), o->getPositionY() - numField(f, Y) };
    }

    // Acumula objetos, evita duplicados y los crea de una vez
    struct Batch {
        LevelEditorLayer* editor;
        std::string data;
        std::set<std::tuple<std::string, int, int, int>> seen;
        int count = 0;
        int limit = static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-objects"));

        bool add(Fields const& f) {
            if (count >= limit) return false;
            auto key = std::make_tuple(
                field(f, ID), static_cast<int>(std::round(numField(f, X))),
                static_cast<int>(std::round(numField(f, Y))), static_cast<int>(numField(f, ROT))
            );
            if (!seen.insert(key).second) return false;
            data += join(f);
            data += ';';
            ++count;
            return true;
        }

        int commit() {
            if (!count) return 0;
            auto created = editor->createObjectsFromString(data, true, true);
            std::vector<Ref<GameObject>> refs;
            if (created) {
                for (auto obj : CCArrayExt<GameObject*>(created)) refs.emplace_back(obj);
            }
            int n = static_cast<int>(refs.size());
            s_history.push_back(std::move(refs));
            return n;
        }
    };

    std::set<Cell> solidCells(std::vector<GameObject*> const& objects) {
        std::set<Cell> out;
        for (auto o : objects) {
            if (isGameplay(o) && o->m_objectType != GameObjectType::Hazard) out.insert(cellOf(o->getPosition()));
        }
        return out;
    }

    // bits: 1 arriba, 2 derecha, 4 abajo, 8 izquierda
    int neighborMask(std::set<Cell> const& solids, Cell c) {
        int mask = 0;
        if (solids.count({ c.first, c.second + 1 })) mask |= 1;
        if (solids.count({ c.first + 1, c.second })) mask |= 2;
        if (solids.count({ c.first, c.second - 1 })) mask |= 4;
        if (solids.count({ c.first - 1, c.second })) mask |= 8;
        return mask;
    }

    void setChannel(LevelEditorLayer* editor, int id, ccColor3B color, bool blending) {
        auto action = editor->m_effectManager->getColorAction(id);
        if (!action) return;
        action->m_color = color;
        action->m_fromColor = color;
        action->m_toColor = color;
        action->m_blending = blending;
    }

    std::vector<int> fillIds(std::string const& f) {
        static std::map<std::string, int> const ids {
            { "black", 90 }, { "brick", 269 }, { "chipped", 263 }, { "pattern", 1142 },
            { "glass", 841 }, { "mech", 1100 }, { "cracked", 1869 }, { "wood", 1878 },
            { "squares", 1820 },
        };
        auto it = ids.find(f);
        return it == ids.end() ? std::vector<int>{} : std::vector<int>{ it->second };
    }

    std::vector<int> topIds(std::string const& t) {
        if (t == "grass") return { 752, 753, 754 };
        if (t == "crystal") return { 1461, 1462, 1463, 1464 };
        if (t == "rock") return { 1348, 1349, 1350, 1351 };
        if (t == "wavy") return { 62, 63, 64 };
        return {};
    }

    std::vector<int> airIds(std::string const& t) {
        if (t == "clouds") return { 129, 130, 131 };
        if (t == "pulses") return { 50, 51, 52, 53, 54 };
        if (t == "crystals") return { 1461, 1462, 1463, 1464 };
        if (t == "rocks") return { 1348, 1349, 1350, 1351 };
        if (t == "arrows") return { 1766, 1768 };
        return {};
    }
}

Theme parseTheme(matjson::Value const& v) {
    auto color = [&](char const* key) {
        ccColor3B c { 255, 255, 255 };
        if (auto arr = v[key].asArray(); arr && arr.unwrap().size() == 3) {
            auto& a = arr.unwrap();
            c.r = static_cast<GLubyte>(a[0].asInt().unwrapOr(255));
            c.g = static_cast<GLubyte>(a[1].asInt().unwrapOr(255));
            c.b = static_cast<GLubyte>(a[2].asInt().unwrapOr(255));
        }
        return c;
    };
    auto str = [&](char const* key) { return v[key].asString().unwrapOr("none"); };
    auto num = [&](char const* key, double d) { return static_cast<float>(v[key].asDouble().unwrapOr(d)); };

    Theme t;
    t.name = str("name");
    t.background = color("background");
    t.ground = color("ground");
    t.line = color("line");
    t.primary = color("primary");
    t.secondary = color("secondary");
    t.glow = color("glow");
    t.air = color("air");
    t.outline = str("outline");
    t.fill = str("fill");
    t.top = str("top");
    t.airType = str("airType");
    t.glowStrength = num("glowStrength", 0.6);
    t.airDensity = num("airDensity", 0.3);
    t.airScale = num("airScale", 1.0);
    t.pillars = v["pillars"].asBool().unwrapOr(false);
    return t;
}

std::string describeLayout(LevelEditorLayer* editor, std::optional<CCRect> const& zone) {
    int blocks = 0, hazards = 0, minY = 1 << 20, maxY = -(1 << 20), minX = 1 << 20, maxX = -(1 << 20);
    for (auto o : allObjects(editor)) {
        if (!isGameplay(o) || !inZone(zone, o->getPosition())) continue;
        o->m_objectType == GameObjectType::Hazard ? ++hazards : ++blocks;
        auto [x, y] = cellOf(o->getPosition());
        minX = std::min(minX, x); maxX = std::max(maxX, x);
        minY = std::min(minY, y); maxY = std::max(maxY, y);
    }
    if (!blocks && !hazards) return "empty area";
    return fmt::format(
        "{} blocks, {} hazards, {} cells long, {} cells tall, {}",
        blocks, hazards, maxX - minX + 1, maxY - minY + 1, zone ? "selected zone only" : "whole level"
    );
}

int applyTheme(LevelEditorLayer* editor, Theme const& theme, std::optional<CCRect> const& zone) {
    auto objects = allObjects(editor);
    std::vector<GameObject*> targets;
    for (auto o : objects) {
        if (isGameplay(o) && inZone(zone, o->getPosition())) targets.push_back(o);
    }
    if (targets.empty()) return 0;
    auto solids = solidCells(objects);
    auto offset = saveOffset(editor, targets.front());

    int base = static_cast<int>(Mod::get()->getSettingValue<int64_t>("first-channel"));
    int primary = base, secondary = base + 1, glow = base + 2, air = base + 3;
    setChannel(editor, primary, theme.primary, false);
    setChannel(editor, secondary, theme.secondary, false);
    setChannel(editor, glow, theme.glow, true);
    setChannel(editor, air, theme.air, true);
    // Fondo y suelo solo cambian si se decora el nivel entero
    if (!zone) {
        setChannel(editor, 1000, theme.background, false);
        setChannel(editor, 1001, theme.ground, false);
        setChannel(editor, 1002, theme.line, true);
    }

    Batch batch { editor };
    int layer = static_cast<int>(Mod::get()->getSettingValue<int64_t>("editor-layer"));
    auto put = [&](int id, CCPoint p, int channel, int zlayer, int zorder,
                   float rot = 0.f, float sx = 1.f, float sy = 1.f) {
        batch.add({
            { ID, numToString(id) },
            { X, numToString(p.x - offset.x) },
            { Y, numToString(p.y - offset.y) },
            { ROT, numToString(rot) },
            { COLOR, numToString(channel) },
            { DETAIL, numToString(channel) },
            { ZLAYER, numToString(zlayer) },
            { ZORDER, numToString(zorder) },
            { EDITOR_LAYER, numToString(layer) },
            { NO_TOUCH, "1" },
            { SCALE_X, numToString(sx) },
            { SCALE_Y, numToString(sy) },
        });
    };

    std::mt19937 rng(std::random_device{}());
    auto pickId = [&](std::vector<int> const& ids) { return ids[rng() % ids.size()]; };
    std::uniform_real_distribution<float> chance(0.f, 1.f);

    auto fills = fillIds(theme.fill);
    auto tops = topIds(theme.top);
    float glowDist = static_cast<float>(Mod::get()->getSettingValue<int64_t>("glow-offset"));
    std::map<int, float> highest; // columna -> altura del bloque mas alto

    for (auto o : targets) {
        auto p = o->getPosition();
        auto cell = cellOf(p);
        auto& high = highest.try_emplace(cell.first, p.y).first->second;
        high = std::max(high, p.y);
        if (o->m_objectType != GameObjectType::Solid) continue;

        int mask = neighborMask(solids, cell);
        if (!fills.empty()) put(pickId(fills), p, primary, 3, 10);

        // Bordes: un cuadrado de color aplastado, solo en las caras al aire
        struct Side { int bit; float dx, dy, rot; };
        for (auto s : { Side{1, 0, 1, 0}, Side{2, 1, 0, 90}, Side{4, 0, -1, 180}, Side{8, -1, 0, 270} }) {
            if (mask & s.bit) continue;
            if (theme.outline == "lines") {
                put(211, { p.x + s.dx * 14.f, p.y + s.dy * 14.f }, secondary, 5, 5, s.rot, 1.f, 0.08f);
            }
            if (theme.glowStrength > 0.05f && chance(rng) < theme.glowStrength) {
                put(503, { p.x + s.dx * glowDist, p.y + s.dy * glowDist }, glow, 1, 0, s.rot);
            }
        }
        if (!(mask & 1) && !tops.empty() && chance(rng) < 0.6f) {
            put(pickId(tops), { p.x, p.y + CELL * 0.75f }, secondary, 3, 0, 0.f, 0.6f, 0.6f);
        }
        if (theme.pillars && !(mask & 4) && cell.first % 3 == 0) {
            int steps = 0;
            for (float y = p.y - CELL; y >= 105.f && steps < 10; y -= CELL, ++steps) {
                if (solids.count(cellOf({ p.x, y }))) break;
                put(211, { p.x, y }, primary, 1, -5, 0.f, 0.25f, 1.f);
            }
        }
    }

    auto airs = airIds(theme.airType);
    if (!airs.empty()) {
        for (auto& [column, high] : highest) {
            if (column % 3 != 0 || chance(rng) >= theme.airDensity) continue;
            CCPoint p { column * CELL + 15.f, high + 90.f + chance(rng) * 120.f };
            float scale = theme.airScale * (0.7f + chance(rng) * 0.6f);
            put(pickId(airs), p, air, 1, -10, 0.f, scale, scale);
        }
    }

    return batch.commit();
}

Result<std::string> saveSample(LevelEditorLayer* editor) {
    auto selected = editor->m_editorUI->getSelectedObjects();
    if (!selected || selected->count() == 0) {
        return Err("Selecciona primero el trozo decorado que quieres copiar");
    }
    std::vector<GameObject*> gameplay, decoration;
    for (auto o : CCArrayExt<GameObject*>(selected)) {
        // triggers y demas quedan fuera
        if (isGameplay(o)) gameplay.push_back(o);
        else if (o->m_objectType == GameObjectType::Decoration || o->m_isNoTouch) decoration.push_back(o);
    }
    if (decoration.empty()) return Err("La seleccion no tiene decoracion");

    auto solids = solidCells(allObjects(editor));
    Sample sample;
    for (auto o : gameplay) {
        Anchor a;
        a.id = o->m_objectID;
        a.type = static_cast<int>(o->m_objectType);
        a.rotation = static_cast<int>(std::round(o->getRotation()));
        a.mask = neighborMask(solids, cellOf(o->getPosition()));
        a.x = o->getPositionX();
        sample.anchors.push_back(a);
        sample.ids.push_back(o->m_uniqueID);
    }

    float left = 1e9f, right = -1e9f, bottom = 1e9f;
    for (auto o : decoration) {
        left = std::min(left, o->getPositionX());
        right = std::max(right, o->getPositionX());
        bottom = std::min(bottom, o->getPositionY());
    }
    for (auto o : decoration) {
        auto f = fieldsOf(editor, o);
        sample.ids.push_back(o->m_uniqueID);
        sample.mosaic.push_back({ f, o->getPositionX() - left, o->getPositionY() - bottom });

        int best = -1;
        float bestDist = 1e18f;
        for (size_t i = 0; i < gameplay.size(); ++i) {
            float d = ccpDistanceSQ(o->getPosition(), gameplay[i]->getPosition());
            if (d < bestDist) { bestDist = d; best = static_cast<int>(i); }
        }
        if (best >= 0) {
            sample.anchors[best].pieces.push_back({
                f, o->getPositionX() - gameplay[best]->getPositionX(),
                o->getPositionY() - gameplay[best]->getPositionY()
            });
        }
    }
    sample.width = (std::floor((right - left) / CELL) + 1) * CELL;
    std::stable_sort(sample.anchors.begin(), sample.anchors.end(),
        [](Anchor const& a, Anchor const& b) { return a.x < b.x; });

    auto msg = fmt::format("Muestra guardada: {} decos sobre {} bloques", decoration.size(), gameplay.size());
    s_sample = std::move(sample);
    return Ok(msg);
}

Result<int> traceSample(LevelEditorLayer* editor, std::optional<CCRect> const& zone) {
    if (!s_sample) return Err("Primero guarda una muestra");
    if (s_sample->anchors.empty()) return Err("La muestra no tiene bloques: usa Mosaico");

    auto objects = allObjects(editor);
    auto solids = solidCells(objects);
    std::unordered_set<int> skip(s_sample->ids.begin(), s_sample->ids.end());
    Batch batch { editor };

    for (auto o : objects) {
        if (!isGameplay(o) || skip.count(o->m_uniqueID) || !inZone(zone, o->getPosition())) continue;
        int mask = neighborMask(solids, cellOf(o->getPosition()));
        int rot = static_cast<int>(std::round(o->getRotation()));

        // Elegimos los bloques de la muestra mas parecidos a este
        std::vector<Anchor const*> matches;
        int bestScore = 0;
        for (auto& a : s_sample->anchors) {
            if (a.type != static_cast<int>(o->m_objectType) || a.rotation != rot) continue;
            int score = 100 - 10 * std::popcount(static_cast<unsigned>(a.mask ^ mask))
                      + (a.id == o->m_objectID ? 5 : 0);
            if (score > bestScore) { bestScore = score; matches.clear(); }
            if (score == bestScore) matches.push_back(&a);
        }
        if (matches.empty()) continue;

        // Repite la secuencia de la muestra a lo largo del nivel
        int column = std::max(0, cellOf(o->getPosition()).first);
        auto anchor = matches[column % matches.size()];
        auto offset = saveOffset(editor, o);
        for (auto const& piece : anchor->pieces) {
            auto f = piece.fields;
            setField(f, X, numToString(o->getPositionX() + piece.dx - offset.x));
            setField(f, Y, numToString(o->getPositionY() + piece.dy - offset.y));
            batch.add(f);
        }
    }
    return Ok(batch.commit());
}

Result<int> mosaicSample(LevelEditorLayer* editor, CCRect const& zone) {
    if (!s_sample) return Err("Primero guarda una muestra");
    auto objects = allObjects(editor);
    if (objects.empty()) return Err("El nivel esta vacio");
    auto offset = saveOffset(editor, objects.front());

    // Alineado a la rejilla para que encaje igual que el original
    float startX = std::floor(zone.getMinX() / CELL) * CELL + 15.f;
    float startY = std::floor(zone.getMinY() / CELL) * CELL + 15.f;
    Batch batch { editor };
    for (float x = startX; x <= zone.getMaxX() && batch.count < batch.limit; x += s_sample->width) {
        for (auto const& piece : s_sample->mosaic) {
            if (x + piece.dx > zone.getMaxX()) continue;
            auto f = piece.fields;
            setField(f, X, numToString(x + piece.dx - offset.x));
            setField(f, Y, numToString(startY + piece.dy - offset.y));
            batch.add(f);
        }
    }
    return Ok(batch.commit());
}

int undo(LevelEditorLayer* editor) {
    if (s_history.empty()) return 0;
    editor->m_editorUI->deselectAll();
    std::unordered_set<GameObject*> alive;
    for (auto o : allObjects(editor)) alive.insert(o);
    int n = 0;
    for (auto& obj : s_history.back()) {
        if (!alive.count(obj.data())) continue;
        editor->removeObject(obj.data(), true);
        ++n;
    }
    s_history.pop_back();
    return n;
}

void reset() {
    s_history.clear(); // la muestra se conserva para copiar entre niveles
    if (s_sample) s_sample->ids.clear();
}
}

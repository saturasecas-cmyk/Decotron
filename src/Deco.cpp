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
    constexpr int ID = 1, X = 2, Y = 3, FLIP_Y = 5, NO_GLOW = 96, ROT = 6, COLOR = 21, DETAIL = 22, ZLAYER = 24,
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
        std::set<std::tuple<std::string, int, int, int, std::string, std::string>> seen;
        int count = 0;
        int limit = static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-objects"));

        bool add(Fields const& f) {
            if (count >= limit) return false;
            auto key = std::make_tuple(
                field(f, ID), static_cast<int>(std::round(numField(f, X))),
                static_cast<int>(std::round(numField(f, Y))), static_cast<int>(numField(f, ROT)),
                field(f, COLOR), field(f, SCALE_X)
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

    void setChannel(LevelEditorLayer* editor, int id, engine::Tint c, bool blending, float opacity = 1.f) {
        auto action = editor->m_effectManager->getColorAction(id);
        if (!action) return;
        ccColor3B color { static_cast<GLubyte>(c.r), static_cast<GLubyte>(c.g), static_cast<GLubyte>(c.b) };
        action->m_color = color;
        action->m_fromColor = color;
        action->m_toColor = color;
        action->m_blending = blending;
        action->m_fromOpacity = opacity;
    }
}

engine::Spec parseTheme(matjson::Value const& v) {
    engine::Spec spec;
    auto style = [](matjson::Value const& from, engine::Style& out) {
        auto read = [&](char const* key, std::string& target) {
            target = from[key].asString().unwrapOr(std::string(target));
        };
        read("block", out.block);
        read("line", out.line);
        read("surface", out.surface);
        read("ceiling", out.ceiling);
        read("backdrop", out.backdrop);
        read("air", out.air);
        read("supports", out.supports);
    };
    auto color = [&](char const* key, engine::Tint& out) {
        auto arr = v[key].asArray();
        if (!arr || arr.unwrap().size() != 3) return;
        auto& a = arr.unwrap();
        out.r = static_cast<int>(a[0].asInt().unwrapOr(out.r));
        out.g = static_cast<int>(a[1].asInt().unwrapOr(out.g));
        out.b = static_cast<int>(a[2].asInt().unwrapOr(out.b));
    };

    style(v, spec);
    spec.name = v["name"].asString().unwrapOr("Tema");
    spec.glow = static_cast<float>(v["glow"].asDouble().unwrapOr(0.7));
    spec.density = static_cast<float>(v["density"].asDouble().unwrapOr(0.6));
    color("background", spec.bg);
    color("primary", spec.primary);
    color("accent", spec.accent);
    color("glowColor", spec.glowColor);
    if (auto sections = v["sections"].asArray()) {
        for (auto const& item : sections.unwrap()) {
            engine::Style extra = spec;
            style(item, extra);
            spec.sections.push_back(extra);
        }
    }
    return spec;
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

int applyTheme(LevelEditorLayer* editor, engine::Spec const& theme, std::optional<CCRect> const& zone) {
    std::vector<engine::Cell> all, targets;
    GameObject* reference = nullptr;
    for (auto o : allObjects(editor)) {
        if (!isGameplay(o)) continue;
        auto rect = o->getObjectRect();
        int type = o->m_objectType == GameObjectType::Hazard ? 1
                 : o->m_objectType == GameObjectType::Slope ? 2 : 0;
        engine::Cell cell { o->getPositionX(), o->getPositionY(), rect.size.width, rect.size.height, type };
        all.push_back(cell);
        if (inZone(zone, o->getPosition())) {
            targets.push_back(cell);
            reference = o;
        }
    }
    if (targets.empty()) return 0;
    auto offset = saveOffset(editor, reference);

    Batch batch { editor };
    auto out = engine::generate(theme, targets, all, std::random_device{}(), batch.limit);

    int base = static_cast<int>(Mod::get()->getSettingValue<int64_t>("first-channel"));
    for (int i = 0; i < engine::CHANNELS; ++i) {
        bool glow = i == engine::GLOW;
        setChannel(editor, base + i, out.colors[i], glow, glow ? out.glowOpacity : 1.f);
    }
    // Fondo y suelo solo cambian si se decora el nivel entero
    if (!zone) {
        setChannel(editor, 1000, out.background, false);
        setChannel(editor, 1001, out.ground, false);
        setChannel(editor, 1002, out.groundLine, true);
    }

    int layer = static_cast<int>(Mod::get()->getSettingValue<int64_t>("editor-layer"));
    for (auto const& item : out.items) {
        int channel = base + item.channel;
        batch.add({
            { ID, numToString(item.id) },
            { X, numToString(item.x - offset.x) },
            { Y, numToString(item.y - offset.y) },
            { FLIP_Y, item.flipY ? "1" : "0" },
            { ROT, numToString(item.rot) },
            { COLOR, numToString(channel) },
            { DETAIL, numToString(channel) },
            { ZLAYER, numToString(item.zlayer) },
            { ZORDER, numToString(item.zorder) },
            { EDITOR_LAYER, numToString(layer) },
            { NO_GLOW, "1" },
            { NO_TOUCH, "1" },
            { SCALE_X, numToString(item.sx) },
            { SCALE_Y, numToString(item.sy) },
        });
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

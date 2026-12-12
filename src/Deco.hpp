#pragma once
#include <Geode/Geode.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace deco {
    using Fields = std::vector<std::pair<int, std::string>>;

    struct Theme {
        std::string name;
        cocos2d::ccColor3B background, ground, line, primary, secondary, glow, air;
        std::string outline, fill, top, airType;
        float glowStrength = 0.f, airDensity = 0.f, airScale = 1.f;
        bool pillars = false;
    };

    // Objeto de una muestra de deco, guardado respecto a su bloque mas cercano
    struct Piece {
        Fields fields;
        float dx = 0, dy = 0;
    };
    struct Anchor {
        int id = 0, mask = 0, type = 0, rotation = 0;
        float x = 0;
        std::vector<Piece> pieces;
    };
    struct Sample {
        std::vector<Anchor> anchors;
        std::vector<Piece> mosaic; // dx/dy respecto a la esquina inferior izquierda
        float width = 0;
        std::vector<int> ids;      // uniqueID de los objetos de la muestra
    };

    Theme parseTheme(matjson::Value const& v);
    std::string describeLayout(LevelEditorLayer* editor, std::optional<cocos2d::CCRect> const& zone);

    // Todas devuelven cuantos objetos han puesto. zone vacia = nivel entero
    int applyTheme(LevelEditorLayer* editor, Theme const& theme, std::optional<cocos2d::CCRect> const& zone);
    geode::Result<std::string> saveSample(LevelEditorLayer* editor);
    geode::Result<int> traceSample(LevelEditorLayer* editor, std::optional<cocos2d::CCRect> const& zone);
    geode::Result<int> mosaicSample(LevelEditorLayer* editor, cocos2d::CCRect const& zone);

    int undo(LevelEditorLayer* editor);
    void reset();
}

#pragma once
// Motor de decoracion: solo C++ estandar, para poder probarlo fuera del juego.
#include <string>
#include <vector>

namespace engine {
    struct Cell {            // objeto de gameplay, en coordenadas del editor
        float x, y, w, h;
        int type;            // 0 solido, 1 peligro, 2 rampa
    };

    struct Tint { int r, g, b; };

    enum Channel { FILL, SHADE, LINE, ACCENT, GLOW, FAR, MID, DETAIL, CHANNELS };

    struct Item {
        int id;
        float x, y, rot, sx, sy;
        bool flipY;
        int channel, zlayer, zorder;
    };

    // Diseño de un tramo del nivel (la paleta es comun para que sea coherente)
    struct Style {
        std::string block = "bevel";     // bevel bricks frame stripes dots flat panels
        std::string line = "double";     // thin thick double
        std::string surface = "none";    // grass bushes crystals spikes thorns water none
        std::string ceiling = "none";    // chains spikes crystals none
        std::string backdrop = "pillars";// pillars city mountains gears rings crystals clouds none
        std::string air = "particles";   // particles clouds pulses gears rings swirls none
        std::string supports = "none";   // beams chains none
    };

    struct Spec : Style {
        std::string name = "Tema";
        std::vector<Style> sections;     // variaciones para los tramos siguientes
        float glow = 0.7f, density = 0.6f;
        Tint bg { 15, 12, 40 }, primary { 70, 50, 160 }, accent { 0, 220, 255 }, glowColor { 90, 160, 255 };
    };

    struct Output {
        std::vector<Item> items;
        Tint colors[CHANNELS];
        float glowOpacity = 0.6f;
        Tint background, ground, groundLine;
    };

    // targets: lo que se decora. all: todo el gameplay (para saber que caras estan al aire)
    Output generate(Spec const& spec, std::vector<Cell> const& targets,
                    std::vector<Cell> const& all, unsigned seed, int limit);
}

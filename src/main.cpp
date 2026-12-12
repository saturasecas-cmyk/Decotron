#include "Deco.hpp"
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

using namespace geode::prelude;

namespace {
    // Se recuerda mientras el juego este abierto
    std::string s_prompt;
    bool s_wholeLevel = false;
    int s_mode = 0; // 0 IA, 1 Calcar, 2 Mosaico
    std::optional<CCPoint> s_markA, s_markB;
    char const* const MODES[] = { "Modo: IA", "Modo: Calcar", "Modo: Mosaico" };

    void notify(std::string const& text, NotificationIcon icon = NotificationIcon::Info) {
        Notification::create(text, icon, 3.f)->show();
    }
}

class DecoPopup : public geode::Popup {
    LevelEditorLayer* m_editor = nullptr;
    TextInput* m_input = nullptr;
    ButtonSprite* m_area = nullptr;
    ButtonSprite* m_modeSprite = nullptr;
    CCLabelBMFont* m_status = nullptr;
    async::TaskHolder<web::WebResponse> m_request;
    bool m_busy = false;

    CCMenuItemSpriteExtra* button(ButtonSprite* sprite, CCPoint pos, geode::Function<void()> action) {
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [action = std::move(action)](auto) mutable { action(); });
        m_buttonMenu->addChildAtPosition(item, Anchor::BottomLeft, pos);
        return item;
    }

    static ButtonSprite* sprite(char const* text) {
        auto s = ButtonSprite::create(text, "bigFont.fnt", "GJ_button_01.png");
        s->setScale(.6f);
        return s;
    }

    void status(std::string const& text) {
        m_status->setString(text.c_str());
        m_status->limitLabelWidth(390.f, .5f, .1f);
    }

    // Zona: entre las marcas A y B, o alrededor de lo seleccionado
    std::optional<CCRect> markedZone() {
        float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
        auto grow = [&](CCPoint p) {
            minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
        };
        if (s_markA && s_markB) {
            grow(*s_markA);
            grow(*s_markB);
        }
        else {
            auto selected = m_editor->m_editorUI->getSelectedObjects();
            if (!selected || selected->count() == 0) return std::nullopt;
            for (auto o : CCArrayExt<GameObject*>(selected)) grow(o->getPosition());
        }
        return CCRect { minX - 15.f, minY - 15.f, maxX - minX + 30.f, maxY - minY + 30.f };
    }

    void mark(std::optional<CCPoint>& target, char const* name) {
        auto center = CCDirector::get()->getWinSize() / 2;
        target = m_editor->m_objectLayer->convertToNodeSpace({ center.width, center.height });
        status(fmt::format("Esquina {} marcada en el centro de la pantalla", name));
    }

    void generate() {
        if (m_busy) return;
        s_prompt = m_input->getString();

        std::optional<CCRect> zone;
        if (!s_wholeLevel) {
            zone = markedZone();
            if (!zone) return status("Marca A y B, o selecciona objetos de la zona");
        }

        if (s_mode == 1) {
            auto res = deco::traceSample(m_editor, zone);
            if (!res) return status(res.unwrapErr());
            return status(fmt::format("Calcado: {} objetos", res.unwrap()));
        }
        if (s_mode == 2) {
            if (!zone) return status("El mosaico necesita una zona marcada");
            auto res = deco::mosaicSample(m_editor, *zone);
            if (!res) return status(res.unwrapErr());
            return status(fmt::format("Mosaico: {} objetos", res.unwrap()));
        }

        if (s_prompt.empty()) return status("Escribe como quieres la decoracion");
        auto key = Mod::get()->getSettingValue<std::string>("access-key");
        if (key.empty()) return status("Pon tu clave en los ajustes del mod");

        auto body = matjson::makeObject({
            { "prompt", s_prompt },
            { "layout", deco::describeLayout(m_editor, zone) },
        });
        auto request = web::WebRequest();
        request.header("X-Decotron-Key", key);
        request.bodyJSON(body);
        request.timeout(asp::Duration::fromSecs(60));

        m_busy = true;
        status("Pensando...");
        m_request.spawn(
            request.post(Mod::get()->getSettingValue<std::string>("server-url") + "/decorate"),
            [this, zone](web::WebResponse res) {
                m_busy = false;
                auto data = res.json().unwrapOr(matjson::Value());
                if (!res.ok() || !data.contains("theme")) {
                    return status(data["error"].asString().unwrapOr(
                        fmt::format("Error de conexion ({})", res.code())));
                }
                auto theme = deco::parseTheme(data["theme"]);
                int n = deco::applyTheme(m_editor, theme, zone);
                if (!n) return status("No hay bloques que decorar ahi");
                status(fmt::format("{}: {} objetos", theme.name, n));
            }
        );
    }

    bool init(LevelEditorLayer* editor) {
        if (!Popup::init(420.f, 250.f)) return false;
        m_editor = editor;
        this->setTitle("Decotron");

        m_input = TextInput::create(380.f, "Describe la decoracion...", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setFilter(getCommonFilterAllowedChars(CommonFilter::Text) + " ");
        m_input->setMaxCharCount(200);
        m_input->setString(s_prompt);
        m_mainLayer->addChildAtPosition(m_input, Anchor::BottomLeft, { 210.f, 195.f });

        m_area = sprite(s_wholeLevel ? "Todo el nivel" : "Solo zona");
        button(m_area, { 85.f, 150.f }, [this] {
            s_wholeLevel = !s_wholeLevel;
            m_area->setString(s_wholeLevel ? "Todo el nivel" : "Solo zona");
        });
        button(sprite("Marcar A"), { 210.f, 150.f }, [this] { mark(s_markA, "A"); });
        button(sprite("Marcar B"), { 315.f, 150.f }, [this] { mark(s_markB, "B"); });

        m_modeSprite = sprite(MODES[s_mode]);
        button(m_modeSprite, { 85.f, 110.f }, [this] {
            s_mode = (s_mode + 1) % 3;
            m_modeSprite->setString(MODES[s_mode]);
        });
        button(sprite("Copiar deco"), { 210.f, 110.f }, [this] {
            auto res = deco::saveSample(m_editor);
            status(res ? res.unwrap() : res.unwrapErr());
        });
        button(sprite("Borrar marcas"), { 335.f, 110.f }, [this] {
            s_markA.reset();
            s_markB.reset();
            status("Marcas borradas: se usara la seleccion");
        });

        button(sprite("Generar"), { 150.f, 65.f }, [this] { generate(); });
        button(sprite("Deshacer"), { 270.f, 65.f }, [this] {
            status(fmt::format("Borrados {} objetos", deco::undo(m_editor)));
        });

        m_status = CCLabelBMFont::create(" ", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_status, Anchor::BottomLeft, { 210.f, 25.f });
        status(s_markA && s_markB ? "Zona marcada con A y B" : "Selecciona una zona o marca A y B");
        return true;
    }

public:
    static DecoPopup* create(LevelEditorLayer* editor) {
        auto popup = new DecoPopup();
        if (popup->init(editor)) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }
};

class $modify(DecotronEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editor) {
        if (!EditorUI::init(editor)) return false;
        deco::reset();
        s_markA.reset();
        s_markB.reset();

        auto spr = ButtonSprite::create("IA", "bigFont.fnt", "GJ_button_02.png");
        spr->setScale(.6f);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [editor](auto) {
            DecoPopup::create(editor)->show();
        });
        auto menu = CCMenu::create();
        menu->setID("menu"_spr);
        menu->setPosition({ 75.f, CCDirector::get()->getWinSize().height - 65.f });
        menu->addChild(item);
        this->addChild(menu, 10);
        return true;
    }
};

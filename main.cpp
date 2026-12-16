// UIEnhancements for Quest 1.40.8 - based on UIEnhancements by zjavierf (MIT).
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "scotland2/shared/loader.hpp"
#include "paper2_scotland2/shared/logger.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "custom-types/shared/register.hpp"
#include "bsml/shared/BSML.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/Helpers/utilities.hpp"

#include "GlobalNamespace/MainMenuViewController.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "HMUI/ImageView.hpp"
#include "HMUI/ViewController.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/Sprite.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"

using namespace UnityEngine;

static modloader::ModInfo modInfo{MOD_ID, VERSION, 0};
static constexpr auto logger = Paper::ConstLoggerContext("UIEnhancements");

// ---- config ----
static const char* cfgDir = "/sdcard/ModData/com.beatgames.beatsaber/Configs";
static const char* cfgFile = "/sdcard/ModData/com.beatgames.beatsaber/Configs/UIEnhancements.txt";

struct MenuTarget { const char* key; const char* label; const char* vcName; const char* childName; };
static const std::vector<MenuTarget> targets = {
    {"MainMenu", "Main Menu", "MainMenuViewController", nullptr},
    {"SongList", "Song List", "LevelCollectionViewController", "LevelCollectionTableView"},
    {"GameplaySettings", "Gameplay Settings", "GameplaySetupViewController", nullptr},
    {"LevelSelection", "Level Selection", "LevelSelectionNavigationController", nullptr},
    {"Leaderboard", "Leaderboard", "PlatformLeaderboardViewController", nullptr},
    {"PlayerOptions", "Player Options", "PlayerOptionsViewController", nullptr},
    {"Settings", "Settings", "SettingsNavigationController", nullptr},
    {"Options", "Options", "OptionsViewController", nullptr},
    {"Mods", "Mods Menu", "MenuButtonsViewController", nullptr},
};

static std::map<std::string, float> cfg = {
    {"bgR", 0.05f}, {"bgG", 0.05f}, {"bgB", 0.08f}, {"bgAlpha", 0.6f},
    {"borderR", 0.2f}, {"borderG", 0.6f}, {"borderB", 1.0f}, {"borderAlpha", 0.8f}, {"borderWidth", 0.6f},
    {"hideSolo", 0}, {"hideOnline", 0}, {"hideCampaign", 0}, {"hideParty", 0}, {"hideEditor", 0},
    {"hideQuit", 0}, {"hideOptions", 0}, {"hideHowToPlay", 0}, {"hideAds", 0},
};
static bool On(const std::string& key) { return cfg[key] != 0; }

static void InitDefaults() {
    for (auto& t : targets) cfg["show" + std::string(t.key)] = 1;
}
static void SaveCfg() {
    std::error_code ec;
    std::filesystem::create_directories(cfgDir, ec);
    std::ofstream out(cfgFile, std::ios::trunc);
    for (auto& [k, v] : cfg) out << k << ' ' << v << '\n';
}
static void LoadCfg() {
    InitDefaults();
    std::ifstream in(cfgFile);
    if (!in) { SaveCfg(); return; }
    std::string k; float v;
    while (in >> k >> v) if (cfg.contains(k)) cfg[k] = v;
}
static Color Col(const std::string& base, const std::string& alphaKey) {
    return Color(cfg[base + "R"], cfg[base + "G"], cfg[base + "B"], cfg[alphaKey]);
}

// ---- panels ----
struct Panel {
    UnityW<GameObject> container;
    UnityW<HMUI::ImageView> border, fill;
    UnityW<Transform> parent;
};
static std::map<std::string, Panel> panels;
static bool styleDirty = true;

static UnityW<Material> uiMaterial;

static HMUI::ImageView* MakeImage(Transform* parent, const char* name, float inset) {
    auto go = GameObject::New_ctor(name);
    auto rect = go->AddComponent<RectTransform*>();
    rect->SetParent(parent, false);
    rect->set_anchorMin(Vector2(0, 0));
    rect->set_anchorMax(Vector2(1, 1));
    rect->set_offsetMin(Vector2(-inset, -inset));
    rect->set_offsetMax(Vector2(inset, inset));
    auto image = go->AddComponent<HMUI::ImageView*>();
    image->set_sprite(BSML::Utilities::FindSpriteCached("RoundRect10"));
    image->set_type(UI::Image_Type::Sliced);
    image->set_raycastTarget(false);
    image->_gradient = false;
    image->_skew = 0;
    if (uiMaterial) image->set_material(uiMaterial);
    return image;
}

static void ApplyStyle(Panel& p) {
    if (p.fill) p.fill->set_color(Col("bg", "bgAlpha"));
    if (p.border) {
        p.border->set_color(Col("border", "borderAlpha"));
        auto rect = p.border->GetComponent<RectTransform*>();
        float w = cfg["borderWidth"];
        rect->set_offsetMin(Vector2(-w, -w));
        rect->set_offsetMax(Vector2(w, w));
    }
}

static void EnsurePanel(const MenuTarget& target, Transform* parent) {
    std::string key = target.key;
    auto& p = panels[key];
    if (p.container && p.parent && p.parent.ptr() == parent) return;
    if (p.container) Object::Destroy(p.container.ptr());

    p = Panel{};
    p.container = GameObject::New_ctor((std::string(target.key) + "Background").c_str());
    auto rect = p.container->AddComponent<RectTransform*>();
    rect->SetParent(parent, false);
    rect->set_anchorMin(Vector2(0, 0));
    rect->set_anchorMax(Vector2(1, 1));
    rect->set_offsetMin(Vector2(0, 0));
    rect->set_offsetMax(Vector2(0, 0));
    p.border = MakeImage(rect, "Border", cfg["borderWidth"]);
    p.fill = MakeImage(rect, "Panel", 0);
    p.parent = parent;
    p.container->get_transform()->SetAsFirstSibling();
    ApplyStyle(p);
    logger.info("Created the {} background", target.key);
}

static void RemovePanel(const std::string& key) {
    auto it = panels.find(key);
    if (it == panels.end()) return;
    if (it->second.container) Object::Destroy(it->second.container.ptr());
    panels.erase(it);
}

static void ScanMenus() {
    auto vcs = Resources::FindObjectsOfTypeAll<HMUI::ViewController*>();
    for (auto& target : targets) {
        std::string key = target.key;
        if (!On("show" + key)) { RemovePanel(key); continue; }
        for (auto vc : vcs) {
            if (!vc || static_cast<std::string>(vc->get_name()) != target.vcName) continue;
            Transform* parent = vc->get_transform();
            if (target.childName) {
                auto child = parent->Find(target.childName);
                if (child) parent = child;
            }
            EnsurePanel(target, parent);
            break;
        }
    }
    if (styleDirty) {
        for (auto& [k, p] : panels) ApplyStyle(p);
        styleDirty = false;
    }
}

// ---- main menu buttons ----
static void ApplyButtonVisibility(GlobalNamespace::MainMenuViewController* menu) {
    if (!menu) return;
    auto set = [](UnityW<UI::Button> button, bool hidden) {
        if (button) button->get_gameObject()->SetActive(!hidden);
    };
    set(menu->_soloButton, On("hideSolo"));
    set(menu->_multiplayerButton, On("hideOnline"));
    set(menu->_campaignButton, On("hideCampaign"));
    set(menu->_partyButton, On("hideParty"));
    set(menu->_beatmapEditorButton, On("hideEditor"));
    set(menu->_quitButton, On("hideQuit"));
    set(menu->_optionsButton, On("hideOptions"));
    set(menu->_howToPlayButton, On("hideHowToPlay"));
    if (menu->_musicPackPromoBanner) menu->_musicPackPromoBanner->get_gameObject()->SetActive(!On("hideAds"));
}

static void RefreshButtons() {
    for (auto menu : Resources::FindObjectsOfTypeAll<GlobalNamespace::MainMenuViewController*>())
        if (menu) ApplyButtonVisibility(menu);
}

MAKE_HOOK_MATCH(MainMenuDidActivate, &GlobalNamespace::MainMenuViewController::DidActivate, void,
                GlobalNamespace::MainMenuViewController* self, bool firstActivation, bool addedToHierarchy, bool screenSystemEnabling) {
    MainMenuDidActivate(self, firstActivation, addedToHierarchy, screenSystemEnabling);
    try {
        ApplyButtonVisibility(self);
    } catch (...) {
        logger.error("Could not change the main menu buttons");
    }
}

MAKE_HOOK_MATCH(ControllerUpdate, &GlobalNamespace::VRController::Update, void, GlobalNamespace::VRController* self) {
    ControllerUpdate(self);
    if (self->get_node().value__ != UnityEngine::XR::XRNode::RightHand.value__) return;
    static bool failed = false;
    static int frame = 0;
    if (failed) return;
    try {
        frame++;
        if (frame < 600 || frame % 45 != 0) return;  // wait for the menu, then look twice a second
        std::string scene = static_cast<std::string>(SceneManagement::SceneManager::GetActiveScene().get_name());
        if (scene.find("Menu") == std::string::npos) return;
        if (!uiMaterial) {
            for (auto m : Resources::FindObjectsOfTypeAll<Material*>())
                if (static_cast<std::string>(m->get_name()) == "UINoGlow") { uiMaterial = m; break; }
        }
        ScanMenus();
    } catch (...) {
        failed = true;
        logger.error("UIEnhancements failed and was turned off for this session");
    }
}

// ---- settings ----
static void Tog(Transform* p, StringW label, std::string key, bool buttons = false) {
    BSML::Lite::CreateToggle(p, label, On(key), [key, buttons](bool v) {
        cfg[key] = v ? 1 : 0; SaveCfg();
        if (buttons) RefreshButtons();
    });
}
static void Pick(Transform* p, StringW label, std::string base) {
    BSML::Lite::CreateColorPicker(p, label, Color(cfg[base + "R"], cfg[base + "G"], cfg[base + "B"], 1), [base](Color c) {
        cfg[base + "R"] = c.r; cfg[base + "G"] = c.g; cfg[base + "B"] = c.b; styleDirty = true; SaveCfg();
    });
}
static void Sld(Transform* p, StringW label, std::string key, float step, float lo, float hi) {
    BSML::Lite::CreateSliderSetting(p, label, step, cfg[key], lo, hi, [key](float v) { cfg[key] = v; styleDirty = true; SaveCfg(); });
}

static void SettingsActivated(HMUI::ViewController* self, bool firstActivation, bool, bool) {
    if (!firstActivation) return;
    auto box = BSML::Lite::CreateScrollableSettingsContainer(self->get_transform());
    Transform* p = box->get_transform().ptr();

    BSML::Lite::CreateText(p, "Backgrounds (shown behind these menus)", 4.0f);
    for (auto& t : targets) Tog(p, t.label, "show" + std::string(t.key));
    Pick(p, "Background Color", "bg");
    Sld(p, "Background Opacity", "bgAlpha", 0.05f, 0, 1);
    Pick(p, "Border Color", "border");
    Sld(p, "Border Opacity", "borderAlpha", 0.05f, 0, 1);
    Sld(p, "Border Width", "borderWidth", 0.1f, 0, 3);

    BSML::Lite::CreateText(p, "Hide Main Menu Buttons", 4.0f);
    Tog(p, "Hide Solo", "hideSolo", true); Tog(p, "Hide Online", "hideOnline", true);
    Tog(p, "Hide Campaign", "hideCampaign", true); Tog(p, "Hide Party", "hideParty", true);
    Tog(p, "Hide Editor", "hideEditor", true); Tog(p, "Hide Quit", "hideQuit", true);
    Tog(p, "Hide Options", "hideOptions", true); Tog(p, "Hide How To Play", "hideHowToPlay", true);
    Tog(p, "Hide Music Pack Ads", "hideAds", true);
}

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) {
    *info = modInfo.to_c();
    Paper::Logger::RegisterFileContextId(MOD_ID);
    LoadCfg();
}

extern "C" __attribute__((visibility("default"))) void late_load() {
    il2cpp_functions::Init();
    custom_types::Register::AutoRegister();
    BSML::Init();
    BSML::Register::RegisterSettingsMenu("UIEnhancements", SettingsActivated, false);
    INSTALL_HOOK(logger, MainMenuDidActivate);
    INSTALL_HOOK(logger, ControllerUpdate);
    logger.info("UIEnhancements ready");
}

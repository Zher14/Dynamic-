#include "dyn.hpp"
#include <Geode/modify/PauseLayer.hpp>

class DynamicPanel : public CCLayer {
protected:
    CCNode* m_pageModes = nullptr;
    CCNode* m_pageDelay = nullptr;
    CCNode* m_pageGeneral = nullptr;
    CCMenu* m_menu = nullptr;
    CCMenu* m_menuModes = nullptr;
    CCMenu* m_menuDelay = nullptr;
    CCMenu* m_menuGeneral = nullptr;
    CCLabelBMFont* m_header = nullptr;
    CCLabelBMFont* m_delayHeader = nullptr;
    CCLabelBMFont* m_delayModeLabel = nullptr;
    CCLabelBMFont* m_tapLabel = nullptr;
    CCLabelBMFont* m_unitLabel = nullptr;
    std::array<CCLabelBMFont*, dyn::Count> m_values{};
    std::array<CCLabelBMFont*, dyn::Count> m_delayValues{};
    std::array<CCMenuItemToggler*, dyn::Count> m_modeToggles{};
    bool m_editRelease = false;

    bool editingRelease() { return m_editRelease && !dyn::linkRelease(); }

    CCLabelBMFont* addLabel(CCNode* parent, char const* text, CCPoint pos, float scale, CCPoint anchor = {0.5f, 0.5f}) {
        auto l = CCLabelBMFont::create(text, "bigFont.fnt");
        l->setScale(scale);
        l->setAnchorPoint(anchor);
        l->setPosition(pos);
        parent->addChild(l);
        return l;
    }
    CCNode* makePage(CCMenu*& menu) {
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto node = CCNode::create();
        node->setPosition(win / 2);
        this->addChild(node, 5);
        menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setTouchPriority(-601);
        node->addChild(menu);
        return node;
    }
    void makeArrow(CCMenu* menu, bool right, int tag, SEL_MenuHandler cb, CCPoint pos) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        spr->setFlipX(right);
        spr->setScale(0.45f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setTag(tag);
        btn->setPosition(pos);
        menu->addChild(btn);
    }
    void makeButton(CCMenu* menu, char const* text, int tag, SEL_MenuHandler cb, CCPoint pos, int width = 60, float scale = 0.55f) {
        auto spr = ButtonSprite::create(text, width, true, "bigFont.fnt", "GJ_button_04.png", 28.f, scale);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setTag(tag);
        btn->setPosition(pos);
        menu->addChild(btn);
    }

    void buildShared() {
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto root = CCNode::create();
        root->setPosition(win / 2);
        this->addChild(root, 5);
        m_menu = CCMenu::create();
        m_menu->setPosition({0, 0});
        m_menu->setTouchPriority(-601);
        root->addChild(m_menu);

        addLabel(root, "Dynamic Click Saver", {0, 145}, 0.7f);

        char const* tabNames[3] = {"Modes", "Delay", "General"};
        for (int t = 0; t < 3; t++) {
            this->makeButton(m_menu, tabNames[t], t + 1, menu_selector(DynamicPanel::onTab),
                {-80.f + t * 80.f, 116}, 70, 0.6f);
        }

        auto okSpr = ButtonSprite::create("OK");
        auto okBtn = CCMenuItemSpriteExtra::create(okSpr, this, menu_selector(DynamicPanel::onClose));
        okBtn->setPosition({0, -145});
        m_menu->addChild(okBtn);
    }

    void buildModes() {
        m_pageModes = this->makePage(m_menuModes);
        m_header = addLabel(m_pageModes, "", {0, 80}, 0.4f);
        for (int m = 0; m < dyn::Count; m++) {
            int col = m % 2, row = m / 2;
            float cx = col == 0 ? -97.f : 97.f;
            float y = 50.f - row * 33.f;
            addLabel(m_pageModes, dyn::NAMES[m], {cx - 92, y}, 0.42f, {0.f, 0.5f});

            auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DynamicPanel::onToggle), 0.45f);
            t->setTag(100 + m);
            t->toggle(dyn::modeOn(m));
            t->setPosition({cx - 22, y});
            m_menuModes->addChild(t);
            m_modeToggles[m] = t;

            this->makeArrow(m_menuModes, false, m * 2, menu_selector(DynamicPanel::onArrow), {cx + 8, y});
            this->makeArrow(m_menuModes, true, m * 2 + 1, menu_selector(DynamicPanel::onArrow), {cx + 66, y});
            m_values[m] = addLabel(m_pageModes, "", {cx + 37, y}, 0.5f);
        }
        this->makeButton(m_menuModes, "All -", 0, menu_selector(DynamicPanel::onAll), {-110, -95});
        this->makeButton(m_menuModes, "All +", 1, menu_selector(DynamicPanel::onAll), {-40, -95});
        this->makeButton(m_menuModes, "Reset", 0, menu_selector(DynamicPanel::onReset), {60, -95});
    }

    void buildDelay() {
        m_pageDelay = this->makePage(m_menuDelay);
        m_delayHeader = addLabel(m_pageDelay, "", {0, 80}, 0.38f);
        for (int m = 0; m < dyn::Count; m++) {
            int col = m % 2, row = m / 2;
            float cx = col == 0 ? -97.f : 97.f;
            float y = 52.f - row * 30.f;
            addLabel(m_pageDelay, dyn::NAMES[m], {cx - 92, y}, 0.42f, {0.f, 0.5f});
            this->makeArrow(m_menuDelay, false, 200 + m * 2, menu_selector(DynamicPanel::onDelayArrow), {cx + 8, y});
            this->makeArrow(m_menuDelay, true, 200 + m * 2 + 1, menu_selector(DynamicPanel::onDelayArrow), {cx + 66, y});
            m_delayValues[m] = addLabel(m_pageDelay, "", {cx + 37, y}, 0.5f);
        }

        this->makeButton(m_menuDelay, "Delay mode", 0, menu_selector(DynamicPanel::onDelayMode), {-130, -66}, 100, 0.5f);
        m_delayModeLabel = addLabel(m_pageDelay, "", {-70, -66}, 0.42f, {0.f, 0.5f});
        this->makeButton(m_menuDelay, "Switch", 0, menu_selector(DynamicPanel::onEdit), {130, -66}, 60, 0.5f);

        auto link = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DynamicPanel::onToggle), 0.5f);
        link->setTag(300);
        link->toggle(dyn::linkRelease());
        link->setPosition({-185, -96});
        m_menuDelay->addChild(link);
        addLabel(m_pageDelay, "Link release to press", {-167, -96}, 0.32f, {0.f, 0.5f});

        addLabel(m_pageDelay, "Tap (ticks)", {-30, -96}, 0.38f, {0.f, 0.5f});
        this->makeArrow(m_menuDelay, false, 0, menu_selector(DynamicPanel::onTap), {75, -96});
        this->makeArrow(m_menuDelay, true, 1, menu_selector(DynamicPanel::onTap), {135, -96});
        m_tapLabel = addLabel(m_pageDelay, "", {105, -96}, 0.5f);
    }

    void buildGeneral() {
        m_pageGeneral = this->makePage(m_menuGeneral);
        for (int i = 0; i < dyn::OPT_COUNT; i++) {
            int col = i % 2, row = i / 2;
            float x = col == 0 ? -185.f : 10.f;
            float y = 78.f - row * 30.f;
            auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(DynamicPanel::onToggle), 0.55f);
            t->setTag(i);
            t->toggle(dyn::opt(dyn::OPTS[i].key));
            t->setPosition({x, y});
            m_menuGeneral->addChild(t);
            addLabel(m_pageGeneral, dyn::OPTS[i].label, {x + 18, y}, 0.34f, {0.f, 0.5f});
        }
        this->makeButton(m_menuGeneral, "Unit", 0, menu_selector(DynamicPanel::onUnit), {-60, -95});
        m_unitLabel = addLabel(m_pageGeneral, "", {-10, -95}, 0.42f, {0.f, 0.5f});
    }

    bool init() override {
        if (!CCLayer::init()) return false;
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);

        auto win = CCDirector::sharedDirector()->getWinSize();
        this->addChild(CCLayerColor::create({0, 0, 0, 150}));

        auto bg = CCScale9Sprite::create("GJ_square01.png");
        bg->setContentSize({400.f, 330.f});
        bg->setPosition(win / 2);
        this->addChild(bg);

        this->buildShared();
        this->buildModes();
        this->buildDelay();
        this->buildGeneral();

        this->refreshAll();
        this->showPage(1);
        return true;
    }

    void showPage(int p) {
        m_pageModes->setVisible(p == 1);
        m_pageDelay->setVisible(p == 2);
        m_pageGeneral->setVisible(p == 3);
        m_menuModes->setEnabled(p == 1);
        m_menuDelay->setEnabled(p == 2);
        m_menuGeneral->setEnabled(p == 3);
    }

    void refreshAll() {
        auto u = dyn::unit();
        bool rel = this->editingRelease();
        m_header->setString(fmt::format("Window per gamemode ({}, {})",
            u, dyn::superOn() ? "Super 1-20" : "Normal").c_str());
        m_delayHeader->setString(fmt::format("{} delay per gamemode ({})",
            rel ? "Release" : (dyn::linkRelease() ? "Press + release" : "Press"), u).c_str());
        m_delayModeLabel->setString(dyn::delayModeStr().c_str());
        m_tapLabel->setString(fmt::format("{}", dyn::tapLen()).c_str());
        m_unitLabel->setString(fmt::format("Current: {}", u).c_str());
        for (int m = 0; m < dyn::Count; m++) {
            m_values[m]->setString(fmt::format("{}", dyn::getCur(m)).c_str());
            m_delayValues[m]->setString(fmt::format("{}", dyn::delayOf(m, rel)).c_str());
        }
    }

    void onTab(CCObject* s) { this->showPage(static_cast<CCNode*>(s)->getTag()); }

    void onToggle(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        bool newValue = !t->isToggled();
        int tag = t->getTag();
        if (tag == 300) {
            Mod::get()->setSettingValue<bool>("link-release", newValue);
            this->refreshAll();
            return;
        }
        if (tag >= 100) {
            dyn::setModeOn(tag - 100, newValue);
            return;
        }
        Mod::get()->setSettingValue<bool>(dyn::OPTS[tag].key, newValue);
        if (std::string(dyn::OPTS[tag].key) == "super-dynamic") this->refreshAll();
    }
    void onUnit(CCObject*) {
        Mod::get()->setSettingValue<std::string>("unit", dyn::unit() == "Ticks" ? "Frames" : "Ticks");
        this->refreshAll();
    }
    void onArrow(CCObject* s) {
        int tag = static_cast<CCNode*>(s)->getTag();
        dyn::stepValue(tag / 2, (tag % 2) ? 1 : -1);
        this->refreshAll();
    }
    void onDelayArrow(CCObject* s) {
        int tag = static_cast<CCNode*>(s)->getTag() - 200;
        dyn::stepDelay(tag / 2, this->editingRelease(), (tag % 2) ? 1 : -1);
        this->refreshAll();
    }
    void onDelayMode(CCObject*) {
        int next = (dyn::delayMode() + 1) % 3;
        char const* names[3] = {"Off", "Saved only", "All clicks"};
        Mod::get()->setSettingValue<std::string>("delay-mode", names[next]);
        this->refreshAll();
    }
    void onEdit(CCObject*) {
        if (dyn::linkRelease()) {
            FLAlertLayer::create("Link is on",
                "Turn off <cy>Link release to press</c> to edit press and release delays separately.",
                "OK")->show();
            return;
        }
        m_editRelease = !m_editRelease;
        this->refreshAll();
    }
    void onTap(CCObject* s) {
        int dir = static_cast<CCNode*>(s)->getTag() == 1 ? 1 : -1;
        int v = std::clamp(dyn::tapLen() + dir, 1, 10);
        Mod::get()->setSettingValue<int64_t>("tap-length", (int64_t)v);
        this->refreshAll();
    }
    void onAll(CCObject* s) {
        int dir = static_cast<CCNode*>(s)->getTag() == 1 ? 1 : -1;
        for (int m = 0; m < dyn::Count; m++) dyn::stepValue(m, dir);
        this->refreshAll();
    }
    void onReset(CCObject*) {
        for (int m = 0; m < dyn::Count; m++) {
            dyn::set(m, false, 4.0);
            dyn::set(m, true, 4.0);
            dyn::setDelay(m, false, 0.0);
            dyn::setDelay(m, true, 0.0);
            dyn::setModeOn(m, true);
            m_modeToggles[m]->toggle(true);
        }
        this->refreshAll();
    }
    void onClose(CCObject*) { this->removeFromParentAndCleanup(true); }

public:
    void keyBackClicked() override { this->onClose(nullptr); }
    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -600, true);
    }
    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }

    static DynamicPanel* create() {
        auto ret = new DynamicPanel();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
    void show() {
        CCDirector::sharedDirector()->getRunningScene()->addChild(this, 10000);
    }
};

class $modify(DynPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!dyn::opt("show-ui")) return;

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        auto spr = ButtonSprite::create("Dynamic");
        spr->setScale(0.7f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(DynPauseLayer::onDynamic));
        btn->setPosition({70.f, 28.f});
        menu->addChild(btn);
        this->addChild(menu, 100);
    }
    void onDynamic(CCObject*) { DynamicPanel::create()->show(); }
};
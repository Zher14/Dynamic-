#include "dyn.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

class $modify(DynGameLayer, GJBaseGameLayer) {
    void dynRaw(bool down, bool p1) {
        dyn::inRaw = true;
        GJBaseGameLayer::handleButton(down, 1, p1);
        dyn::inRaw = false;
    }

    void dynFlush(bool p1) {
        auto& s = dyn::slots[p1 ? 0 : 1];
        while (!s.queue.empty()) {
            auto e = s.queue.front();
            s.queue.pop_front();
            this->dynRaw(e.down, p1);
        }
        if (s.releaseIn >= 0) {
            s.releaseIn = -1;
            this->dynRaw(false, p1);
        }
        if (s.active && s.suppressed && s.held) this->dynRaw(true, p1);
        bool h = s.held;
        s = {};
        s.held = h;
    }

    void dynInput(bool down, bool p1) {
        auto* p = p1 ? m_player1 : m_player2;
        auto& s = dyn::slots[p1 ? 0 : 1];
        if (!p) { this->dynRaw(down, p1); return; }

        int mode = dyn::modeOf(p);
        bool ground = dyn::groundMode(mode);
        s.held = down;

        if (!dyn::buffering()) {
            dyn::clearBuf(s);
            this->dynRaw(down, p1);
            return;
        }

        if (down) {
            if (s.releaseIn >= 0) {
                s.releaseIn = -1;
                this->dynRaw(false, p1);
            }
            if (dyn::ready(p)) {
                dyn::clearBuf(s);
                this->dynRaw(true, p1);
                return;
            }
            bool sup = dyn::superOn() && ground && dyn::opt("buffer-ground");
            s.active = true;
            s.firing = false;
            s.suppressed = sup;
            s.releasePending = false;
            s.remaining = dyn::toSeconds(dyn::getCur(mode));
            if (!sup) this->dynRaw(true, p1);
            return;
        }

        if (s.active && ground) {
            s.releasePending = true;
            return;
        }
        if (s.releaseIn >= 0) return;
        this->dynRaw(false, p1);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (dyn::inRaw || button != 1 || !PlayLayer::get()) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        auto* p = isPlayer1 ? m_player1 : m_player2;
        if (!p) return GJBaseGameLayer::handleButton(down, button, isPlayer1);

        auto& s = dyn::slots[isPlayer1 ? 0 : 1];
        int mode = dyn::modeOf(p);

        if (!dyn::modeActive(isPlayer1, mode)) {
            this->dynFlush(isPlayer1);
            s.held = down;
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }

        if (dyn::delayMode() == 2) {
            double d;
            if (down) {
                d = dyn::toSeconds(dyn::delayOf(mode, false));
                s.pressDelay = d;
            } else {
                d = dyn::linkRelease() ? s.pressDelay : dyn::toSeconds(dyn::delayOf(mode, true));
            }
            if (d > 0 || !s.queue.empty()) {
                double t = std::max(s.clock + d, s.lastT);
                s.lastT = t;
                s.queue.push_back({t, down});
                return;
            }
        } else if (!s.queue.empty()) {
            s.queue.push_back({s.clock, down});
            return;
        }
        this->dynInput(down, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get() && dyn::enabled()) {
            float step = (dt <= 0.f) ? (1.f / 240.f) : std::min(dt, 1.f / 240.f);
            for (int i = 0; i < 2; i++) {
                auto* p = i == 0 ? m_player1 : m_player2;
                auto& s = dyn::slots[i];
                bool p1 = i == 0;
                if (!p) { s = {}; continue; }

                s.clock += step;

                while (!s.queue.empty() && s.queue.front().t <= s.clock) {
                    auto e = s.queue.front();
                    s.queue.pop_front();
                    this->dynInput(e.down, p1);
                }

                if (s.releaseIn >= 0) {
                    s.releaseIn -= step;
                    if (s.releaseIn <= 0) {
                        s.releaseIn = -1;
                        this->dynRaw(false, p1);
                    }
                }

                if (!s.active) continue;

                int mode = dyn::modeOf(p);
                bool ok = dyn::fireOk(p);

                auto fire = [&]() {
                    if (!s.suppressed) this->dynRaw(false, p1);
                    this->dynRaw(true, p1);
                    dyn::saved++;
                    bool wantRelease = s.releasePending || !s.held;
                    dyn::clearBuf(s);
                    s.releaseIn = wantRelease ? (dyn::tapLen() / 240.0) : -1.0;
                };

                if (s.firing) {
                    s.fireWait -= step;
                    if (s.fireWait <= 0) {
                        if (ok || !dyn::opt("recheck")) fire();
                        else s.firing = false;
                    }
                    continue;
                }

                if (ok) {
                    double d = dyn::delayMode() == 1 ? dyn::toSeconds(dyn::delayOf(mode, false)) : 0.0;
                    if (d > 0) {
                        s.firing = true;
                        s.fireWait = d;
                    } else {
                        fire();
                    }
                    continue;
                }

                s.remaining -= step;
                if (s.remaining <= 0) {
                    if (s.suppressed) {
                        if (s.held && !s.releasePending && dyn::opt("keep-hold")) {
                            this->dynRaw(true, p1);
                        }
                    } else if (s.releasePending) {
                        this->dynRaw(false, p1);
                    }
                    dyn::clearBuf(s);
                }
            }
        } else if (PlayLayer::get()) {
            this->dynFlush(true);
            this->dynFlush(false);
        } else {
            dyn::slots[0] = {};
            dyn::slots[1] = {};
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(DynPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
        int shown = -1;
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        dyn::reset();
        if (!dyn::opt("show-counter") || !m_uiLayer) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto l = CCLabelBMFont::create("Saved: 0", "bigFont.fnt");
        l->setScale(0.4f);
        l->setOpacity(160);
        l->setAnchorPoint({0.f, 1.f});
        l->setPosition({8.f, win.height - 8.f});
        m_uiLayer->addChild(l, 50);
        m_fields->label = l;
        m_fields->shown = 0;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        dyn::reset();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (m_fields->label && m_fields->shown != dyn::saved) {
            m_fields->shown = dyn::saved;
            m_fields->label->setString(fmt::format("Saved: {}", dyn::saved).c_str());
        }
    }
};
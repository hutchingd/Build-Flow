#pragma once

#include <Geode/Geode.hpp>
#include "../core/BasePopup.hpp"
#include "../../SessionManager.hpp"
#include "../../P2PManager.hpp"
#include "../../utils/SoundManager.hpp"
#include "MultiplayerMenuPopup.hpp"

namespace mpedit {

class ReconnectPopup : public BasePopup {
protected:
    float m_elapsed = 0.f;
    float m_retryTimer = 0.f;
    bool m_gaveUp = false;
    cocos2d::CCLabelBMFont* m_titleLabel = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCLabelBMFont* m_reasonLabel = nullptr;
    cocos2d::CCSprite* m_spinner = nullptr;
    CCMenuItemSpriteExtra* m_leaveBtn = nullptr;

    bool init() {
        if (!BasePopup::init(340.f, 190.f)) return false;
        this->setTitle("Connection Lost");

        m_titleLabel = cocos2d::CCLabelBMFont::create("Connecting to server...", "bigFont.fnt");
        m_titleLabel->setScale(0.45f);
        m_titleLabel->setPosition(this->center() + cocos2d::CCPoint{0.f, 28.f});
        m_mainLayer->addChild(m_titleLabel);

        m_status = cocos2d::CCLabelBMFont::create("Please wait...", "chatFont.fnt");
        m_status->setScale(0.5f);
        m_status->setPosition(this->center() + cocos2d::CCPoint{0.f, 2.f});
        m_mainLayer->addChild(m_status);

        m_reasonLabel = cocos2d::CCLabelBMFont::create("", "chatFont.fnt");
        m_reasonLabel->setScale(0.35f);
        m_reasonLabel->setPosition(this->center() + cocos2d::CCPoint{0.f, -20.f});
        m_reasonLabel->setColor({255, 180, 180});
        m_mainLayer->addChild(m_reasonLabel);

        m_spinner = cocos2d::CCSprite::create("loadingCircle.png");
        if (m_spinner) {
            m_spinner->setScale(0.6f);
            m_spinner->setPosition(this->center() + cocos2d::CCPoint{0.f, -45.f});
            m_spinner->setBlendFunc({GL_SRC_ALPHA, GL_ONE});
            m_spinner->runAction(cocos2d::CCRepeatForever::create(cocos2d::CCRotateBy::create(1.f, 360.f)));
            m_mainLayer->addChild(m_spinner);
        }

        auto cancelSpr = ButtonSprite::create("Cancel", "goldFont.fnt", "GJ_button_06.png", 0.8f);
        auto cancelBtn = CCMenuItemSpriteExtra::create(cancelSpr, this, menu_selector(ReconnectPopup::onCancel));
        cancelBtn->setPosition(this->fromBottom(24.f));
        m_uiMenu->addChild(cancelBtn);

        auto leaveSpr = ButtonSprite::create("Leave", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        m_leaveBtn = CCMenuItemSpriteExtra::create(leaveSpr, this, menu_selector(ReconnectPopup::onLeaveRoomList));
        m_leaveBtn->setPosition(this->fromBottom(24.f));
        m_leaveBtn->setVisible(false);
        m_uiMenu->addChild(m_leaveBtn);

        SoundManager::get().playConnecting();
        this->scheduleUpdate();
        this->attemptReconnect();
        return true;
    }

    void attemptReconnect() {
        auto& session = SessionManager::get();
        auto& net = P2PManager::get();
        if (net.isConnected() || session.isInSession()) return;

        auto room = session.getLastRoomCode();
        auto server = session.getLastServerUrl();
        auto pass = session.getLastPassword();
        if (room.empty() && server.empty()) {
            if (m_status) m_status->setString("No previous session to reconnect to.");
            m_gaveUp = true;
            return;
        }

        if (m_status) m_status->setString("Connecting to server...");
        SoundManager::get().playConnecting();

        if (!server.empty()) {
            std::string wsUrl = server;
            if (wsUrl.starts_with("http://")) wsUrl.replace(0, 7, "ws://");
            else if (wsUrl.starts_with("https://")) wsUrl.replace(0, 8, "wss://");
            session.joinDedicatedServer(wsUrl, room, pass);
        } else {
            auto name = GJAccountManager::sharedState()->m_username;
            if (name.empty()) name = "Player";
            session.joinSession(room, name, pass);
        }
    }

    void update(float dt) override {
        auto& session = SessionManager::get();
        auto& net = P2PManager::get();
        if (net.isConnected() || session.isInSession()) {
            SoundManager::get().playConnected();
            this->onClose(nullptr);
            return;
        }

        if (m_gaveUp) return;

        m_elapsed += dt;
        m_retryTimer += dt;

        int remaining = std::max(0, 120 - static_cast<int>(m_elapsed));
        if (m_status) {
            m_status->setString(fmt::format("Connecting to server... ({}s left)", remaining).c_str());
        }

        if (m_elapsed >= 120.f) {
            m_gaveUp = true;
            if (m_titleLabel) m_titleLabel->setString("You have been disconnected from this room");
            if (m_status) m_status->setString("Reason: High ping / unstable internet connection.");
            if (m_reasonLabel) m_reasonLabel->setString("Connection timed out after 2 minutes.");
            if (m_spinner) m_spinner->setVisible(false);
            // hide cancel button, show leave button
            for (auto* child : CCArrayExt<cocos2d::CCNode*>(m_uiMenu->getChildren())) {
                auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(child);
                if (item && item != m_leaveBtn) item->setVisible(false);
            }
            if (m_leaveBtn) m_leaveBtn->setVisible(true);
            return;
        }

        // Retry every 8 seconds if not currently connecting.
        if (m_retryTimer >= 8.f) {
            m_retryTimer = 0.f;
            if (net.getState() != P2PManager::State::Connecting) {
                this->attemptReconnect();
            }
        }
    }

    void onCancel(cocos2d::CCObject*) {
        SessionManager::get().leaveSession();
        this->onClose(nullptr);
    }

    void onLeaveRoomList(cocos2d::CCObject*) {
        SessionManager::get().leaveSession();
        this->onClose(nullptr);
        geode::queueInMainThread([]() {
            if (auto* popup = MultiplayerMenuPopup::create()) {
                popup->show();
            }
        });
    }

public:
    static ReconnectPopup* create() {
        auto ret = new ReconnectPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

}
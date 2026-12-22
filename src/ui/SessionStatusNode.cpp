#include "SessionStatusNode.hpp"
#include "../SessionManager.hpp"
#include "../P2PManager.hpp"
#include <Geode/Geode.hpp>

using namespace geode::prelude;

namespace mpedit {

    SessionStatusNode* SessionStatusNode::create() {
        auto* ret = new SessionStatusNode();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool SessionStatusNode::init() {
        if (!CCNode::init()) return false;

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        this->setPosition({winSize.width - 10.f, winSize.height - 10.f});
        this->setAnchorPoint({1.f, 1.f});

        m_statusLabel = CCLabelBMFont::create("", "chatFont.fnt");
        m_statusLabel->setAnchorPoint({1.f, 0.5f});
        m_statusLabel->setScale(0.45f);
        m_statusLabel->setPosition({0.f, 0.f});
        m_statusLabel->setOpacity(180);
        this->addChild(m_statusLabel);

        this->scheduleUpdate();

        return true;
    }

    void SessionStatusNode::update(float dt) {
        auto& session = SessionManager::get();
        auto& net = P2PManager::get();

        bool inSession = session.isInSession();
        auto state = net.getState();
        size_t playerCount = session.getPlayers().size();
        std::string roomCode = session.getRoomCode();
        std::string errStr = net.getError();

        int presenceSec = -1;
        if (inSession && state == P2PManager::State::Connected) {
            if (session.getRole() == SessionManager::Role::Client) {
                presenceSec = net.getSecondsSinceLastMessage(0); // host
            } else {
                // host: show worst (oldest) peer activity among connected peers
                presenceSec = -1;
                for (auto const& p : session.getPlayers()) {
                    if (p.id == session.getLocalPlayerId()) continue;
                    int s = net.getSecondsSinceLastMessage(p.id);
                    if (s < 0) continue;
                    if (presenceSec < 0 || s > presenceSec) presenceSec = s;
                }
            }
        }

        if (inSession == m_cachedInSession &&
            state == m_cachedState &&
            playerCount == m_cachedPlayerCount &&
            roomCode == m_cachedRoomCode &&
            errStr == m_cachedError &&
            presenceSec == m_cachedPresenceSec) {
            return;
        }

        m_cachedInSession = inSession;
        m_cachedState = state;
        m_cachedPlayerCount = playerCount;
        m_cachedRoomCode = roomCode;
        m_cachedError = errStr;
        m_cachedPresenceSec = presenceSec;

        if (!inSession) {
            m_statusLabel->setString("");
            return;
        }

        std::string statusText;
        ccColor3B color;

        switch (state) {
            case P2PManager::State::Connected: {
                std::string role = (session.getRole() == SessionManager::Role::Host) ? "Host" : "Client";
                auto conn = net.getConnectionType(session.getLocalPlayerId());
                if (conn.empty() && session.getRole() == SessionManager::Role::Host) conn = "HOST";
                if (conn.empty()) conn = "P2P";
                std::string presence = "live";
                if (m_cachedPresenceSec >= 0) {
                    if (m_cachedPresenceSec <= 3) presence = "live";
                    else if (m_cachedPresenceSec <= 10) presence = fmt::format("idle {}s", m_cachedPresenceSec);
                    else presence = fmt::format("no signal {}s", m_cachedPresenceSec);
                }
                statusText = fmt::format(
                    "MP: {} ({} players) [{} | {} | {}]",
                    roomCode,
                    playerCount,
                    role,
                    conn,
                    presence
                );
                if (m_cachedPresenceSec > 10) color = {255, 180, 80};
                else color = {100, 255, 100};
                break;
            }

            case P2PManager::State::Connecting:
            case P2PManager::State::Reconnecting:
                statusText = "MP: Reconnecting...";
                color = {255, 255, 100};
                break;

            case P2PManager::State::Disconnected:
                statusText = "MP: Disconnected";
                color = {255, 100, 100};
                break;

            case P2PManager::State::Error:
                statusText = fmt::format("MP: Error - {}", errStr);
                color = {255, 100, 100};
                break;
        }

        m_statusLabel->setString(statusText.c_str());
        m_statusLabel->setColor(color);
    }

}

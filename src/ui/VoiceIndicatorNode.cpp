#include "VoiceIndicatorNode.hpp"
#include "../VoiceChatManager.hpp"
#include "../SessionManager.hpp"
#include "../utils/ColorPalette.hpp"
#include <Geode/binding/SimplePlayer.hpp>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using namespace cocos2d;

namespace mpedit {

VoiceIndicatorNode* VoiceIndicatorNode::create() {
    auto ret = new VoiceIndicatorNode();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool VoiceIndicatorNode::init() {
    if (!CCNode::init()) return false;
    this->setContentSize({120.f, 60.f});
    this->setScale(0.85f);
    this->scheduleUpdate();
    return true;
}

VoiceIndicatorNode::Entry& VoiceIndicatorNode::ensureEntry(int playerId) {
    auto it = m_entries.find(playerId);
    if (it != m_entries.end()) return it->second;

    Entry e;
    e.root = CCNode::create();
    e.currentOpacity = 0.f;
    e.targetOpacity = 0.f;

    // cube icon
    e.cube = CCSprite::createWithSpriteFrameName("player_01_001.png");
    if (!e.cube) e.cube = CCSprite::create();
    e.cube->setScale(0.35f);
    e.cube->setPosition({10.f, 0.f});
    e.root->addChild(e.cube);

    // name
    e.name = CCLabelBMFont::create("", "chatFont.fnt");
    e.name->setAnchorPoint({0.f, 0.5f});
    e.name->setScale(0.35f);
    e.name->setPosition({24.f, 4.f});
    e.root->addChild(e.name);

    // visualizer bars
    for (int i = 0; i < 3; ++i) {
        auto* bar = CCLayerColor::create({120, 255, 120, 255}, 3.f, 6.f);
        bar->setAnchorPoint({0.5f, 0.f});
        bar->setPosition({24.f + i * 5.f, -8.f});
        e.root->addChild(bar);
        e.bars[i] = bar;
    }

    this->addChild(e.root);
    m_entries[playerId] = e;
    return m_entries[playerId];
}

void VoiceIndicatorNode::update(float dt) {
    auto& session = SessionManager::get();
    if (!session.isInSession()) {
        this->setVisible(false);
        return;
    }
    this->setVisible(true);

    // Position next to play/playtest button.
    if (auto* parent = this->getParent()) {
        CCNode* playBtn = parent->getChildByIDRecursive("playtest-button");
        if (!playBtn) playBtn = parent->getChildByIDRecursive("play-button");
        if (!playBtn) playBtn = parent->getChildByIDRecursive("preview-button");
        if (playBtn) {
            auto world = playBtn->getParent() ? playBtn->getParent()->convertToWorldSpace(playBtn->getPosition()) : playBtn->getPosition();
            auto win = CCDirector::sharedDirector()->getWinSize();
            float x = world.x + 35.f; // right side of play button
            float y = world.y - 10.f;
            // clamp on screen
            x = std::clamp(x, 10.f, win.width - 80.f);
            y = std::clamp(y, 20.f, win.height - 20.f);
            this->setPosition({x, y});
        } else {
            // fallback: near bottom-center (close to play controls)
            auto win = CCDirector::sharedDirector()->getWinSize();
            this->setPosition({win.width / 2.f + 60.f, 30.f});
        }
    }

    auto speakers = VoiceChatManager::get().getRecentSpeakers(0.35f);
    std::unordered_map<int, float> speaking;
    for (auto& [id, lvl] : speakers) speaking[id] = lvl;

    // update/create entries for speaking players
    for (auto& [id, lvl] : speaking) {
        auto& e = ensureEntry(id);
        e.targetOpacity = 255.f;
        e.level = lvl;
        e.phase += dt * 12.f;

        auto p = session.getPlayer(id);
        std::string name = p ? p->name : fmt::format("Player {}", id);
        if (e.name) e.name->setString(name.c_str());

        if (e.cube) {
            auto color = p ? getPlayerEffectiveColor(p->colorIndex, p->iconStr) : ccColor3B{255,255,255};
            e.cube->setColor(color);
        }
    }

    // layout and animate
    float y = 0.f;
    // show speaking entries first
    std::vector<int> order;
    for (auto& [id, e] : m_entries) order.push_back(id);
    std::sort(order.begin(), order.end(), [&](int a, int b){
        bool sa = speaking.count(a) > 0;
        bool sb = speaking.count(b) > 0;
        if (sa != sb) return sa > sb;
        return a < b;
    });

    for (int id : order) {
        auto& e = m_entries[id];
        bool isSpk = speaking.count(id) > 0;
        if (!isSpk) e.targetOpacity = 0.f;

        // fade
        float speed = isSpk ? 600.f : 300.f;
        if (e.currentOpacity < e.targetOpacity) e.currentOpacity = std::min(e.targetOpacity, e.currentOpacity + speed * dt);
        else if (e.currentOpacity > e.targetOpacity) e.currentOpacity = std::max(e.targetOpacity, e.currentOpacity - speed * dt);

        if (e.root) {
            GLubyte op = static_cast<GLubyte>(std::clamp(e.currentOpacity, 0.f, 255.f));
            e.root->setPosition({0.f, y});
            e.root->setVisible(e.currentOpacity > 1.f);
            if (e.name) e.name->setOpacity(op);
            if (e.cube) e.cube->setOpacity(op);
            for (int i = 0; i < 3; ++i) if (e.bars[i]) e.bars[i]->setOpacity(op);
        }

        // bars
        float base = isSpk ? std::clamp(e.level * 120.f, 0.15f, 1.0f) : 0.15f;
        for (int i = 0; i < 3; ++i) {
            if (!e.bars[i]) continue;
            float h = 4.f + 10.f * base * (0.5f + 0.5f * std::sin(e.phase + i * 1.2f));
            e.bars[i]->setContentSize({3.f, h});
        }

        if (e.currentOpacity > 1.f) y -= 28.f; // small spacing
    }
}

} // namespace mpedit

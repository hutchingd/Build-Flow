#pragma once
#include <Geode/Geode.hpp>
#include <unordered_map>

namespace mpedit {

class VoiceIndicatorNode : public cocos2d::CCNode {
protected:
    struct Entry {
        cocos2d::CCNode* root = nullptr;
        cocos2d::CCLabelBMFont* name = nullptr;
        cocos2d::CCSprite* cube = nullptr;
        cocos2d::CCLayerColor* bars[3] = {nullptr,nullptr,nullptr};
        float targetOpacity = 0.f;
        float currentOpacity = 0.f;
        float level = 0.f;
        float phase = 0.f;
    };
    std::unordered_map<int, Entry> m_entries;

    bool init() override;
    void update(float dt) override;
    Entry& ensureEntry(int playerId);

public:
    static VoiceIndicatorNode* create();
};

}

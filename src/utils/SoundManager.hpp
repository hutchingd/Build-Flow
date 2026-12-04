#pragma once

#include <Geode/Geode.hpp>
#include <filesystem>

namespace mpedit {

class SoundManager {
public:
    static SoundManager& get() {
        static SoundManager inst;
        return inst;
    }

    void preload() {}

    void playConnected() { play("connected.mp3"); }
    void playConnecting() { play("connecting.mp3"); }
    void playJoinLeave() { play("join_leave.mp3"); }

private:
    SoundManager() = default;

    void play(std::string const& name) {
        std::error_code ec;
        auto base = geode::Mod::get()->getResourcesDir();
        auto p = base / "resources" / "sounds" / name;
        auto p2 = base / name;

        auto pStr = p.string();
        if (std::filesystem::exists(std::filesystem::path(pStr), ec)) {
            FMODAudioEngine::sharedEngine()->playEffect(pStr.c_str());
            return;
        }

        auto p2Str = p2.string();
        ec.clear();
        if (std::filesystem::exists(std::filesystem::path(p2Str), ec)) {
            FMODAudioEngine::sharedEngine()->playEffect(p2Str.c_str());
            return;
        }

        FMODAudioEngine::sharedEngine()->playEffect(name.c_str());
    }
};

} // namespace mpedit

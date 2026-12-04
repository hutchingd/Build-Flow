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
        // Try mod bundled resource path first.
        auto p = geode::Mod::get()->getResourcesDir() / "resources" / "sounds" / name;
        if (!std::filesystem::exists(p)) {
            p = geode::Mod::get()->getResourcesDir() / name;
        }
        if (std::filesystem::exists(p)) {
            FMODAudioEngine::sharedEngine()->playEffect(geode::utils::string::pathToString(p).c_str());
            return;
        }

        // Fallback: let FMOD resolve by name if search paths are set up.
        FMODAudioEngine::sharedEngine()->playEffect(name.c_str());
    }
};

} // namespace mpedit

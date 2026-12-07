#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <cstdint>

class LevelEditorLayer;
class GJGameLevel;

namespace mpedit {

class CrashBackupManager {
public:
    static CrashBackupManager& get();

    void markSessionActive(GJGameLevel* level);
    void clearSessionActive();
    void tick(LevelEditorLayer* editor, float dt);

    bool hasRecoverableBackup() const;
    void showRecoveryPromptIfNeeded();

private:
    CrashBackupManager() = default;

    std::filesystem::path backupDir() const;
    std::filesystem::path metaPath() const;
    std::filesystem::path dataPath() const;
    std::filesystem::path activePath() const;

    void writeBackup(LevelEditorLayer* editor);
    std::string computeHash(std::string const& s) const;
    void doRecover();
    void showDiscardConfirm();

    float m_timer = 0.f;
    std::string m_lastHash;
    bool m_promptShown = false;
};

} // namespace mpedit

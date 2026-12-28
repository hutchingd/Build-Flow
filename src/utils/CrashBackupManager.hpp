#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <cstdint>
#include <filesystem>

class LevelEditorLayer;
class GJGameLevel;

namespace mpedit {

class CrashBackupManager {
public:
    static CrashBackupManager& get();

    void markSessionActive(GJGameLevel* level);
    void clearSessionActive();
    void tick(LevelEditorLayer* editor, float dt);
    void saveNow(LevelEditorLayer* editor);

    bool hasRecoverableBackup() const;
    void showRecoveryPromptIfNeeded();

private:
    CrashBackupManager() = default;

    std::filesystem::path backupDir() const;
    std::filesystem::path metaPath() const;
    std::filesystem::path dataPath() const;
    std::filesystem::path metaBackupPath() const;
    std::filesystem::path dataBackupPath() const;
    std::filesystem::path activePath() const;

    struct ValidBackup {
        std::string levelString;
        std::string levelName = "Recovered Level";
        int songID = 0;
        int audioTrack = 0;
        bool usedFallback = false;
    };

    void writeBackup(LevelEditorLayer* editor);
    std::string computeHash(std::string const& s) const;
    std::optional<ValidBackup> loadValidBackupFromPair(
        std::filesystem::path const& dataFile,
        std::filesystem::path const& metaFile,
        bool usedFallback
    ) const;
    std::optional<ValidBackup> loadBestBackup() const;
    void clearActiveMarker();
    void doRecover();
    void showDiscardConfirm();

    float m_timer = 0.f;
    std::string m_lastHash;
    bool m_promptShown = false;
};

} // namespace mpedit

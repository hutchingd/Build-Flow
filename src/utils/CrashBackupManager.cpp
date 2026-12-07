#include "CrashBackupManager.hpp"

#include <Geode/Geode.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/GameLevelManager.hpp>
#include <Geode/binding/LocalLevelManager.hpp>
#include <Geode/loader/Dirs.hpp>
#include <Geode/ui/Notification.hpp>

#include <chrono>
#include <filesystem>
#include <cstdio>
#include <functional>
#include <optional>

using namespace geode::prelude;

namespace mpedit {

namespace {
    static std::optional<std::string> readTextFile(std::filesystem::path const& path) {
        FILE* f = std::fopen(path.string().c_str(), "rb");
        if (!f) return std::nullopt;
        std::fseek(f, 0, SEEK_END);
        long size = std::ftell(f);
        if (size < 0) {
            std::fclose(f);
            return std::nullopt;
        }
        std::fseek(f, 0, SEEK_SET);
        std::string data;
        data.resize(static_cast<size_t>(size));
        if (size > 0) {
            size_t read = std::fread(data.data(), 1, static_cast<size_t>(size), f);
            data.resize(read);
        }
        std::fclose(f);
        return data;
    }

    static bool writeTextFile(std::filesystem::path const& path, std::string const& data) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        FILE* f = std::fopen(path.string().c_str(), "wb");
        if (!f) return false;
        bool ok = true;
        if (!data.empty()) {
            ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        }
        std::fclose(f);
        return ok;
    }
}

CrashBackupManager& CrashBackupManager::get() {
    static CrashBackupManager inst;
    return inst;
}

std::filesystem::path CrashBackupManager::backupDir() const {
    auto base = std::filesystem::path(std::string(Mod::get()->getSaveDir().string()));
    auto dir = base / "crash-backup";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path CrashBackupManager::metaPath() const {
    return backupDir() / "meta.json";
}

std::filesystem::path CrashBackupManager::dataPath() const {
    return backupDir() / "level.txt";
}

std::filesystem::path CrashBackupManager::activePath() const {
    return backupDir() / "session.active";
}

std::string CrashBackupManager::computeHash(std::string const& s) const {
    // Simple FNV-1a 64-bit hash (fast, good enough for change detection)
    uint64_t hash = 1469598103934665603ull;
    for (unsigned char c : s) {
        hash ^= static_cast<uint64_t>(c);
        hash *= 1099511628211ull;
    }
    return fmt::format("{:016x}-{}", hash, s.size());
}

void CrashBackupManager::markSessionActive(GJGameLevel* level) {
    m_timer = 5.f; // trigger immediate backup on next tick
    m_lastHash.clear();

    std::error_code ec;
    auto dir = backupDir();
    std::filesystem::create_directories(dir, ec);

    matjson::Value meta = matjson::Value::object();
    meta["levelName"] = level ? std::string(level->m_levelName.c_str()) : std::string("Unknown");
    meta["levelID"] = level ? static_cast<int>(level->m_levelID) : 0;
    meta["rev"] = level ? static_cast<int>(level->m_levelRev) : 0;
    meta["timestamp"] = static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    meta["active"] = true;

    auto metaStr = meta.dump();
    (void)writeTextFile(metaPath(), metaStr);
    (void)writeTextFile(activePath(), "1");

    log::info("CrashBackup: marked session active");
}

void CrashBackupManager::clearSessionActive() {
    try {
        std::error_code ec;
        std::filesystem::remove(activePath(), ec);

        // Update meta active=false but keep backup files until overwritten/handled
        auto metaRes = readTextFile(metaPath());
        if (metaRes && !metaRes->empty()) {
            auto parsed = matjson::parse(*metaRes);
            if (parsed.isOk()) {
                auto meta = parsed.unwrap();
                meta["active"] = false;
                (void)writeTextFile(metaPath(), meta.dump());
            }
        }

        m_timer = 0.f;
        log::info("CrashBackup: cleared session active flag");
    } catch (...) {
        // Never crash the game because of backup cleanup
        log::warn("CrashBackup: failed to clear active flag safely");
    }
}

void CrashBackupManager::tick(LevelEditorLayer* editor, float dt) {
    if (!editor || !editor->m_level) return;

    m_timer += dt;
    if (m_timer < 5.f) return;
    m_timer = 0.f;

    writeBackup(editor);
}

void CrashBackupManager::writeBackup(LevelEditorLayer* editor) {
    if (!editor || !editor->m_level) return;

    // Get latest level string from editor (more up-to-date than m_level->m_levelString)
    std::string levelString;
    levelString = editor->getLevelString();
    if (levelString.empty() && !std::string(editor->m_level->m_levelString).empty()) {
        levelString = std::string(editor->m_level->m_levelString);
    }
    if (levelString.empty()) return;

    std::string hash = computeHash(levelString);
    if (hash == m_lastHash) {
        // Still update timestamp/active marker? no need
        return;
    }

    // Write data first, then meta
    if (!writeTextFile(dataPath(), levelString)) {
        log::warn("CrashBackup: failed to write level backup");
        return;
    }

    matjson::Value meta = matjson::Value::object();
    meta["levelName"] = std::string(editor->m_level->m_levelName.c_str());
    meta["levelID"] = static_cast<int>(editor->m_level->m_levelID);
    meta["rev"] = static_cast<int>(editor->m_level->m_levelRev);
    meta["songID"] = static_cast<int>(editor->m_level->m_songID);
    meta["audioTrack"] = static_cast<int>(editor->m_level->m_audioTrack);
    meta["timestamp"] = static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    meta["active"] = true;
    meta["hash"] = hash;

    if (!writeTextFile(metaPath(), meta.dump())) {
        log::warn("CrashBackup: failed to write meta");
        return;
    }

    // Keep active flag present
    (void)writeTextFile(activePath(), "1");

    m_lastHash = hash;
    log::info("CrashBackup: backup saved ({} bytes)", levelString.size());
}

bool CrashBackupManager::hasRecoverableBackup() const {
    std::error_code ec;
    if (!std::filesystem::exists(activePath(), ec)) return false;
    if (!std::filesystem::exists(dataPath(), ec)) return false;
    if (!std::filesystem::exists(metaPath(), ec)) return false;

    auto metaRes = readTextFile(metaPath());
    if (!metaRes) return false;
    auto parsed = matjson::parse(*metaRes);
    if (parsed.isErr()) return false;
    // active flag file is the main indicator; meta.active is secondary
    return true;
}

void CrashBackupManager::showRecoveryPromptIfNeeded() {
    if (m_promptShown) return;
    if (!hasRecoverableBackup()) return;
    m_promptShown = true;

    // Wait until a scene is available (mod load can happen before UI is ready)
    auto attemptShow = std::make_shared<std::function<void(int)>>();
    *attemptShow = [this, attemptShow](int triesLeft) {
        if (triesLeft <= 0) {
            // Give up silently; will try again next launch because active flag remains.
            m_promptShown = false;
            return;
        }
        auto* director = cocos2d::CCDirector::sharedDirector();
        auto* scene = director ? director->getRunningScene() : nullptr;
        if (!scene) {
            geode::queueInMainThread([attemptShow, triesLeft]() {
                (*attemptShow)(triesLeft - 1);
            });
            return;
        }

        geode::createQuickPopup(
            "Crash Recovery",
            "Recover your level progress from unexpected crash?\n<cy>A local backup was found.</c>",
            "No thanks", "Yes",
            [this](auto, bool btn2) {
                if (btn2) {
                    this->doRecover();
                } else {
                    this->showDiscardConfirm();
                }
            }
        );
    };

    geode::queueInMainThread([attemptShow]() {
        (*attemptShow)(120); // retry for a while until scene exists
    });
}

void CrashBackupManager::showDiscardConfirm() {
    geode::createQuickPopup(
        "Are you sure?",
        "Are you sure you want to discard the crash backup?\n<cr>This cannot be undone.</c>",
        "No", "Yes",
        [this](auto, bool btn2) {
            if (btn2) {
                // Discard
                std::error_code ec;
                std::filesystem::remove(activePath(), ec);
                auto metaRes = readTextFile(metaPath());
                if (metaRes && !metaRes->empty()) {
                    auto parsed = matjson::parse(*metaRes);
                    if (parsed.isOk()) {
                        auto meta = parsed.unwrap();
                        meta["active"] = false;
                        (void)writeTextFile(metaPath(), meta.dump());
                    }
                }
                geode::Notification::create("Crash backup discarded", NotificationIcon::Info)->show();
            } else {
                // Go back to recovery prompt
                m_promptShown = false;
                this->showRecoveryPromptIfNeeded();
            }
        }
    );
}

void CrashBackupManager::doRecover() {
    auto dataRes = readTextFile(dataPath());
    if (!dataRes) {
        geode::Notification::create("Failed to read crash backup", NotificationIcon::Error)->show();
        return;
    }
    auto levelString = *dataRes;
    if (levelString.empty()) {
        geode::Notification::create("Crash backup is empty", NotificationIcon::Error)->show();
        return;
    }

    std::string levelName = "Recovered Level";
    int songID = 0;
    int audioTrack = 0;
    auto metaRes = readTextFile(metaPath());
    if (metaRes && !metaRes->empty()) {
        auto parsed = matjson::parse(*metaRes);
        if (parsed.isOk()) {
            auto meta = parsed.unwrap();
            levelName = meta.get<std::string>("levelName").unwrapOr("Recovered Level");
            songID = meta.get<int>("songID").unwrapOr(0);
            audioTrack = meta.get<int>("audioTrack").unwrapOr(0);
        }
    }

    auto* glm = GameLevelManager::sharedState();
    if (!glm) {
        geode::Notification::create("Recovery failed (no GameLevelManager)", NotificationIcon::Error)->show();
        return;
    }

    auto* newLevel = glm->createNewLevel();
    if (!newLevel) {
        geode::Notification::create("Recovery failed (could not create level)", NotificationIcon::Error)->show();
        return;
    }

    newLevel->m_levelName = fmt::format("Recovered - {}", levelName);
    newLevel->m_levelString = levelString;
    newLevel->m_songID = songID;
    newLevel->m_audioTrack = audioTrack;

    // Make sure it's stored. createNewLevel() usually adds to local levels; save to be safe.
    // LocalLevelManager will persist on normal save; also try importing via GameLevelManager paths.
    // createNewLevel() adds it to local levels; GD persists on normal save.

    // Clear active flag (backup remains as file but no longer "active crash")
    std::error_code ec;
    std::filesystem::remove(activePath(), ec);
    // Update meta active=false (best effort)
    auto metaRead = readTextFile(metaPath());
    if (metaRead && !metaRead->empty()) {
        auto parsed2 = matjson::parse(*metaRead);
        if (parsed2.isOk()) {
            auto meta = parsed2.unwrap();
            meta["active"] = false;
            (void)writeTextFile(metaPath(), meta.dump());
        }
    }

    geode::Notification::create("Level recovered! Check your created levels.", NotificationIcon::Success)->show();
    log::info("CrashBackup: recovered level '{}'", newLevel->m_levelName);
}

} // namespace mpedit

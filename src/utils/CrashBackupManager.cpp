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
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return std::nullopt;
        FILE* f = std::fopen(path.string().c_str(), "rb");
        if (!f) return std::nullopt;
        if (std::fseek(f, 0, SEEK_END) != 0) {
            std::fclose(f);
            return std::nullopt;
        }
        long size = std::ftell(f);
        if (size < 0) {
            std::fclose(f);
            return std::nullopt;
        }
        if (std::fseek(f, 0, SEEK_SET) != 0) {
            std::fclose(f);
            return std::nullopt;
        }
        std::string data;
        data.resize(static_cast<size_t>(size));
        if (size > 0) {
            size_t read = std::fread(data.data(), 1, static_cast<size_t>(size), f);
            if (std::ferror(f) != 0) {
                std::fclose(f);
                return std::nullopt;
            }
            data.resize(read);
        }
        std::fclose(f);
        return data;
    }

    // Atomic write: write to temp file, flush, close, verify, then rename over target.
    // Never truncates or corrupts the existing target if a crash happens mid-write.
    static bool writeTextFileAtomic(std::filesystem::path const& path, std::string const& data) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);

        auto tmpPath = path;
        tmpPath += ".tmp";

        FILE* f = std::fopen(tmpPath.string().c_str(), "wb");
        if (!f) return false;

        bool ok = true;
        if (!data.empty()) {
            ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        }
        if (ok && std::fflush(f) != 0) {
            ok = false;
        }
        if (ok && std::ferror(f) != 0) {
            ok = false;
        }
        if (std::fclose(f) != 0) {
            ok = false;
        }

        if (!ok) {
            std::filesystem::remove(tmpPath, ec);
            return false;
        }

        ec.clear();
        std::filesystem::rename(tmpPath, path, ec);
        if (ec) {
            // Fallback for platforms where rename cannot overwrite an existing file.
            std::error_code rmEc;
            std::filesystem::remove(path, rmEc);
            ec.clear();
            std::filesystem::rename(tmpPath, path, ec);
            if (ec) {
                std::filesystem::remove(tmpPath, rmEc);
                return false;
            }
        }
        return true;
    }

    static void copyFileBestEffort(std::filesystem::path const& src, std::filesystem::path const& dst) {
        std::error_code ec;
        if (!std::filesystem::exists(src, ec)) return;
        std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    }

    static bool isPlausibleLevelString(std::string const& s) {
        if (s.empty()) return false;
        // Geometry Dash level strings always contain key/value separators or object delimiters.
        return s.find(',') != std::string::npos || s.find(';') != std::string::npos;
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

std::filesystem::path CrashBackupManager::metaBackupPath() const {
    return backupDir() / "meta.json.bak";
}

std::filesystem::path CrashBackupManager::dataBackupPath() const {
    return backupDir() / "level.txt.bak";
}

std::filesystem::path CrashBackupManager::activePath() const {
    return backupDir() / "session.active";
}

std::string CrashBackupManager::computeHash(std::string const& s) const {
    // FNV-1a 64-bit hash + length for corruption detection.
    uint64_t hash = 1469598103934665603ull;
    for (unsigned char c : s) {
        hash ^= static_cast<uint64_t>(c);
        hash *= 1099511628211ull;
    }
    return fmt::format("{:016x}-{}", hash, s.size());
}

void CrashBackupManager::markSessionActive(GJGameLevel* level) {
    try {
        m_timer = 3.f; // trigger immediate backup on next tick
        m_lastHash.clear();

        std::error_code ec;
        auto dir = backupDir();
        std::filesystem::create_directories(dir, ec);

        // Preserve any previous valid metadata fields if present while marking session active.
        matjson::Value meta = matjson::Value::object();
        auto existingMeta = readTextFile(metaPath());
        if (existingMeta && !existingMeta->empty()) {
            auto parsed = matjson::parse(*existingMeta);
            if (parsed.isOk()) {
                meta = parsed.unwrap();
            }
        }

        meta["levelName"] = level ? std::string(level->m_levelName.c_str()) : std::string("Unknown");
        meta["levelID"] = level ? static_cast<int>(level->m_levelID) : 0;
        meta["rev"] = level ? static_cast<int>(level->m_levelRev) : 0;
        meta["timestamp"] = static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
        meta["active"] = true;

        (void)writeTextFileAtomic(metaPath(), meta.dump());
        (void)writeTextFileAtomic(activePath(), "1");

        log::info("CrashBackup: marked session active");
    } catch (...) {
        log::warn("CrashBackup: failed to mark session active safely");
    }
}

void CrashBackupManager::clearActiveMarker() {
    std::error_code ec;
    std::filesystem::remove(activePath(), ec);

    auto metaRes = readTextFile(metaPath());
    if (metaRes && !metaRes->empty()) {
        auto parsed = matjson::parse(*metaRes);
        if (parsed.isOk()) {
            auto meta = parsed.unwrap();
            meta["active"] = false;
            (void)writeTextFileAtomic(metaPath(), meta.dump());
        }
    }
}

void CrashBackupManager::clearSessionActive() {
    try {
        clearActiveMarker();
        m_timer = 0.f;
        log::info("CrashBackup: cleared session active flag");
    } catch (...) {
        log::warn("CrashBackup: failed to clear active flag safely");
    }
}

void CrashBackupManager::tick(LevelEditorLayer* editor, float dt) {
    if (!editor || !editor->m_level) return;

    m_timer += dt;
    if (m_timer < 3.f) return;
    m_timer = 0.f;

    writeBackup(editor);
}

void CrashBackupManager::saveNow(LevelEditorLayer* editor) {
    if (!editor || !editor->m_level) return;
    m_timer = 0.f;
    writeBackup(editor);
}

void CrashBackupManager::writeBackup(LevelEditorLayer* editor) {
    if (!editor || !editor->m_level) return;

    try {
        // Get latest level string from editor (more up-to-date than m_level->m_levelString).
        std::string levelString = editor->getLevelString();
        if (levelString.empty()) {
            levelString = std::string(editor->m_level->m_levelString);
        }
        if (!isPlausibleLevelString(levelString)) return;

        std::string hash = computeHash(levelString);
        if (hash == m_lastHash) {
            return;
        }

        // Rotate the previous verified primary snapshot into .bak before replacing.
        if (loadValidBackupFromPair(dataPath(), metaPath(), false).has_value()) {
            copyFileBestEffort(dataPath(), dataBackupPath());
            copyFileBestEffort(metaPath(), metaBackupPath());
        }

        // Atomically write level data first, then metadata with its integrity hash.
        if (!writeTextFileAtomic(dataPath(), levelString)) {
            log::warn("CrashBackup: failed to write level backup atomically");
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

        if (!writeTextFileAtomic(metaPath(), meta.dump())) {
            log::warn("CrashBackup: failed to write meta atomically");
            return;
        }

        (void)writeTextFileAtomic(activePath(), "1");

        m_lastHash = hash;
        log::info("CrashBackup: atomic backup saved ({} bytes)", levelString.size());
    } catch (...) {
        log::warn("CrashBackup: writeBackup failed safely");
    }
}

std::optional<CrashBackupManager::ValidBackup> CrashBackupManager::loadValidBackupFromPair(
    std::filesystem::path const& dataFile,
    std::filesystem::path const& metaFile,
    bool usedFallback
) const {
    auto dataRes = readTextFile(dataFile);
    if (!dataRes || !isPlausibleLevelString(*dataRes)) return std::nullopt;

    auto metaRes = readTextFile(metaFile);
    if (!metaRes || metaRes->empty()) return std::nullopt;

    auto parsed = matjson::parse(*metaRes);
    if (parsed.isErr()) return std::nullopt;
    auto meta = parsed.unwrap();

    auto expectedHash = meta.get<std::string>("hash").unwrapOr("");
    if (!expectedHash.empty() && computeHash(*dataRes) != expectedHash) {
        log::warn("CrashBackup: integrity hash mismatch on {}", dataFile.filename().string());
        return std::nullopt;
    }

    ValidBackup out;
    out.levelString = std::move(*dataRes);
    out.levelName = meta.get<std::string>("levelName").unwrapOr("Recovered Level");
    out.songID = meta.get<int>("songID").unwrapOr(0);
    out.audioTrack = meta.get<int>("audioTrack").unwrapOr(0);
    out.usedFallback = usedFallback;
    return out;
}

std::optional<CrashBackupManager::ValidBackup> CrashBackupManager::loadBestBackup() const {
    if (auto primary = loadValidBackupFromPair(dataPath(), metaPath(), false)) {
        return primary;
    }
    return loadValidBackupFromPair(dataBackupPath(), metaBackupPath(), true);
}

bool CrashBackupManager::hasRecoverableBackup() const {
    std::error_code ec;
    if (!std::filesystem::exists(activePath(), ec)) return false;
    return loadBestBackup().has_value();
}

void CrashBackupManager::showRecoveryPromptIfNeeded() {
    if (m_promptShown) return;
    if (!hasRecoverableBackup()) return;
    m_promptShown = true;

    auto attemptShow = std::make_shared<std::function<void(int)>>();
    *attemptShow = [this, attemptShow](int triesLeft) {
        if (triesLeft <= 0) {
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
            "Recover your level progress from unexpected crash?\n<cy>A verified local backup was found.</c>",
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
        (*attemptShow)(120);
    });
}

void CrashBackupManager::showDiscardConfirm() {
    geode::createQuickPopup(
        "Are you sure?",
        "Are you sure you want to discard the crash backup?\n<cr>This cannot be undone.</c>",
        "No", "Yes",
        [this](auto, bool btn2) {
            if (btn2) {
                try {
                    clearActiveMarker();
                } catch (...) {
                    log::warn("CrashBackup: failed to discard backup safely");
                }
                geode::Notification::create("Crash backup discarded", NotificationIcon::Info)->show();
            } else {
                m_promptShown = false;
                this->showRecoveryPromptIfNeeded();
            }
        }
    );
}

void CrashBackupManager::doRecover() {
    auto backup = loadBestBackup();
    if (!backup) {
        geode::Notification::create("Failed to verify crash backup", NotificationIcon::Error)->show();
        return;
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

    newLevel->m_levelName = fmt::format("Recovered - {}", backup->levelName);
    newLevel->m_levelString = backup->levelString;
    newLevel->m_songID = backup->songID;
    newLevel->m_audioTrack = backup->audioTrack;

    try {
        clearActiveMarker();
    } catch (...) {
        log::warn("CrashBackup: failed to clear active flag after recovery");
    }

    if (backup->usedFallback) {
        geode::Notification::create("Level recovered from previous safe backup!", NotificationIcon::Success)->show();
    } else {
        geode::Notification::create("Level recovered! Check your created levels.", NotificationIcon::Success)->show();
    }
    log::info("CrashBackup: recovered level '{}' (fallback={})", newLevel->m_levelName, backup->usedFallback);
}

} // namespace mpedit

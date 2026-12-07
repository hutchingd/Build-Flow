#include <Geode/Geode.hpp>
#include "SessionManager.hpp"
#include "P2PManager.hpp"
#include "RemoteActionHandler.hpp"
#include "ui/settings/AppearanceSetting.hpp"
#include "utils/CrashBackupManager.hpp"

using namespace geode::prelude;

$on_mod(Loaded) {
    log::info("Build Flow Edit v{} loaded!", Mod::get()->getVersion().toNonVString());

    (void)Mod::get()->registerCustomSettingType("appearance", &mpedit::AppearanceSettingV3::parse);

    // Crash recovery prompt (if previous session crashed)
    mpedit::CrashBackupManager::get().showRecoveryPromptIfNeeded();

    auto* accountMgr = GJAccountManager::sharedState();
    if (!accountMgr || accountMgr->m_accountID == 0 || accountMgr->m_username.empty()) {
        geode::createQuickPopup(
            "Login Required",
            "You need to login to your Rick GDPS account to verify you.",
            "OK",
            nullptr,
            [](FLAlertLayer* popup, bool btn) { }
        );
    }
}

$on_mod(DataSaved) {
    auto& session = mpedit::SessionManager::get();
    if (session.isInSession()) {
        session.leaveSession();
    }
}

// scientists reveal the hi
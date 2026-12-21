#pragma once

#include <Geode/Geode.hpp>
#include <cstdint>
#include <vector>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <string>
#include <memory>
#include <chrono>
#include <utility>

struct ma_device;
struct ma_device_config;

namespace mpedit {

class VoiceChatManager {
public:
    static VoiceChatManager& get();

    void start();
    void stop();
    void update(float dt); // flush pending playback state / housekeeping

    bool isRunning() const { return m_running.load(); }
    bool isMuted() const { return m_muted.load(); }
    void setMuted(bool muted);
    void toggleMute() { setMuted(!isMuted()); }

    // Called from network thread/main decode path with raw voice payload (after opcode)
    void onVoicePacket(int fromPlayerId, const uint8_t* data, size_t len);

    // Encode+send local captured frame (called by audio callback via queue)
    void pumpOutgoing();

    bool isPlayerSpeaking(int playerId) const;
    std::vector<std::pair<int, float>> getRecentSpeakers(float windowSec = 0.35f) const; // playerId, level

    static constexpr uint32_t SAMPLE_RATE = 16000;
    static constexpr uint32_t CHANNELS = 1;
    static constexpr uint32_t FRAME_SAMPLES = 320; // 20ms

private:
    VoiceChatManager() = default;
    ~VoiceChatManager();
    VoiceChatManager(VoiceChatManager const&) = delete;
    VoiceChatManager& operator=(VoiceChatManager const&) = delete;

    bool initDevice();
    void shutdownDevice();

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_muted{true}; // default muted until user enables
    std::atomic<bool> m_deviceReady{false};
    std::atomic<uint32_t> m_seq{0};

    std::mutex m_captureMutex;
    std::vector<int16_t> m_captureQueue; // PCM samples captured from mic

    struct PeerAudio {
        std::vector<int16_t> queue;
        uint32_t seq = 0;
    };
    std::mutex m_playbackMutex;
    std::unordered_map<int, PeerAudio> m_playback; // by playerId

    void* m_device = nullptr; // ma_device*
    bool m_deviceInitialized = false;

    mutable std::mutex m_speakingMutex;
    std::unordered_map<int, std::chrono::steady_clock::time_point> m_lastSpeakTime;
    std::unordered_map<int, float> m_lastLevel;
};

}

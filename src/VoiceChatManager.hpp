#pragma once

#include <Geode/Geode.hpp>
#include <cstdint>
#include <vector>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <memory>
#include <chrono>
#include <utility>

struct ma_device;
struct ma_device_config;

namespace mpedit {

class VoiceChatManager {
public:
    enum class Quality : uint8_t {
        High = 0, // 16kHz
        Low = 1,  // 8kHz (downsampled)
    };

    static VoiceChatManager& get();

    void start();
    void stop();
    void update(float dt); // flush pending playback state / housekeeping

    bool isRunning() const { return m_running.load(); }
    bool isMuted() const { return m_muted.load(); }
    void setMuted(bool muted);
    void toggleMute() { setMuted(!isMuted()); }

    // Per-player local mute (do not hear this player)
    bool isPlayerMuted(int playerId) const;
    void setPlayerMuted(int playerId, bool muted);
    void togglePlayerMuted(int playerId);
    std::vector<int> getMutedPlayers() const;

    // Called from network thread/main decode path with raw voice payload (after opcode)
    void onVoicePacket(int fromPlayerId, const uint8_t* data, size_t len);

    // Encode+send local captured frame (called by audio callback via queue)
    void pumpOutgoing();

    bool isPlayerSpeaking(int playerId) const;
    std::vector<std::pair<int, float>> getRecentSpeakers(float windowSec = 0.35f) const; // playerId, level

    static constexpr uint32_t SAMPLE_RATE = 16000;
    static constexpr uint32_t CHANNELS = 1;
    static constexpr uint32_t FRAME_SAMPLES = 320; // 20ms @ 16kHz

private:
    VoiceChatManager() = default;
    ~VoiceChatManager();
    VoiceChatManager(VoiceChatManager const&) = delete;
    VoiceChatManager& operator=(VoiceChatManager const&) = delete;

    bool initDevice();
    void shutdownDevice();
    Quality computeSendQuality() const;
    static void applyGain(int16_t* samples, size_t count, float gain);
    static std::vector<int16_t> downsample2(const int16_t* samples, size_t count);
    static std::vector<int16_t> upsample2(const int16_t* samples, size_t count);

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

    mutable std::mutex m_muteMutex;
    std::unordered_set<int> m_mutedPlayers;
};

}

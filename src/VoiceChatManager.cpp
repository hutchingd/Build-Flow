#include "VoiceChatManager.hpp"
#include "SessionManager.hpp"
#include "P2PManager.hpp"
#include "BinaryProtocol.hpp"

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_DECODING
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "thirdparty/miniaudio.h"

#include <algorithm>
#include <cstring>
#include <cmath>

using namespace geode::prelude;

namespace mpedit {

namespace {
    struct VoicePacketHeader {
        uint32_t seq;
        uint16_t samples;
    };
}

VoiceChatManager& VoiceChatManager::get() {
    static VoiceChatManager inst;
    return inst;
}

VoiceChatManager::~VoiceChatManager() {
    stop();
}

// We'll use a simpler model: separate capture and playback devices are messy on mobile.
// Instead use duplex if possible; miniaudio supports duplex.
struct DeviceHolder {
    ma_device device{};
    bool initialized = false;
};

static DeviceHolder g_device;
static std::mutex g_captureMutex;
static std::vector<int16_t> g_captureQueue;
static std::mutex g_playbackMutex;
static std::unordered_map<int, std::vector<int16_t>> g_playbackQueues;
static std::atomic<bool> g_muted{true};
static std::atomic<bool> g_running{false};

static void duplexCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    (void)pDevice;
    auto* out = static_cast<int16_t*>(pOutput);
    const size_t samples = static_cast<size_t>(frameCount) * VoiceChatManager::CHANNELS;
    std::memset(out, 0, samples * sizeof(int16_t));

    if (!g_running.load()) return;

    // Capture mic
    if (pInput && !g_muted.load()) {
        auto* in = static_cast<const int16_t*>(pInput);
        std::lock_guard<std::mutex> lock(g_captureMutex);
        // cap queue to ~1 second
        if (g_captureQueue.size() < VoiceChatManager::SAMPLE_RATE * 2) {
            g_captureQueue.insert(g_captureQueue.end(), in, in + samples);
        }
    }

    // Mix playback
    std::lock_guard<std::mutex> lock(g_playbackMutex);
    for (auto& [pid, q] : g_playbackQueues) {
        (void)pid;
        if (q.empty()) continue;
        size_t n = std::min(samples, q.size());
        for (size_t i = 0; i < n; ++i) {
            int32_t mixed = static_cast<int32_t>(out[i]) + static_cast<int32_t>(q[i]);
            mixed = std::clamp<int32_t>(mixed, -32768, 32767);
            out[i] = static_cast<int16_t>(mixed);
        }
        q.erase(q.begin(), q.begin() + static_cast<long>(n));
        // prevent unbounded growth
        size_t maxQueue = VoiceChatManager::SAMPLE_RATE; // ~1s max
        if (q.size() > maxQueue * 2) {
            q.erase(q.begin(), q.begin() + static_cast<long>(q.size() - maxQueue));
        }
    }
}

bool VoiceChatManager::initDevice() {
    if (g_device.initialized) return true;

    ma_device_config config = ma_device_config_init(ma_device_type_duplex);
    config.capture.format = ma_format_s16;
    config.capture.channels = CHANNELS;
    config.playback.format = ma_format_s16;
    config.playback.channels = CHANNELS;
    config.sampleRate = SAMPLE_RATE;
    config.periodSizeInFrames = FRAME_SAMPLES;
    config.dataCallback = duplexCallback;
    config.pUserData = this;

    ma_result result = ma_device_init(nullptr, &config, &g_device.device);
    if (result != MA_SUCCESS) {
        log::warn("VoiceChat: ma_device_init failed ({})", static_cast<int>(result));
        // fallback: try playback-only so we can still hear others
        config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_s16;
        config.playback.channels = CHANNELS;
        config.sampleRate = SAMPLE_RATE;
        config.periodSizeInFrames = FRAME_SAMPLES;
        config.dataCallback = duplexCallback;
        config.pUserData = this;
        result = ma_device_init(nullptr, &config, &g_device.device);
        if (result != MA_SUCCESS) {
            log::warn("VoiceChat: playback-only init also failed ({})", static_cast<int>(result));
            return false;
        }
        log::info("VoiceChat: playback-only device initialized (mic unavailable)");
    }

    result = ma_device_start(&g_device.device);
    if (result != MA_SUCCESS) {
        log::warn("VoiceChat: ma_device_start failed ({})", static_cast<int>(result));
        ma_device_uninit(&g_device.device);
        return false;
    }

    g_device.initialized = true;
    m_deviceReady.store(true);
    log::info("VoiceChat: device started");
    return true;
}

void VoiceChatManager::shutdownDevice() {
    if (g_device.initialized) {
        ma_device_uninit(&g_device.device);
        g_device.device = {};
        g_device.initialized = false;
    }
    m_deviceReady.store(false);
    {
        std::lock_guard<std::mutex> lock(g_captureMutex);
        g_captureQueue.clear();
    }
    {
        std::lock_guard<std::mutex> lock(g_playbackMutex);
        g_playbackQueues.clear();
    }
}

void VoiceChatManager::start() {
    if (m_running.load()) return;
    m_muted.store(Mod::get()->getSavedValue<bool>("voice-muted", true));
    g_muted.store(m_muted.load());
    g_running.store(true);
    m_running.store(true);
    if (!initDevice()) {
        // keep running flag so we can retry/start playback later; but mark not ready
        log::warn("VoiceChat: started without audio device");
    }
}

void VoiceChatManager::stop() {
    if (!m_running.load() && !g_device.initialized) return;
    m_running.store(false);
    g_running.store(false);
    shutdownDevice();
}

void VoiceChatManager::setMuted(bool muted) {
    m_muted.store(muted);
    g_muted.store(muted);
    Mod::get()->setSavedValue<bool>("voice-muted", muted);
}

bool VoiceChatManager::isPlayerMuted(int playerId) const {
    std::lock_guard<std::mutex> lock(m_muteMutex);
    return m_mutedPlayers.contains(playerId);
}

void VoiceChatManager::setPlayerMuted(int playerId, bool muted) {
    {
        std::lock_guard<std::mutex> lock(m_muteMutex);
        if (muted) m_mutedPlayers.insert(playerId);
        else m_mutedPlayers.erase(playerId);
    }
    if (muted) {
        // Stop queued audio immediately.
        std::lock_guard<std::mutex> lock(g_playbackMutex);
        auto it = g_playbackQueues.find(playerId);
        if (it != g_playbackQueues.end()) it->second.clear();
    }
}

void VoiceChatManager::togglePlayerMuted(int playerId) {
    std::lock_guard<std::mutex> lock(m_muteMutex);
    if (m_mutedPlayers.contains(playerId)) m_mutedPlayers.erase(playerId);
    else m_mutedPlayers.insert(playerId);
}

std::vector<int> VoiceChatManager::getMutedPlayers() const {
    std::lock_guard<std::mutex> lock(m_muteMutex);
    return std::vector<int>(m_mutedPlayers.begin(), m_mutedPlayers.end());
}

void VoiceChatManager::applyGain(int16_t* samples, size_t count, float gain) {
    if (gain >= 0.999f) return;
    if (gain <= 0.001f) {
        std::memset(samples, 0, count * sizeof(int16_t));
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        samples[i] = static_cast<int16_t>(std::clamp<float>(samples[i] * gain, -32768.f, 32767.f));
    }
}

std::vector<int16_t> VoiceChatManager::downsample2(const int16_t* samples, size_t count) {
    std::vector<int16_t> out;
    if (count == 0) return out;
    out.reserve((count + 1) / 2);
    for (size_t i = 0; i < count; i += 2) {
        int32_t a = samples[i];
        int32_t b = (i + 1 < count) ? samples[i + 1] : a;
        out.push_back(static_cast<int16_t>((a + b) / 2));
    }
    return out;
}

std::vector<int16_t> VoiceChatManager::upsample2(const int16_t* samples, size_t count) {
    std::vector<int16_t> out;
    out.reserve(count * 2);
    for (size_t i = 0; i < count; ++i) {
        int16_t a = samples[i];
        int16_t b = (i + 1 < count) ? samples[i + 1] : a;
        out.push_back(a);
        out.push_back(static_cast<int16_t>((static_cast<int32_t>(a) + static_cast<int32_t>(b)) / 2));
    }
    return out;
}

VoiceChatManager::Quality VoiceChatManager::computeSendQuality() const {
    auto mode = Mod::get()->getSettingValue<std::string>("voice-quality");
    if (mode == "Low") return Quality::Low;
    if (mode == "High") return Quality::High;
    // Auto: use ping/connection hints. If ping is high or unstable, lower quality.
    auto& session = SessionManager::get();
    if (!session.isInSession()) return Quality::High;
    int ping = 0;
    if (auto p = session.getPlayer(session.getLocalPlayerId())) {
        ping = p->ping;
    }
    // If we don't know our ping (client), look at host/player 0 entry
    if (ping <= 0) {
        if (auto host = session.getPlayer(0)) ping = host->ping;
    }
    if (ping >= 220) return Quality::Low;
    return Quality::High;
}

void VoiceChatManager::onVoicePacket(int fromPlayerId, const uint8_t* data, size_t len) {
    // payload: [seq:u32][samples:u16][pcm16...][quality:u8 optional]
    if (len < 6) return;
    if (isPlayerMuted(fromPlayerId)) return;

    uint32_t seq;
    uint16_t sampleCount;
    std::memcpy(&seq, data, 4);
    std::memcpy(&sampleCount, data + 4, 2);
    size_t expected = 6 + static_cast<size_t>(sampleCount) * sizeof(int16_t);
    if (sampleCount == 0 || sampleCount > 4096) return;
    if (len < expected) return;

    Quality quality = Quality::High;
    if (len >= expected + 1) {
        uint8_t q = data[expected];
        if (q == static_cast<uint8_t>(Quality::Low)) quality = Quality::Low;
    }

    auto* samples = reinterpret_cast<const int16_t*>(data + 6);
    std::vector<int16_t> pcm(samples, samples + sampleCount);
    if (quality == Quality::Low) {
        // sender downsampled to 8k; upsample back to device rate
        pcm = upsample2(pcm.data(), pcm.size());
    }

    // Proximity attenuation (level-space distance between cursors)
    float gain = 1.0f;
    bool proximityEnabled = Mod::get()->getSettingValue<bool>("voice-proximity");
    if (proximityEnabled) {
        auto& session = SessionManager::get();
        auto local = session.getPlayer(session.getLocalPlayerId());
        auto remote = session.getPlayer(fromPlayerId);
        if (local && remote) {
            float dx = local->cursorX - remote->cursorX;
            float dy = local->cursorY - remote->cursorY;
            float dist = std::sqrt(dx * dx + dy * dy);
            float fullRange = static_cast<float>(Mod::get()->getSettingValue<double>("voice-proximity-full"));
            float fadeRange = static_cast<float>(Mod::get()->getSettingValue<double>("voice-proximity-fade"));
            if (fullRange < 50.f) fullRange = 50.f;
            if (fadeRange < fullRange + 50.f) fadeRange = fullRange + 300.f;
            if (dist <= fullRange) gain = 1.0f;
            else if (dist >= fadeRange) gain = 0.0f;
            else gain = 1.0f - ((dist - fullRange) / (fadeRange - fullRange));
        }
    }

    // simple RMS for visualizer (pre-gain)
    float level = 0.f;
    {
        double sum = 0.0;
        size_t n = std::min<size_t>(pcm.size(), 320);
        for (size_t i = 0; i < n; ++i) {
            double v = static_cast<double>(pcm[i]) / 32768.0;
            sum += v * v;
        }
        level = static_cast<float>(std::sqrt(sum / std::max<size_t>(1, n)));
    }
    {
        std::lock_guard<std::mutex> lock(m_speakingMutex);
        m_lastSpeakTime[fromPlayerId] = std::chrono::steady_clock::now();
        m_lastLevel[fromPlayerId] = level * std::max(gain, 0.05f);
    }

    if (gain <= 0.001f) return;
    if (gain < 0.999f) applyGain(pcm.data(), pcm.size(), gain);

    // Determine queue cap based on network conditions to limit latency.
    size_t maxQueue = SAMPLE_RATE / 2; // 500ms default
    auto mode = Mod::get()->getSettingValue<std::string>("voice-quality");
    if (mode == "Low") maxQueue = SAMPLE_RATE / 5; // 200ms
    else if (mode == "Auto") {
        // if ping is bad keep queue small
        auto& session = SessionManager::get();
        int ping = 0;
        if (auto p = session.getPlayer(session.getLocalPlayerId())) ping = p->ping;
        if (ping <= 0) { if (auto host = session.getPlayer(0)) ping = host->ping; }
        if (ping >= 220) maxQueue = SAMPLE_RATE / 5;
    }

    std::lock_guard<std::mutex> lock(g_playbackMutex);
    auto& q = g_playbackQueues[fromPlayerId];
    // cap queue to limit latency / rubber-banding
    if (q.size() > maxQueue) {
        size_t keep = maxQueue / 2;
        if (q.size() > keep) {
            q.erase(q.begin(), q.begin() + static_cast<long>(q.size() - keep));
        } else {
            q.clear();
        }
    }
    q.insert(q.end(), pcm.begin(), pcm.end());
}

void VoiceChatManager::pumpOutgoing() {
    if (!m_running.load() || m_muted.load()) return;
    if (!SessionManager::get().isInSession()) return;

    std::vector<int16_t> toSend;
    {
        std::lock_guard<std::mutex> lock(g_captureMutex);
        size_t want = FRAME_SAMPLES;
        if (g_captureQueue.size() < want) return;
        // send up to 5 frames per pump to catch up
        size_t take = std::min(g_captureQueue.size(), static_cast<size_t>(FRAME_SAMPLES * 5));
        // align to frame
        take = (take / FRAME_SAMPLES) * FRAME_SAMPLES;
        if (take == 0) return;
        toSend.assign(g_captureQueue.begin(), g_captureQueue.begin() + static_cast<long>(take));
        g_captureQueue.erase(g_captureQueue.begin(), g_captureQueue.begin() + static_cast<long>(take));
    }

    // mark local speaking
    {
        double sum = 0.0;
        size_t n = std::min(toSend.size(), static_cast<size_t>(FRAME_SAMPLES));
        for (size_t i = 0; i < n; ++i) {
            double v = static_cast<double>(toSend[i]) / 32768.0;
            sum += v * v;
        }
        float level = static_cast<float>(std::sqrt(sum / std::max<size_t>(1, n)));
        std::lock_guard<std::mutex> lock(m_speakingMutex);
        int localId = SessionManager::get().getLocalPlayerId();
        m_lastSpeakTime[localId] = std::chrono::steady_clock::now();
        m_lastLevel[localId] = level;
    }

    auto quality = computeSendQuality();

    for (size_t off = 0; off < toSend.size(); off += FRAME_SAMPLES) {
        uint32_t seq = m_seq.fetch_add(1);
        const int16_t* framePtr = toSend.data() + off;
        size_t frameCount = FRAME_SAMPLES;

        std::vector<int16_t> payload;
        if (quality == Quality::Low) {
            payload = downsample2(framePtr, frameCount); // 160 samples
        } else {
            payload.assign(framePtr, framePtr + frameCount);
        }

        uint16_t sampleCount = static_cast<uint16_t>(payload.size());
        proto::Writer w(2 + 4 + 2 + payload.size() * 2 + 1);
        w.writeOpcode(proto::Opcode::VoiceData);
        w.writeU32(seq);
        w.writeU16(sampleCount);
        w.writeBytes(reinterpret_cast<const uint8_t*>(payload.data()), payload.size() * sizeof(int16_t));
        w.writeU8(static_cast<uint8_t>(quality)); // optional trailing quality byte (backward compatible)
        P2PManager::get().send(w.takeData(), ChannelType::Unreliable);
    }
}

void VoiceChatManager::update(float dt) {
    (void)dt;
    if (!m_running.load()) return;
    // Drain capture queue to network (main thread pump)
    pumpOutgoing();
}

bool VoiceChatManager::isPlayerSpeaking(int playerId) const {
    std::lock_guard<std::mutex> lock(m_speakingMutex);
    auto it = m_lastSpeakTime.find(playerId);
    if (it == m_lastSpeakTime.end()) return false;
    auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - it->second).count();
    auto lvlIt = m_lastLevel.find(playerId);
    float lvl = (lvlIt != m_lastLevel.end()) ? lvlIt->second : 0.f;
    return age < 350 && lvl > 0.01f;
}

std::vector<std::pair<int, float>> VoiceChatManager::getRecentSpeakers(float windowSec) const {
    std::vector<std::pair<int, float>> out;
    std::lock_guard<std::mutex> lock(m_speakingMutex);
    auto now = std::chrono::steady_clock::now();
    for (auto const& [id, t] : m_lastSpeakTime) {
        float age = std::chrono::duration<float>(now - t).count();
        if (age <= windowSec) {
            float lvl = 0.f;
            auto it = m_lastLevel.find(id);
            if (it != m_lastLevel.end()) lvl = it->second;
            if (lvl > 0.01f) out.push_back({id, lvl});
        }
    }
    return out;
}

}

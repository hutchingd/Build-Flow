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

static void dataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    auto* self = static_cast<VoiceChatManager*>(pDevice->pUserData);
    if (!self) {
        if (pOutput) std::memset(pOutput, 0, frameCount * sizeof(int16_t));
        return;
    }

    // Capture
    if (pInput && !self->isMuted() && self->isRunning()) {
        auto* in = static_cast<const int16_t*>(pInput);
        // access internals via friend-like pattern not possible; use public-ish queue through function
        // We'll store via a global-ish approach: reinterpret_cast to manager and use mutex-protected members.
    }

    // Playback (mix)
    auto* out = static_cast<int16_t*>(pOutput);
    std::memset(out, 0, frameCount * sizeof(int16_t));
    // Mixing is done by reading from manager playback queues.
    // (actual mixing happens in pump via a static hook; we keep callback minimal)
    (void)self;
    (void)frameCount;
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
        if (q.empty()) continue;
        size_t n = std::min(samples, q.size());
        for (size_t i = 0; i < n; ++i) {
            int32_t mixed = static_cast<int32_t>(out[i]) + static_cast<int32_t>(q[i]);
            if (mixed > 32767) mixed = 32767;
            if (mixed < -32768) mixed = -32768;
            out[i] = static_cast<int16_t>(mixed);
        }
        q.erase(q.begin(), q.begin() + static_cast<long>(n));
        // prevent unbounded growth
        if (q.size() > VoiceChatManager::SAMPLE_RATE * 2) {
            q.erase(q.begin(), q.begin() + static_cast<long>(q.size() - VoiceChatManager::SAMPLE_RATE));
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

void VoiceChatManager::onVoicePacket(int fromPlayerId, const uint8_t* data, size_t len) {
    // payload: [seq:u32][samples:u16][pcm16...]
    if (len < 6) return;
    uint32_t seq;
    uint16_t sampleCount;
    std::memcpy(&seq, data, 4);
    std::memcpy(&sampleCount, data + 4, 2);
    size_t expected = 6 + static_cast<size_t>(sampleCount) * sizeof(int16_t);
    if (sampleCount == 0 || sampleCount > 2048) return;
    if (len < expected) return;

    auto* samples = reinterpret_cast<const int16_t*>(data + 6);

    // simple RMS for visualizer
    float level = 0.f;
    {
        double sum = 0.0;
        for (uint16_t i = 0; i < sampleCount; ++i) {
            double v = static_cast<double>(samples[i]) / 32768.0;
            sum += v * v;
        }
        level = static_cast<float>(std::sqrt(sum / std::max<uint16_t>(1, sampleCount)));
    }
    {
        std::lock_guard<std::mutex> lock(m_speakingMutex);
        m_lastSpeakTime[fromPlayerId] = std::chrono::steady_clock::now();
        m_lastLevel[fromPlayerId] = level;
    }

    std::lock_guard<std::mutex> lock(g_playbackMutex);
    auto& q = g_playbackQueues[fromPlayerId];
    // cap queue (~1 sec) to limit latency
    if (q.size() > SAMPLE_RATE) {
        q.clear();
    }
    q.insert(q.end(), samples, samples + sampleCount);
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

    for (size_t off = 0; off < toSend.size(); off += FRAME_SAMPLES) {
        uint16_t sampleCount = FRAME_SAMPLES;
        uint32_t seq = m_seq.fetch_add(1);

        proto::Writer w(2 + 4 + 2 + FRAME_SAMPLES * 2);
        w.writeOpcode(proto::Opcode::VoiceData);
        w.writeU32(seq);
        w.writeU16(sampleCount);
        w.writeBytes(reinterpret_cast<const uint8_t*>(toSend.data() + off), sampleCount * sizeof(int16_t));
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

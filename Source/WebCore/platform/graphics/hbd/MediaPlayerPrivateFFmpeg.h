/*
 * Direct FFmpeg multimedia backend for WebKit HBD/X11.
 * Decodes audio/video with libavformat/libavcodec/libswscale/libswresample,
 * paints video frames through cairo and outputs audio through ALSA.
 */

#pragma once

#if ENABLE(VIDEO)

#include "MediaPlayerPrivate.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <wtf/WeakPtr.h>

struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVStream;
struct AVPacket;
struct SwrContext;
struct SwsContext;
typedef struct _snd_pcm snd_pcm_t;

namespace WebCore {

class MediaPlayerPrivateFFmpeg final : public MediaPlayerPrivateInterface, public CanMakeWeakPtr<MediaPlayerPrivateFFmpeg, WeakPtrFactoryInitialization::Eager> {
    WTF_MAKE_FAST_ALLOCATED;
public:
    explicit MediaPlayerPrivateFFmpeg(MediaPlayer*);
    ~MediaPlayerPrivateFFmpeg() override;

    static void registerMediaEngine(MediaEngineRegistrar);

    void load(const String&) final;
    void cancelLoad() final;

    void prepareToPlay() final { }
    void play() final;
    void pause() final;

    PlatformLayer* platformLayer() const final { return nullptr; }
    FloatSize naturalSize() const final { return FloatSize(m_videoWidth.load(), m_videoHeight.load()); }

    bool hasVideo() const final { return m_hasVideo.load(); }
    bool hasAudio() const final { return m_hasAudio.load(); }

    void setPageIsVisible(bool) final { }

    float duration() const final { return static_cast<float>(m_duration.load()); }
    double durationDouble() const final { return m_duration.load(); }

    float currentTime() const final { return static_cast<float>(m_currentTime.load()); }
    double currentTimeDouble() const final { return m_currentTime.load(); }

    void seek(float time) final { seekDouble(time); }
    void seekDouble(double) final;
    bool seeking() const final { return m_seeking.load(); }

    void setRate(float rate) final { setRateDouble(rate); }
    void setRateDouble(double) final;
    double rate() const final { return m_rate.load(); }
    double effectiveRate() const final { return m_rate.load(); }

    bool paused() const final { return m_paused.load(); }

    void setVolume(float) final;
    void setVolumeDouble(double) final;
    void setMuted(bool) final;

    MediaPlayer::NetworkState networkState() const final { return m_networkState.load(); }
    MediaPlayer::ReadyState readyState() const final { return m_readyState.load(); }

    float maxTimeSeekable() const final { return duration(); }
    std::unique_ptr<PlatformTimeRanges> buffered() const final;

    bool didLoadingProgress() const final;
    unsigned long long totalBytes() const final { return 0; }
    void setSize(const IntSize& size) final { m_size = size; }

    void paint(GraphicsContext&, const FloatRect&) final;

    void setPreload(MediaPlayer::Preload) final { }
    bool hasAvailableVideoFrame() const final { return m_hasVideoFrame.load(); }
    bool supportsAcceleratedRendering() const final { return false; }
    bool ended() const final { return m_ended.load(); }

    String engineDescription() const final { return "FFmpeg"_s; }

private:
    class MediaPlayerFactoryFFmpeg;
    friend class MediaPlayerFactoryFFmpeg;

    static void getSupportedTypes(HashSet<String, ASCIICaseInsensitiveHash>&);
    static int interruptCallback(void*);
    static MediaPlayer::SupportsType supportsType(const MediaEngineSupportParameters&);

    void decodeThreadMain(std::string url, WeakPtr<MediaPlayerPrivateFFmpeg>);
    bool waitForPresentation(double ptsSeconds, uint64_t epoch, std::chrono::steady_clock::time_point playStart, double playStartPts);
    void stopThread();

    MediaPlayer* m_player { nullptr };
    IntSize m_size;

    std::thread m_thread;
    mutable std::mutex m_stateMutex;
    std::condition_variable m_cv;

    std::atomic<bool> m_abort { false };
    std::atomic<bool> m_paused { true };
    std::atomic<bool> m_ended { false };
    std::atomic<bool> m_seeking { false };
    std::atomic<bool> m_seekPending { false };
    std::atomic<double> m_pendingSeekTime { 0 };
    std::atomic<double> m_currentTime { 0 };
    std::atomic<double> m_duration { 0 };
    std::atomic<double> m_rate { 1 };
    std::atomic<float> m_volume { 1 };
    std::atomic<bool> m_muted { false };
    std::atomic<uint64_t> m_playbackEpoch { 1 };
    mutable std::atomic<bool> m_loadingProgress { false };

    std::atomic<bool> m_hasVideo { false };
    std::atomic<bool> m_hasAudio { false };
    std::atomic<int> m_videoWidth { 0 };
    std::atomic<int> m_videoHeight { 0 };
    std::atomic<MediaPlayer::NetworkState> m_networkState { MediaPlayer::NetworkState::Empty };
    std::atomic<MediaPlayer::ReadyState> m_readyState { MediaPlayer::ReadyState::HaveNothing };

    std::mutex m_frameMutex;
    std::vector<uint8_t> m_frameBGRA;
    int m_frameWidth { 0 };
    int m_frameHeight { 0 };
    std::atomic<bool> m_hasVideoFrame { false };
};

} // namespace WebCore

#endif // ENABLE(VIDEO)
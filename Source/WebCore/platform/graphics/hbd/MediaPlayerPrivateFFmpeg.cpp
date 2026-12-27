/*
 * Direct FFmpeg multimedia backend for WebKit HBD/X11.
 */

#include "config.h"
#include "MediaPlayerPrivateFFmpeg.h"

#if ENABLE(VIDEO)

#include "GraphicsContext.h"
#include "GraphicsContextCairo.h"
#include "MediaPlayer.h"
#include "MediaPlayerEnums.h"
#include "MediaPlayerPrivate.h"
#include "PlatformTimeRanges.h"
#include <wtf/StdLibExtras.h>
#include <wtf/text/CString.h>

#include <alsa/asoundlib.h>
#include <cairo.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/samplefmt.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <mutex>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace WebCore {

using namespace std::chrono_literals;

namespace {

// FFmpeg and ALSA are only needed by the media playback engine.  Loading them
// lazily keeps non-media processes (UIProcess, NetworkProcess and pages
// without media) from mapping and relocating these libraries at startup.
bool ensureFFmpegLoaded()
{
    static std::once_flag once;
    static bool loaded = false;
    std::call_once(once, [] {
        static const char* const libraries[] = {
            "libswresample.so.3",
            "libswscale.so.5",
            "libavutil.so.56",
            "libavcodec.so.58",
            "libavformat.so.58",
            "libasound.so.2",
        };
        for (const char* library : libraries) {
            if (!dlopen(library, RTLD_NOW | RTLD_GLOBAL)) {
                fprintf(stderr, "xwebkit: failed to load %s: %s\n", library, dlerror());
                return;
            }
        }
        av_log_set_level(AV_LOG_ERROR);
        loaded = true;
    });
    return loaded;
}

} // namespace

int MediaPlayerPrivateFFmpeg::interruptCallback(void* opaque)
{
    auto* self = static_cast<MediaPlayerPrivateFFmpeg*>(opaque);
    return self && self->m_abort.load() ? 1 : 0;
}

class MediaPlayerPrivateFFmpeg::MediaPlayerFactoryFFmpeg final : public MediaPlayerFactory {
private:
    MediaPlayerEnums::MediaEngineIdentifier identifier() const final { return MediaPlayerEnums::MediaEngineIdentifier::FFmpeg; }

    std::unique_ptr<MediaPlayerPrivateInterface> createMediaEnginePlayer(MediaPlayer* player) const final
    {
        return makeUnique<MediaPlayerPrivateFFmpeg>(player);
    }

    void getSupportedTypes(HashSet<String, ASCIICaseInsensitiveHash>& types) const final
    {
        MediaPlayerPrivateFFmpeg::getSupportedTypes(types);
    }

    MediaPlayer::SupportsType supportsTypeAndCodecs(const MediaEngineSupportParameters& parameters) const final
    {
        return MediaPlayerPrivateFFmpeg::supportsType(parameters);
    }
};

void MediaPlayerPrivateFFmpeg::registerMediaEngine(MediaEngineRegistrar registrar)
{
    registrar(makeUnique<MediaPlayerFactoryFFmpeg>());
}

MediaPlayerPrivateFFmpeg::MediaPlayerPrivateFFmpeg(MediaPlayer* player)
    : m_player(player)
{
}

MediaPlayerPrivateFFmpeg::~MediaPlayerPrivateFFmpeg()
{
    stopThread();
#if defined(__GLIBC__)
    // The decoder frees large per-playback buffers on its worker thread;
    // return the freed glibc heap pages to the OS once it is gone.
    malloc_trim(0);
#endif
}

void MediaPlayerPrivateFFmpeg::stopThread()
{
    m_abort.store(true);
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void MediaPlayerPrivateFFmpeg::getSupportedTypes(HashSet<String, ASCIICaseInsensitiveHash>& types)
{
    static const char* const supportedTypes[] = {
        "video/mp4", "video/webm", "video/ogg", "video/x-matroska", "video/quicktime",
        "video/x-msvideo", "video/mpeg", "video/3gpp", "video/x-flv",
        "audio/mp4", "audio/mpeg", "audio/ogg", "audio/wav", "audio/x-wav", "audio/aac",
        "audio/flac", "audio/webm", "audio/x-matroska"
    };
    for (auto* type : supportedTypes)
        types.add(String::fromUTF8(type));
}

MediaPlayer::SupportsType MediaPlayerPrivateFFmpeg::supportsType(const MediaEngineSupportParameters& parameters)
{
    auto containerType = parameters.type.containerType();

    if (containerType.isEmpty())
        return MediaPlayer::SupportsType::MayBeSupported;

    if (containerType.startsWith("video/"_s) || containerType.startsWith("audio/"_s))
        return MediaPlayer::SupportsType::MayBeSupported;

    return MediaPlayer::SupportsType::IsNotSupported;
}

void MediaPlayerPrivateFFmpeg::load(const String& url)
{
    stopThread();
#if defined(__GLIBC__)
    malloc_trim(0);
#endif

    if (!ensureFFmpegLoaded()) {
        m_networkState.store(MediaPlayer::NetworkState::NetworkError);
        m_readyState.store(MediaPlayer::ReadyState::HaveNothing);
        if (m_player) {
            m_player->networkStateChanged();
            m_player->readyStateChanged();
        }
        return;
    }

    m_abort.store(false);
    m_paused.store(true);
    m_ended.store(false);
    m_seeking.store(false);
    m_seekPending.store(false);
    m_currentTime.store(0);
    m_duration.store(0);
    m_hasVideo.store(false);
    m_hasAudio.store(false);
    m_hasVideoFrame.store(false);
    m_videoWidth.store(0);
    m_videoHeight.store(0);
    m_loadingProgress.store(false);
    m_networkState.store(MediaPlayer::NetworkState::Loading);
    m_readyState.store(MediaPlayer::ReadyState::HaveNothing);
    m_playbackEpoch.fetch_add(1);
    {
        std::lock_guard<std::mutex> lock(m_frameMutex);
        m_frameBGRA.clear();
        m_frameWidth = 0;
        m_frameHeight = 0;
    }

    if (m_player)
        m_player->networkStateChanged();

    std::string urlString = url.utf8().data();
    WeakPtr<MediaPlayerPrivateFFmpeg> weakThis = makeWeakPtr(*this);
    m_thread = std::thread([this, urlString, weakThis] {
        decodeThreadMain(urlString, weakThis);
    });
}

void MediaPlayerPrivateFFmpeg::cancelLoad()
{
    stopThread();
#if defined(__GLIBC__)
    malloc_trim(0);
#endif
    m_abort.store(true);
    m_paused.store(true);
    m_hasVideoFrame.store(false);
    m_networkState.store(MediaPlayer::NetworkState::Empty);
    m_readyState.store(MediaPlayer::ReadyState::HaveNothing);
    if (m_player) {
        m_player->networkStateChanged();
        m_player->readyStateChanged();
    }
}

void MediaPlayerPrivateFFmpeg::play()
{
    if (m_ended.load()) {
        m_ended.store(false);
        m_pendingSeekTime.store(0);
        m_seekPending.store(true);
    }
    m_paused.store(false);
    m_playbackEpoch.fetch_add(1);
    m_cv.notify_all();
    if (m_player)
        m_player->playbackStateChanged();
}

void MediaPlayerPrivateFFmpeg::pause()
{
    m_paused.store(true);
    m_playbackEpoch.fetch_add(1);
    m_cv.notify_all();
    if (m_player)
        m_player->playbackStateChanged();
}

void MediaPlayerPrivateFFmpeg::seekDouble(double time)
{
    double duration = m_duration.load();
    if (duration > 0)
        time = std::clamp(time, 0.0, duration);
    else
        time = std::max(0.0, time);

    m_pendingSeekTime.store(time);
    m_seekPending.store(true);
    m_seeking.store(true);
    m_ended.store(false);
    m_playbackEpoch.fetch_add(1);
    m_cv.notify_all();
}

void MediaPlayerPrivateFFmpeg::setRateDouble(double rate)
{
    if (rate == 0)
        rate = 1;
    m_rate.store(rate);
    if (m_player)
        m_player->rateChanged();
}

void MediaPlayerPrivateFFmpeg::setVolume(float volume)
{
    m_volume.store(volume);
    if (m_player)
        m_player->volumeChanged(volume);
}

void MediaPlayerPrivateFFmpeg::setVolumeDouble(double volume)
{
    setVolume(static_cast<float>(volume));
}

void MediaPlayerPrivateFFmpeg::setMuted(bool muted)
{
    m_muted.store(muted);
    if (m_player)
        m_player->muteChanged(muted);
}

std::unique_ptr<PlatformTimeRanges> MediaPlayerPrivateFFmpeg::buffered() const
{
    auto ranges = makeUnique<PlatformTimeRanges>();
    double duration = m_duration.load();
    if (duration > 0)
        ranges->add(MediaTime::createWithDouble(0), MediaTime::createWithDouble(duration));
    return ranges;
}

bool MediaPlayerPrivateFFmpeg::didLoadingProgress() const
{
    return m_loadingProgress.exchange(false);
}

bool MediaPlayerPrivateFFmpeg::waitForPresentation(double ptsSeconds, uint64_t epoch, std::chrono::steady_clock::time_point playStart, double playStartPts)
{
    if (m_abort.load() || m_paused.load() || m_seekPending.load() || m_playbackEpoch.load() != epoch)
        return false;

    double rate = m_rate.load();
    if (rate <= 0)
        rate = 1;

    auto deadline = playStart + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>((ptsSeconds - playStartPts) / rate));
    while (true) {
        if (m_abort.load() || m_paused.load() || m_seekPending.load() || m_playbackEpoch.load() != epoch)
            return false;
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline)
            return true;
        std::unique_lock<std::mutex> lock(m_stateMutex);
        m_cv.wait_until(lock, std::min(deadline, now + 50ms));
    }
}

void MediaPlayerPrivateFFmpeg::decodeThreadMain(std::string urlString, WeakPtr<MediaPlayerPrivateFFmpeg> weakThis)
{
    std::string openUrl = urlString;
    if (openUrl.rfind("file://", 0) == 0)
        openUrl = openUrl.substr(7);

    AVFormatContext* formatContext = nullptr;
    formatContext = avformat_alloc_context();
    if (!formatContext) {
        callOnMainThread([weakThis] {
            if (auto* self = weakThis.get()) {
                self->m_networkState.store(MediaPlayer::NetworkState::NetworkError);
                self->m_readyState.store(MediaPlayer::ReadyState::HaveNothing);
                if (self->m_player) {
                    self->m_player->networkStateChanged();
                    self->m_player->readyStateChanged();
                }
            }
        });
        return;
    }
    AVIOInterruptCB interrupt = { MediaPlayerPrivateFFmpeg::interruptCallback, this };
    formatContext->interrupt_callback = interrupt;

    int ret = avformat_open_input(&formatContext, openUrl.c_str(), nullptr, nullptr);
    if (ret < 0) {
        callOnMainThread([weakThis] {
            if (auto* self = weakThis.get()) {
                self->m_networkState.store(MediaPlayer::NetworkState::NetworkError);
                self->m_readyState.store(MediaPlayer::ReadyState::HaveNothing);
                if (self->m_player) {
                    self->m_player->networkStateChanged();
                    self->m_player->readyStateChanged();
                }
            }
        });
        return;
    }

    if (avformat_find_stream_info(formatContext, nullptr) < 0) {
        avformat_close_input(&formatContext);
        callOnMainThread([weakThis] {
            if (auto* self = weakThis.get()) {
                self->m_networkState.store(MediaPlayer::NetworkState::NetworkError);
                if (self->m_player)
                    self->m_player->networkStateChanged();
            }
        });
        return;
    }

    AVCodec* videoCodec = nullptr;
    AVCodec* audioCodec = nullptr;
    int videoStreamIndex = av_find_best_stream(formatContext, AVMEDIA_TYPE_VIDEO, -1, -1, &videoCodec, 0);
    int audioStreamIndex = av_find_best_stream(formatContext, AVMEDIA_TYPE_AUDIO, -1, -1, &audioCodec, 0);
    AVStream* videoStream = videoStreamIndex >= 0 ? formatContext->streams[videoStreamIndex] : nullptr;
    AVStream* audioStream = audioStreamIndex >= 0 ? formatContext->streams[audioStreamIndex] : nullptr;

    AVCodecContext* videoContext = nullptr;
    if (videoStream && videoCodec) {
        videoContext = avcodec_alloc_context3(videoCodec);
        if (videoContext && avcodec_parameters_to_context(videoContext, videoStream->codecpar) >= 0) {
            videoContext->pkt_timebase = videoStream->time_base;
            if (avcodec_open2(videoContext, videoCodec, nullptr) < 0) {
                avcodec_free_context(&videoContext);
                videoStream = nullptr;
                videoCodec = nullptr;
            }
        } else {
            avcodec_free_context(&videoContext);
            videoStream = nullptr;
            videoCodec = nullptr;
        }
    }

    AVCodecContext* audioContext = nullptr;
    if (audioStream && audioCodec) {
        audioContext = avcodec_alloc_context3(audioCodec);
        if (audioContext && avcodec_parameters_to_context(audioContext, audioStream->codecpar) >= 0) {
            audioContext->pkt_timebase = audioStream->time_base;
            if (avcodec_open2(audioContext, audioCodec, nullptr) < 0) {
                avcodec_free_context(&audioContext);
                audioStream = nullptr;
                audioCodec = nullptr;
            }
        } else {
            avcodec_free_context(&audioContext);
            audioStream = nullptr;
            audioCodec = nullptr;
        }
    }

    double duration = 0;
    if (formatContext->duration != AV_NOPTS_VALUE)
        duration = formatContext->duration / static_cast<double>(AV_TIME_BASE);
    else if (videoStream && videoStream->duration != AV_NOPTS_VALUE)
        duration = videoStream->duration * av_q2d(videoStream->time_base);

    int width = videoContext ? videoContext->width : 0;
    int height = videoContext ? videoContext->height : 0;
    bool hasVideo = videoStream && videoContext && width > 0 && height > 0;
    bool hasAudio = audioStream && audioContext;

    m_duration.store(duration);
    m_videoWidth.store(width);
    m_videoHeight.store(height);
    m_hasVideo.store(hasVideo);
    m_hasAudio.store(hasAudio);

    callOnMainThread([weakThis] {
        if (auto* self = weakThis.get()) {
            self->m_networkState.store(MediaPlayer::NetworkState::Idle);
            self->m_readyState.store(MediaPlayer::ReadyState::HaveEnoughData);
            if (self->m_player) {
                self->m_player->networkStateChanged();
                self->m_player->durationChanged();
                self->m_player->sizeChanged();
                self->m_player->readyStateChanged();
            }
        }
    });

    // Video conversion context (always BGRA so cairo ARGB32 can blit it directly).
    SwsContext* swsContext = nullptr;
    if (hasVideo)
        swsContext = sws_getContext(width, height, videoContext->pix_fmt, width, height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);

    // Audio output: ALSA + swresample. Opened lazily so muted playback does
    // not allocate an audio device or decode audio packets. When no device
    // exists, audio packets are decoded/ignored gracefully.
    snd_pcm_t* pcm = nullptr;
    SwrContext* swrContext = nullptr;
    bool audioOutputTried = false;
    constexpr int kAudioSampleRate = 44100;
    constexpr int kAudioChannels = 2;
    auto openAudioOutput = [&] {
        if (!hasAudio || !audioContext || (pcm && swrContext))
            return;
        if (!pcm) {
            if (snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0) < 0)
                pcm = nullptr;
            else if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, kAudioChannels, kAudioSampleRate, 1, 200000) < 0) {
                snd_pcm_close(pcm);
                pcm = nullptr;
            }
        }
        if (pcm && !swrContext) {
            uint64_t inLayout = audioContext->channel_layout;
            if (!inLayout)
                inLayout = av_get_default_channel_layout(audioContext->channels);
            swrContext = swr_alloc_set_opts(nullptr,
                AV_CH_LAYOUT_STEREO, AV_SAMPLE_FMT_S16, kAudioSampleRate,
                inLayout, audioContext->sample_fmt, audioContext->sample_rate,
                0, nullptr);
            if (!swrContext || swr_init(swrContext) < 0) {
                if (swrContext)
                    swr_free(&swrContext);
                swrContext = nullptr;
            }
        }
    };
    if (hasAudio && !m_muted.load()) {
        audioOutputTried = true;
        openAudioOutput();
    }

    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();

    auto releaseDecoders = [&] {
        if (swsContext) {
            sws_freeContext(swsContext);
            swsContext = nullptr;
        }
        if (swrContext)
            swr_free(&swrContext);
        if (pcm) {
            snd_pcm_drop(pcm);
            snd_pcm_close(pcm);
            pcm = nullptr;
        }
        if (videoContext)
            avcodec_free_context(&videoContext);
        if (audioContext)
            avcodec_free_context(&audioContext);
#if defined(__GLIBC__)
        malloc_trim(0);
#endif
    };

    auto reopenDecoders = [&] {
        if (hasVideo) {
            if (!videoContext) {
                videoContext = avcodec_alloc_context3(videoCodec);
                if (!videoContext || avcodec_parameters_to_context(videoContext, videoStream->codecpar) < 0) {
                    if (videoContext)
                        avcodec_free_context(&videoContext);
                    videoContext = nullptr;
                    return;
                }
                videoContext->pkt_timebase = videoStream->time_base;
                if (avcodec_open2(videoContext, videoCodec, nullptr) < 0) {
                    avcodec_free_context(&videoContext);
                    videoContext = nullptr;
                    return;
                }
            }
            if (!swsContext)
                swsContext = sws_getContext(width, height, videoContext->pix_fmt, width, height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        }
        if (hasAudio) {
            if (!audioContext) {
                audioContext = avcodec_alloc_context3(audioCodec);
                if (!audioContext || avcodec_parameters_to_context(audioContext, audioStream->codecpar) < 0) {
                    if (audioContext)
                        avcodec_free_context(&audioContext);
                    audioContext = nullptr;
                    return;
                }
                audioContext->pkt_timebase = audioStream->time_base;
                if (avcodec_open2(audioContext, audioCodec, nullptr) < 0) {
                    avcodec_free_context(&audioContext);
                    audioContext = nullptr;
                    return;
                }
            }
            if (!swrContext && !m_muted.load()) {
                audioOutputTried = true;
                openAudioOutput();
            }
        }
    };

    double videoStartTime = 0;
    if (videoStream && videoStream->start_time != AV_NOPTS_VALUE)
        videoStartTime = videoStream->start_time * av_q2d(videoStream->time_base);

    uint64_t epochSeen = 0;
    auto playStart = std::chrono::steady_clock::now();
    double playStartPts = 0;
    bool hasPresentedPausedFrame = false;
    bool eof = false;
    double lastPts = 0;
    double seekTarget = -1;
    bool awaitingSeekFrame = false;

    auto updateEpochClock = [&] {
        uint64_t epoch = m_playbackEpoch.load();
        if (epoch != epochSeen) {
            epochSeen = epoch;
            playStart = std::chrono::steady_clock::now();
            playStartPts = m_currentTime.load();
        }
    };

    while (!m_abort.load()) {
        if (m_seekPending.exchange(false)) {
            reopenDecoders();
            double target = m_pendingSeekTime.load();
            int64_t targetTs = static_cast<int64_t>(target * AV_TIME_BASE);
            av_seek_frame(formatContext, -1, targetTs, AVSEEK_FLAG_BACKWARD);
            if (videoContext)
                avcodec_flush_buffers(videoContext);
            if (audioContext)
                avcodec_flush_buffers(audioContext);
            if (pcm)
                snd_pcm_drop(pcm);
            if (swrContext)
                swr_convert(swrContext, nullptr, 0, nullptr, 0);
            m_currentTime.store(target);
            lastPts = target;
            hasPresentedPausedFrame = false;
            eof = false;
            m_ended.store(false);
            seekTarget = target;
            awaitingSeekFrame = hasVideo;
            epochSeen = 0;
            if (!hasVideo) {
                m_seeking.store(false);
                callOnMainThread([weakThis] {
                    if (auto* self = weakThis.get()) {
                        if (self->m_player)
                            self->m_player->timeChanged();
                    }
                });
            }
            continue;
        }

        if (m_paused.load() || eof) {
            if (!eof && hasVideo && !hasPresentedPausedFrame)
                ; // Keep reading until the first frame after load/seek is shown.
            else {
                std::unique_lock<std::mutex> lock(m_stateMutex);
                m_cv.wait_for(lock, 50ms, [this] {
                    return m_abort.load() || !m_paused.load() || m_seekPending.load();
                });
                continue;
            }
        }

        updateEpochClock();

        int readResult = av_read_frame(formatContext, packet);
        if (readResult == AVERROR_EOF) {
            eof = true;
            m_loadingProgress.store(false);
            bool naturallyEnded = !m_paused.load();
            if (awaitingSeekFrame) {
                awaitingSeekFrame = false;
                if (seekTarget >= 0) {
                    double finalTime = m_duration.load() > 0 ? std::min(seekTarget, m_duration.load()) : lastPts;
                    m_currentTime.store(finalTime);
                }
                m_seeking.store(false);
            }
            if (naturallyEnded) {
                m_ended.store(true);
                m_paused.store(true);
                double finalTime = m_duration.load() > 0 ? m_duration.load() : lastPts;
                m_currentTime.store(finalTime);
            }
            // The last frame stays in m_frameBGRA; drop codec/audio/convert
            // buffers now and reopen them lazily on replay or seek.
            releaseDecoders();
            callOnMainThread([weakThis, naturallyEnded] {
                if (auto* self = weakThis.get()) {
                    if (self->m_player) {
                        self->m_player->timeChanged();
                        if (naturallyEnded) {
                            self->m_player->playbackStateChanged();
                            self->m_player->readyStateChanged();
                        }
                    }
                }
            });
            continue;
        }

        if (readResult < 0) {
            if (m_abort.load())
                break;
            std::unique_lock<std::mutex> lock(m_stateMutex);
            m_cv.wait_for(lock, 10ms);
            continue;
        }

        m_loadingProgress.store(true);

        if (hasVideo && packet->stream_index == videoStreamIndex && videoContext) {
            if (avcodec_send_packet(videoContext, packet) >= 0) {
                while (avcodec_receive_frame(videoContext, frame) == 0) {
                    if (m_abort.load() || m_seekPending.load())
                        break;

                    double pts = lastPts;
                    if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
                        pts = frame->best_effort_timestamp * av_q2d(videoStream->time_base) - videoStartTime;
                    pts = std::max(0.0, pts);

                    if (awaitingSeekFrame && pts + 0.001 < seekTarget) {
                        av_frame_unref(frame);
                        continue;
                    }

                    bool playing = !m_paused.load();
                    if (playing) {
                        if (!waitForPresentation(pts, epochSeen, playStart, playStartPts)) {
                            av_frame_unref(frame);
                            break;
                        }
                    } else if (hasPresentedPausedFrame) {
                        av_frame_unref(frame);
                        break;
                    }

                    if (swsContext) {
                        bool firstFrame = !m_hasVideoFrame.load();
                        {
                            std::lock_guard<std::mutex> lock(m_frameMutex);
                            if (m_frameBGRA.size() != static_cast<size_t>(width) * height * 4)
                                m_frameBGRA.resize(static_cast<size_t>(width) * height * 4);
                            uint8_t* dstData[4] = { m_frameBGRA.data(), nullptr, nullptr, nullptr };
                            int dstLinesize[4] = { width * 4, 0, 0, 0 };
                            sws_scale(swsContext, frame->data, frame->linesize, 0, height, dstData, dstLinesize);
                            m_frameWidth = width;
                            m_frameHeight = height;
                        }
                        m_hasVideoFrame.store(true);
                        m_currentTime.store(pts);
                        lastPts = pts;
                        hasPresentedPausedFrame = true;
                        if (awaitingSeekFrame) {
                            awaitingSeekFrame = false;
                            seekTarget = -1;
                            m_seeking.store(false);
                        }

                        callOnMainThread([weakThis, firstFrame] {
                            if (auto* self = weakThis.get()) {
                                if (self->m_player) {
                                    if (firstFrame)
                                        self->m_player->firstVideoFrameAvailable();
                                    self->m_player->repaint();
                                    self->m_player->timeChanged();
                                }
                            }
                        });
                    }
                    av_frame_unref(frame);
                }
            }
        } else if (hasAudio && !m_paused.load() && !awaitingSeekFrame && packet->stream_index == audioStreamIndex && audioContext) {
            if (!m_muted.load() && !audioOutputTried) {
                audioOutputTried = true;
                openAudioOutput();
            }
            if (!m_muted.load() && pcm && swrContext && avcodec_send_packet(audioContext, packet) >= 0) {
                while (avcodec_receive_frame(audioContext, frame) == 0) {
                    if (m_abort.load() || m_seekPending.load()) {
                        av_frame_unref(frame);
                        break;
                    }
                    int outSamples = swr_get_out_samples(swrContext, frame->nb_samples);
                    if (outSamples > 0) {
                        uint8_t* outData[1] = { nullptr };
                        int outLinesize = 0;
                        if (av_samples_alloc(outData, &outLinesize, kAudioChannels, outSamples, AV_SAMPLE_FMT_S16, 1) >= 0) {
                            int converted = swr_convert(swrContext, outData, outSamples, const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
                            if (converted > 0) {
                                float gain = m_muted.load() ? 0.0f : m_volume.load();
                                if (gain != 1.0f) {
                                    auto* samples = reinterpret_cast<int16_t*>(outData[0]);
                                    for (int i = 0; i < converted * kAudioChannels; ++i)
                                        samples[i] = static_cast<int16_t>(std::clamp(samples[i] * gain, -32768.0f, 32767.0f));
                                }
                                int written = 0;
                                while (written < converted && !m_abort.load() && !m_seekPending.load()) {
                                    int n = snd_pcm_writei(pcm, outData[0] + written * kAudioChannels * 2, converted - written);
                                    if (n < 0) {
                                        if (n == -EPIPE) {
                                            snd_pcm_prepare(pcm);
                                            continue;
                                        }
                                        if (n == -EAGAIN) {
                                            snd_pcm_wait(pcm, 20);
                                            continue;
                                        }
                                        break;
                                    }
                                    written += n;
                                }
                            }
                            av_freep(&outData[0]);
                        }
                    }
                    av_frame_unref(frame);
                }
            }
        }

        av_packet_unref(packet);
    }

    if (swsContext)
        sws_freeContext(swsContext);
    if (swrContext)
        swr_free(&swrContext);
    if (pcm) {
        snd_pcm_drop(pcm);
        snd_pcm_close(pcm);
    }
    if (frame)
        av_frame_free(&frame);
    if (packet)
        av_packet_free(&packet);
    if (videoContext)
        avcodec_free_context(&videoContext);
    if (audioContext)
        avcodec_free_context(&audioContext);
    if (formatContext)
        avformat_close_input(&formatContext);
}

void MediaPlayerPrivateFFmpeg::paint(GraphicsContext& context, const FloatRect& rect)
{
    std::lock_guard<std::mutex> lock(m_frameMutex);
    if (m_frameBGRA.empty() || m_frameWidth <= 0 || m_frameHeight <= 0 || rect.isEmpty())
        return;

    auto* platformContext = context.platformContext();
    if (!platformContext)
        return;
    cairo_t* cr = platformContext->cr();
    if (!cr)
        return;

    cairo_surface_t* surface = cairo_image_surface_create_for_data(m_frameBGRA.data(), CAIRO_FORMAT_ARGB32, m_frameWidth, m_frameHeight, m_frameWidth * 4);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return;
    }

    cairo_save(cr);
    cairo_rectangle(cr, rect.x(), rect.y(), rect.width(), rect.height());
    cairo_clip(cr);
    cairo_translate(cr, rect.x(), rect.y());
    cairo_scale(cr, rect.width() / m_frameWidth, rect.height() / m_frameHeight);
    cairo_set_source_surface(cr, surface, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_surface_destroy(surface);
}

} // namespace WebCore

#endif // ENABLE(VIDEO)
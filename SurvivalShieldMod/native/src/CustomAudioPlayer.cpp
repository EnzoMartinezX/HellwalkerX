#include "CustomAudioPlayer.hpp"
#include "MusicController.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propidl.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace survival_shield {
namespace {

template <class T>
void SafeRelease(T*& ptr) noexcept {
    if (ptr != nullptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

struct ComScope {
    HRESULT hr = E_FAIL;
    explicit ComScope(DWORD coinit = COINIT_MULTITHREADED) noexcept {
        hr = CoInitializeEx(nullptr, coinit);
    }
    ~ComScope() {
        if (hr == S_OK || hr == S_FALSE) {
            CoUninitialize();
        }
    }
    bool Ok() const noexcept {
        return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
    }
};

struct MfScope {
    bool started = false;
    MfScope() noexcept {
        started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET));
    }
    ~MfScope() {
        if (started) {
            MFShutdown();
        }
    }
};

bool SetReaderPositionSec(IMFSourceReader* reader, double sec) noexcept {
    if (reader == nullptr) {
        return false;
    }
    PROPVARIANT var{};
    PropVariantInit(&var);
    var.vt = VT_I8;
    const double clamped = std::max(0.0, sec);
    var.hVal.QuadPart = static_cast<LONGLONG>(clamped * 10000000.0);
    const HRESULT hr = reader->SetCurrentPosition(GUID_NULL, var);
    PropVariantClear(&var);
    return SUCCEEDED(hr);
}

double ReadReaderDurationSec(IMFSourceReader* reader) noexcept {
    if (reader == nullptr) {
        return 0.0;
    }
    PROPVARIANT var{};
    PropVariantInit(&var);
    double dur = 0.0;
    if (SUCCEEDED(reader->GetPresentationAttribute(
            static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
            MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8) {
            dur = static_cast<double>(var.uhVal.QuadPart) / 10000000.0;
        } else if (var.vt == VT_I8) {
            dur = static_cast<double>(var.hVal.QuadPart) / 10000000.0;
        }
    }
    PropVariantClear(&var);
    return (std::isfinite(dur) && dur > 0.0) ? dur : 0.0;
}

bool ConfigureReaderFloatOutput(IMFSourceReader* reader,
                                UINT32 sampleRate,
                                UINT32 channels) noexcept {
    if (reader == nullptr) {
        return false;
    }
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE))) {
        return false;
    }
    IMFMediaType* outType = nullptr;
    if (FAILED(MFCreateMediaType(&outType))) {
        return false;
    }
    const UINT32 bitsPerSample = 32U;
    const UINT32 blockAlign = channels * (bitsPerSample / 8U);
    const UINT32 avgBytesPerSec = sampleRate * blockAlign;
    HRESULT hr = outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = outType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels);
    if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
    if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, blockAlign);
    if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, avgBytesPerSec);
    if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, bitsPerSample);
    if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    if (SUCCEEDED(hr)) {
        hr = reader->SetCurrentMediaType(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, outType);
    }
    SafeRelease(outType);
    return SUCCEEDED(hr);
}

bool DecodeNextFloatChunk(IMFSourceReader* reader,
                          std::vector<float>& outSamples,
                          UINT32 channels,
                          bool* outEof) noexcept {
    if (outEof != nullptr) {
        *outEof = false;
    }
    outSamples.clear();
    if (reader == nullptr || channels == 0U) {
        return false;
    }
    for (int tries = 0; tries < 8; ++tries) {
        DWORD streamIndex = 0;
        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample* sample = nullptr;
        const HRESULT hr = reader->ReadSample(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
            0, &streamIndex, &flags, &ts, &sample);
        if (FAILED(hr)) {
            SafeRelease(sample);
            return false;
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0U) {
            if (outEof != nullptr) {
                *outEof = true;
            }
        }
        if (sample == nullptr) {
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0U) {
                return true;
            }
            continue;
        }
        IMFMediaBuffer* buf = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf != nullptr) {
            BYTE* ptr = nullptr;
            DWORD lenBytes = 0;
            if (SUCCEEDED(buf->Lock(&ptr, nullptr, &lenBytes)) && ptr != nullptr && lenBytes > 0U) {
                const std::size_t frameBytes = static_cast<std::size_t>(channels) * sizeof(float);
                const std::size_t frames = lenBytes / frameBytes;
                const std::size_t floats = frames * channels;
                outSamples.resize(floats);
                std::memcpy(outSamples.data(), ptr, floats * sizeof(float));
                buf->Unlock();
            }
            SafeRelease(buf);
        }
        SafeRelease(sample);
        if (!outSamples.empty() || (outEof != nullptr && *outEof)) {
            return true;
        }
    }
    return true;
}

} // namespace

struct CustomAudioPlayer::Impl {
    enum class CommandType {
        None = 0,
        Play,
        Seek,
        PauseToggle,
        FadeOut,
        Stop,
        Quit,
    };

    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;

    // Pending command
    CommandType cmd = CommandType::None;
    std::uint64_t cmdSeq = 0ULL;
    std::wstring pendingFile;
    double pendingStartSec = 0.0;
    double pendingLoopEndSec = 0.0;
    bool pendingLoopEnabled = true;
    std::uint32_t pendingFadeMs = 300U;
    double pendingSeekSec = 0.0;
    bool pendingPaused = false;

    // Live loop / volume parameters (updated asynchronously on UI edits)
    std::atomic<double> liveStartSec{0.0};
    std::atomic<double> liveLoopEndSec{0.0};
    std::atomic<bool> liveLoopEnabled{true};
    std::atomic<float> volume01{0.80F};

    // Status snapshot
    CustomAudioStatus status;

    Impl() {
        worker = std::thread([this]() { ThreadMain(); });
    }

    ~Impl() {
        {
            std::lock_guard lock(mutex);
            cmd = CommandType::Quit;
            ++cmdSeq;
        }
        cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
    }

    void SetStatusError(std::wstring err) {
        std::lock_guard lock(mutex);
        status.playing = false;
        status.paused = false;
        status.lastError = std::move(err);
    }

    void ThreadMain() {
        ComScope com(COINIT_MULTITHREADED);
        MfScope mf;

        for (;;) {
            std::wstring file;
            double startSec = 0.0;
            double loopEndSec = 0.0;
            bool loopEnabled = true;
            std::uint32_t fadeInMs = 300U;
            std::uint64_t activeSeq = 0ULL;

            {
                std::unique_lock lock(mutex);
                cv.wait(lock, [this]() {
                    return cmd == CommandType::Quit || cmd == CommandType::Play;
                });
                if (cmd == CommandType::Quit) {
                    return;
                }
                file = pendingFile;
                startSec = pendingStartSec;
                loopEndSec = pendingLoopEndSec;
                loopEnabled = pendingLoopEnabled;
                fadeInMs = pendingFadeMs;
                activeSeq = cmdSeq;
                cmd = CommandType::None;
                liveStartSec.store(startSec, std::memory_order_relaxed);
                liveLoopEndSec.store(loopEndSec, std::memory_order_relaxed);
                liveLoopEnabled.store(loopEnabled, std::memory_order_relaxed);
                status.playing = true;
                status.paused = false;
                status.currentFile = file;
                status.currentSec = startSec;
                status.durationSec = 0.0;
                status.lastError.clear();
            }

            RunPlaybackSession(file, startSec, fadeInMs, activeSeq);
        }
    }

    void RunPlaybackSession(const std::wstring& filePath,
                            double initialStartSec,
                            std::uint32_t fadeInMs,
                            std::uint64_t sessionSeq) {
        // 1. Open WASAPI default render device
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* audioClient = nullptr;
        IAudioRenderClient* renderClient = nullptr;
        WAVEFORMATEX* mixFmt = nullptr;
        IMFSourceReader* reader = nullptr;
        HANDLE avrtHandle = nullptr;
        DWORD avrtTaskIdx = 0;

        auto cleanup = [&]() {
            if (audioClient != nullptr) {
                audioClient->Stop();
            }
            if (avrtHandle != nullptr) {
                AvRevertMmThreadCharacteristics(avrtHandle);
                avrtHandle = nullptr;
            }
            if (mixFmt != nullptr) {
                CoTaskMemFree(mixFmt);
                mixFmt = nullptr;
            }
            SafeRelease(renderClient);
            SafeRelease(audioClient);
            SafeRelease(device);
            SafeRelease(enumerator);
            SafeRelease(reader);
        };

        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator),
                                    reinterpret_cast<void**>(&enumerator))) ||
            FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
            FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&audioClient))) ||
            FAILED(audioClient->GetMixFormat(&mixFmt)) || mixFmt == nullptr) {
            SetStatusError(L"WASAPI audio endpoint unavailable");
            cleanup();
            return;
        }

        const UINT32 channels = std::max<UINT32>(1U, mixFmt->nChannels);
        const UINT32 sampleRate = std::max<UINT32>(8000U, mixFmt->nSamplesPerSec);

        // Request float32 mix format if mixFmt wasn't already IEEE float, keeping WASAPI happy.
        if (FAILED(audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0,
                                           600000 /* 60ms */, 0, mixFmt, nullptr))) {
            SetStatusError(L"IAudioClient::Initialize failed");
            cleanup();
            return;
        }

        UINT32 bufferFrames = 0U;
        if (FAILED(audioClient->GetBufferSize(&bufferFrames)) || bufferFrames == 0U ||
            FAILED(audioClient->GetService(__uuidof(IAudioRenderClient),
                                           reinterpret_cast<void**>(&renderClient)))) {
            SetStatusError(L"IAudioClient buffer/render service unavailable");
            cleanup();
            return;
        }

        const bool isInt16 = (mixFmt->wFormatTag == WAVE_FORMAT_PCM && mixFmt->wBitsPerSample == 16);

        // 2. Open Media Foundation IMFSourceReader
        if (FAILED(MFCreateSourceReaderFromURL(filePath.c_str(), nullptr, &reader)) ||
            !ConfigureReaderFloatOutput(reader, sampleRate, channels)) {
            SetStatusError(L"Cannot decode audio file (unsupported or missing)");
            cleanup();
            return;
        }

        const double durationSec = ReadReaderDurationSec(reader);
        double clampedStart = std::max(0.0, initialStartSec);
        if (durationSec > 0.5 && clampedStart >= durationSec) {
            clampedStart = std::max(0.0, durationSec - 1.0);
        }
        SetReaderPositionSec(reader, clampedStart);

        {
            std::lock_guard lock(mutex);
            status.durationSec = durationSec;
            status.currentSec = clampedStart;
        }

        avrtHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &avrtTaskIdx);
        if (FAILED(audioClient->Start())) {
            SetStatusError(L"IAudioClient::Start failed");
            cleanup();
            return;
        }

        std::vector<float> pcmQueue;
        std::size_t pcmReadFrame = 0U;
        std::vector<float> decodeScratch;
        bool readerEof = false;

        double segStartSec = clampedStart;
        std::uint64_t framesSinceSeek = 0ULL;
        bool paused = false;

        const std::size_t fadeInTotalFrames =
            static_cast<std::size_t>((fadeInMs * static_cast<std::uint64_t>(sampleRate)) / 1000ULL);
        std::size_t fadeInProgress = 0U;
        bool fadingOut = false;
        std::size_t fadeOutTotalFrames = 0U;
        std::size_t fadeOutProgress = 0U;
        std::size_t loopDeclickFrames = 0U;
        const std::size_t kLoopDeclickLen = static_cast<std::size_t>(sampleRate / 80U); // ~12ms

        auto performSeek = [&](double targetSec) {
            double clamped = std::max(0.0, targetSec);
            if (durationSec > 0.5) {
                clamped = std::clamp(clamped, 0.0, std::max(0.0, durationSec - 0.1));
            }
            reader->Flush(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM));
            SetReaderPositionSec(reader, clamped);
            pcmQueue.clear();
            pcmReadFrame = 0U;
            readerEof = false;
            segStartSec = clamped;
            framesSinceSeek = 0ULL;
            loopDeclickFrames = kLoopDeclickLen;
        };

        for (;;) {
            // Check pending control commands
            bool shouldExitSession = false;
            {
                std::lock_guard lock(mutex);
                if (cmd == CommandType::Quit || cmd == CommandType::Stop ||
                    (cmd == CommandType::Play && cmdSeq != sessionSeq)) {
                    shouldExitSession = true;
                } else if (cmd == CommandType::Seek) {
                    performSeek(pendingSeekSec);
                    status.currentSec = segStartSec;
                    cmd = CommandType::None;
                } else if (cmd == CommandType::PauseToggle) {
                    paused = pendingPaused;
                    status.paused = paused;
                    cmd = CommandType::None;
                } else if (cmd == CommandType::FadeOut) {
                    if (!fadingOut) {
                        fadingOut = true;
                        fadeOutTotalFrames = static_cast<std::size_t>(
                            std::max<std::uint64_t>(1ULL, (pendingFadeMs * static_cast<std::uint64_t>(sampleRate)) / 1000ULL));
                        fadeOutProgress = 0U;
                    }
                    cmd = CommandType::None;
                }
            }
            if (shouldExitSession) {
                break;
            }

            UINT32 padding = 0U;
            const HRESULT padHr = audioClient->GetCurrentPadding(&padding);
            if (FAILED(padHr)) {
                break; // Device lost/invalidated
            }
            const UINT32 availFrames = (bufferFrames > padding) ? (bufferFrames - padding) : 0U;
            if (availFrames < 128U) {
                Sleep(8);
                continue;
            }

            BYTE* dstBytes = nullptr;
            if (FAILED(renderClient->GetBuffer(availFrames, &dstBytes)) || dstBytes == nullptr) {
                break;
            }

            if (paused) {
                std::memset(dstBytes, 0,
                            static_cast<std::size_t>(availFrames) * channels *
                                (isInt16 ? sizeof(std::int16_t) : sizeof(float)));
                renderClient->ReleaseBuffer(availFrames, AUDCLNT_BUFFERFLAGS_SILENT);
                Sleep(15);
                continue;
            }

            const float userVol = std::clamp(volume01.load(std::memory_order_relaxed), 0.0F, 1.0F);
            const double curLoopStart = liveStartSec.load(std::memory_order_relaxed);
            const bool curLoopEn = liveLoopEnabled.load(std::memory_order_relaxed);
            const double curLoopEnd = ResolveCustomLoopEndSec(
                curLoopStart, liveLoopEndSec.load(std::memory_order_relaxed), durationSec);

            UINT32 writtenFrames = 0U;
            while (writtenFrames < availFrames) {
                const double playSec =
                    segStartSec + static_cast<double>(framesSinceSeek) / static_cast<double>(sampleRate);

                // Check custom loopEndSec boundary before natural EOF
                if (curLoopEn && curLoopEnd > 0.5 && playSec >= curLoopEnd && !fadingOut) {
                    const double restartSec = ResolveCustomLoopRestartSec(curLoopStart, durationSec);
                    performSeek(restartSec);
                    continue;
                }

                // Refill decode queue when exhausted
                if (pcmReadFrame * channels >= pcmQueue.size()) {
                    if (readerEof) {
                        if (curLoopEn && !fadingOut) {
                            const double restartSec =
                                ResolveCustomLoopRestartSec(curLoopStart, durationSec);
                            performSeek(restartSec);
                            continue;
                        }
                        break; // Track ended cleanly
                    }
                    if (!DecodeNextFloatChunk(reader, decodeScratch, channels, &readerEof)) {
                        readerEof = true;
                        continue;
                    }
                    pcmQueue.swap(decodeScratch);
                    pcmReadFrame = 0U;
                    if (pcmQueue.empty()) {
                        continue;
                    }
                }

                const std::size_t queuedFrames = pcmQueue.size() / channels;
                std::size_t chunkFrames =
                    std::min<std::size_t>(availFrames - writtenFrames, queuedFrames - pcmReadFrame);

                // Respect exact loopEndSec frame boundary inside the current chunk
                if (curLoopEn && curLoopEnd > 0.5 && !fadingOut && curLoopEnd > playSec) {
                    const double remSec = curLoopEnd - playSec;
                    const std::size_t remFrames =
                        static_cast<std::size_t>(std::max(1.0, std::ceil(remSec * sampleRate)));
                    chunkFrames = std::min(chunkFrames, remFrames);
                }

                const float* src = pcmQueue.data() + pcmReadFrame * channels;
                for (std::size_t f = 0; f < chunkFrames; ++f) {
                    float env = userVol;
                    if (fadeInTotalFrames > 0U && fadeInProgress < fadeInTotalFrames) {
                        const double t = static_cast<double>(fadeInProgress) /
                                         static_cast<double>(fadeInTotalFrames);
                        env *= static_cast<float>(0.5 - 0.5 * std::cos(t * 3.14159265358979323846));
                        ++fadeInProgress;
                    }
                    if (loopDeclickFrames > 0U) {
                        const double t = static_cast<double>(kLoopDeclickLen - loopDeclickFrames) /
                                         static_cast<double>(std::max<std::size_t>(1U, kLoopDeclickLen));
                        env *= static_cast<float>(t);
                        --loopDeclickFrames;
                    }
                    if (fadingOut) {
                        if (fadeOutProgress >= fadeOutTotalFrames) {
                            env = 0.0F;
                        } else {
                            const double t = static_cast<double>(fadeOutProgress) /
                                             static_cast<double>(fadeOutTotalFrames);
                            env *= static_cast<float>(0.5 + 0.5 * std::cos(t * 3.14159265358979323846));
                            ++fadeOutProgress;
                        }
                    }

                    const std::size_t dstFrame = writtenFrames + f;
                    if (isInt16) {
                        auto* out16 = reinterpret_cast<std::int16_t*>(dstBytes) + dstFrame * channels;
                        for (UINT32 c = 0; c < channels; ++c) {
                            const float v = std::clamp(src[f * channels + c] * env, -1.0F, 1.0F);
                            out16[c] = static_cast<std::int16_t>(v * 32767.0F);
                        }
                    } else {
                        auto* outF = reinterpret_cast<float*>(dstBytes) + dstFrame * channels;
                        for (UINT32 c = 0; c < channels; ++c) {
                            outF[c] = std::clamp(src[f * channels + c] * env, -1.0F, 1.0F);
                        }
                    }
                }

                pcmReadFrame += chunkFrames;
                writtenFrames += static_cast<UINT32>(chunkFrames);
                framesSinceSeek += chunkFrames;
                if (fadingOut && fadeOutProgress >= fadeOutTotalFrames) {
                    break;
                }
            }

            if (writtenFrames < availFrames) {
                const std::size_t zeroFrames = availFrames - writtenFrames;
                const std::size_t sampleSize = isInt16 ? sizeof(std::int16_t) : sizeof(float);
                std::memset(dstBytes + static_cast<std::size_t>(writtenFrames) * channels * sampleSize,
                            0, zeroFrames * channels * sampleSize);
            }
            renderClient->ReleaseBuffer(availFrames, writtenFrames == 0U ? AUDCLNT_BUFFERFLAGS_SILENT : 0U);

            const double nowSec =
                segStartSec + static_cast<double>(framesSinceSeek) / static_cast<double>(sampleRate);
            {
                std::lock_guard lock(mutex);
                status.currentSec = (durationSec > 0.0) ? std::min(nowSec, durationSec) : nowSec;
            }

            if ((fadingOut && fadeOutProgress >= fadeOutTotalFrames) ||
                (writtenFrames == 0U && readerEof && !curLoopEn)) {
                break;
            }
            Sleep(5);
        }

        {
            std::lock_guard lock(mutex);
            if (cmd != CommandType::Play || cmdSeq == sessionSeq) {
                status.playing = false;
                status.paused = false;
            }
        }
        cleanup();
    }
};

CustomAudioPlayer::CustomAudioPlayer() : impl_(new Impl()) {}

CustomAudioPlayer::~CustomAudioPlayer() {
    delete impl_;
    impl_ = nullptr;
}

bool CustomAudioPlayer::Play(const std::wstring& filePath,
                             double startSec,
                             bool loopEnabled,
                             double loopEndSec,
                             float volume01,
                             std::uint32_t fadeInMs) {
    if (impl_ == nullptr || filePath.empty()) {
        return false;
    }
    impl_->volume01.store(std::clamp(volume01, 0.0F, 1.0F), std::memory_order_relaxed);
    {
        std::lock_guard lock(impl_->mutex);
        impl_->pendingFile = filePath;
        impl_->pendingStartSec = std::max(0.0, startSec);
        impl_->pendingLoopEnabled = loopEnabled;
        impl_->pendingLoopEndSec = std::max(0.0, loopEndSec);
        impl_->pendingFadeMs = fadeInMs;
        impl_->cmd = Impl::CommandType::Play;
        ++impl_->cmdSeq;
    }
    impl_->cv.notify_all();
    return true;
}

void CustomAudioPlayer::Seek(double targetSec) {
    if (impl_ == nullptr) {
        return;
    }
    {
        std::lock_guard lock(impl_->mutex);
        impl_->pendingSeekSec = std::max(0.0, targetSec);
        impl_->cmd = Impl::CommandType::Seek;
        ++impl_->cmdSeq;
    }
    impl_->cv.notify_all();
}

void CustomAudioPlayer::SetPaused(bool paused) {
    if (impl_ == nullptr) {
        return;
    }
    {
        std::lock_guard lock(impl_->mutex);
        impl_->pendingPaused = paused;
        impl_->cmd = Impl::CommandType::PauseToggle;
        ++impl_->cmdSeq;
    }
    impl_->cv.notify_all();
}

void CustomAudioPlayer::SetVolume(float volume01) {
    if (impl_ != nullptr) {
        impl_->volume01.store(std::clamp(volume01, 0.0F, 1.0F), std::memory_order_relaxed);
    }
}

void CustomAudioPlayer::UpdateLoopParams(double startSec, bool loopEnabled, double loopEndSec) {
    if (impl_ == nullptr) {
        return;
    }
    impl_->liveStartSec.store(std::max(0.0, startSec), std::memory_order_relaxed);
    impl_->liveLoopEnabled.store(loopEnabled, std::memory_order_relaxed);
    impl_->liveLoopEndSec.store(std::max(0.0, loopEndSec), std::memory_order_relaxed);
}

void CustomAudioPlayer::FadeOutAndStop(std::uint32_t fadeOutMs) {
    if (impl_ == nullptr) {
        return;
    }
    {
        std::lock_guard lock(impl_->mutex);
        impl_->pendingFadeMs = fadeOutMs;
        impl_->cmd = Impl::CommandType::FadeOut;
        ++impl_->cmdSeq;
    }
    impl_->cv.notify_all();
}

void CustomAudioPlayer::StopImmediate() {
    if (impl_ == nullptr) {
        return;
    }
    {
        std::lock_guard lock(impl_->mutex);
        impl_->cmd = Impl::CommandType::Stop;
        ++impl_->cmdSeq;
    }
    impl_->cv.notify_all();
}

CustomAudioStatus CustomAudioPlayer::GetStatus() const {
    if (impl_ == nullptr) {
        return {};
    }
    std::lock_guard lock(impl_->mutex);
    return impl_->status;
}

double CustomAudioPlayer::ProbeDurationSec(const std::wstring& filePath) {
    if (filePath.empty()) {
        return 0.0;
    }
    ComScope com(COINIT_MULTITHREADED);
    MfScope mf;
    IMFSourceReader* reader = nullptr;
    if (FAILED(MFCreateSourceReaderFromURL(filePath.c_str(), nullptr, &reader)) || reader == nullptr) {
        SafeRelease(reader);
        return 0.0;
    }
    const double dur = ReadReaderDurationSec(reader);
    SafeRelease(reader);
    return dur;
}

} // namespace survival_shield

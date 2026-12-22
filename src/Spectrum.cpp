#include "Spectrum.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
constexpr int kFftSize = 256;
constexpr double kPi = 3.14159265358979323846;

void fft256(std::array<std::complex<double>, kFftSize> &a) {
    for (int i = 1, j = 0; i < kFftSize; ++i) {
        int bit = kFftSize >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= kFftSize; len <<= 1) {
        const double ang = -2.0 * kPi / double(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (int i = 0; i < kFftSize; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (int j = 0; j < len / 2; ++j) {
                const auto u = a[i + j];
                const auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

void computeBands(const std::array<double, kFftSize> &ring, int writePos, std::array<double, Spectrum::kBands> &out) {
    std::array<std::complex<double>, kFftSize> buf{};
    static const auto window = [] {
        std::array<double, kFftSize> values{};
        for (int i = 0; i < kFftSize; ++i)
            values[i] = 0.5 * (1.0 - std::cos(2.0 * kPi * i / double(kFftSize - 1)));
        return values;
    }();
    for (int i = 0; i < kFftSize; ++i) {
        const double sample = ring[(writePos + i) % kFftSize];
        buf[i] = std::complex<double>(sample * window[i], 0.0);
    }
    fft256(buf);
    static const auto bounds = [] {
        std::array<std::array<int, 2>, Spectrum::kBands> values{};
        constexpr int half = kFftSize / 2;
        for (int b = 0; b < Spectrum::kBands; ++b) {
            const double t0 = double(b) / double(Spectrum::kBands);
            const double t1 = double(b + 1) / double(Spectrum::kBands);
            const int i0 = qBound(1, int(std::floor(std::pow(half, t0))), half - 1);
            const int i1 = qBound(i0 + 1, int(std::ceil(std::pow(half, t1))), half);
            values[b] = {i0, i1};
        }
        return values;
    }();
    for (int b = 0; b < Spectrum::kBands; ++b) {
        const auto [i0, i1] = bounds[b];
        double mag = 0.0;
        for (int k = i0; k < i1; ++k) mag = std::max(mag, std::abs(buf[k]));
        const double norm = std::min(1.0, std::log1p(mag * 0.45) / 2.6);
        out[b] = norm;
    }
}
}

Spectrum::~Spectrum() {
    setActive(false);
}

void Spectrum::setActive(bool enabled) {
    if (enabled == running.load()) return;
    if (!enabled) {
        running.store(false);
        if (worker.joinable()) worker.join();
        std::lock_guard lock(mutex);
        levels.fill(0.0);
        return;
    }
    running.store(true);
    worker = std::thread(&Spectrum::run, this);
}

QVariantList Spectrum::bands() const {
    QVariantList list;
    list.reserve(kBands);
    std::lock_guard lock(mutex);
    for (double v : levels) list << v;
    return list;
}

void Spectrum::run() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct ComGuard { HRESULT hr; ~ComGuard() { if (SUCCEEDED(hr)) CoUninitialize(); } } guard{com};

    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(client.GetAddressOf())))) {
        return;
    }
    WAVEFORMATEX *mix = nullptr;
    if (FAILED(client->GetMixFormat(&mix)) || !mix) return;
    struct FormatGuard { WAVEFORMATEX *p; ~FormatGuard() { if (p) CoTaskMemFree(p); } } fmtGuard{mix};

    const bool isFloat = (mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ||
        (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
         reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(mix)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
    const int channels = std::max(1, int(mix->nChannels));

    if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 400000, 0, mix, nullptr)) ||
        FAILED(client->GetService(IID_PPV_ARGS(&capture))) ||
        FAILED(client->Start())) {
        return;
    }

    std::array<double, kFftSize> ring{};
    int writePos = 0;
    std::array<double, kBands> smooth{};

    while (running.load()) {
        UINT32 packet = 0;
        bool gotSamples = false;
        while (running.load() && SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
            BYTE *data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                for (UINT32 f = 0; f < frames; ++f) {
                    ring[writePos] = 0.0;
                    writePos = (writePos + 1) % kFftSize;
                }
            } else if (data && isFloat && mix->wBitsPerSample == 32) {
                const auto *floats = reinterpret_cast<const float *>(data);
                for (UINT32 f = 0; f < frames; ++f) {
                    double mono = 0.0;
                    for (int ch = 0; ch < channels; ++ch) mono += floats[f * channels + ch];
                    ring[writePos] = mono / double(channels);
                    writePos = (writePos + 1) % kFftSize;
                }
                gotSamples = true;
            } else if (data && mix->wBitsPerSample == 16) {
                const auto *pcm = reinterpret_cast<const qint16 *>(data);
                for (UINT32 f = 0; f < frames; ++f) {
                    double mono = 0.0;
                    for (int ch = 0; ch < channels; ++ch) mono += double(pcm[f * channels + ch]) / 32768.0;
                    ring[writePos] = mono / double(channels);
                    writePos = (writePos + 1) % kFftSize;
                }
                gotSamples = true;
            }
            capture->ReleaseBuffer(frames);
        }
        std::array<double, kBands> fresh{};
        if (gotSamples) computeBands(ring, writePos, fresh);
        {
            std::lock_guard lock(mutex);
            for (int b = 0; b < kBands; ++b) {
                smooth[b] = fresh[b] > smooth[b] ? (smooth[b] * 0.35 + fresh[b] * 0.65) : (smooth[b] * 0.78);
                levels[b] = smooth[b];
            }
        }
        Sleep(24);
    }
    client->Stop();
}

bool Spectrum::test() {
    std::array<double, kFftSize> sine{};
    for (int i = 0; i < kFftSize; ++i) sine[i] = std::sin(2.0 * kPi * 16.0 * i / double(kFftSize));
    std::array<double, kBands> out{};
    computeBands(sine, 0, out);
    double peak = 0.0;
    for (double v : out) peak = std::max(peak, v);
    return peak > 0.35 && peak <= 1.0;
}

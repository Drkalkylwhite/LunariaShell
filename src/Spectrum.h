#pragma once
#include <QVariantList>
#include <array>
#include <atomic>
#include <mutex>
#include <thread>

class Spectrum final {
public:
    static constexpr int kBands = 48;
    Spectrum() = default;
    ~Spectrum();

    void setActive(bool enabled);
    QVariantList bands() const;
    static bool test();

private:
    void run();
    std::atomic<bool> running{false};
    std::thread worker;
    mutable std::mutex mutex;
    std::array<double, kBands> levels{};
};

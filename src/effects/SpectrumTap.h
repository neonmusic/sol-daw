#pragma once

#include <atomic>
#include <array>

// Il suono che esce da un effetto, per lo spettro del pannello: il thread audio scrive gli ultimi campioni (mono, la
// media dei due lati), il pannello li legge quando vuole. Niente blocchi: solo numeri atomici.
class SpectrumTap
{
public:
    static constexpr int size = 4096;

    void push (const float* left, const float* right, int count) noexcept
    {
        auto at = write.load (std::memory_order_relaxed);

        for (int i = 0; i < count; ++i)
        {
            samples[(size_t) at].store (0.5f * (left[i] + right[i]), std::memory_order_relaxed);
            at = (at + 1) & (size - 1);
        }

        write.store (at, std::memory_order_release);
    }

    float get (int index) const noexcept // dal più vecchio (0) al più nuovo (size - 1)
    {
        const auto at = (write.load (std::memory_order_acquire) + index) & (size - 1);
        return samples[(size_t) at].load (std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, size> samples {};
    std::atomic<int> write { 0 };
};

// 어댑터 8종을 여러 스레드로 두들겨 "넣은 것이 그대로 나오는지"만 본다. 성능은 재지 않는다.
//
// 왜 필요한가 — compile_check 는 단일 스레드라 경쟁 상태를 못 잡는다. 특히 Vyukov 는 우리가
// 직접 작성한 코드라 단일 스레드 통과만으로는 아무것도 보장되지 않는다.
//
// 판정 방법 — 생산자마다 겹치지 않는 정수 구간을 넣고, 소비자가 빼낸 개수와 합을 대조한다.
//   개수가 모자라면 유실, 넘치면 중복, 합만 틀리면 값이 깨진 것이다. 셋 다 한 번에 걸린다.

#include "QueueAdapters.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

namespace {

using qbench::Value;

inline Value    ToValue(intptr_t i) { return reinterpret_cast<Value>(i); }
inline intptr_t FromValue(Value v) { return reinterpret_cast<intptr_t>(v); }

int g_fail = 0;

constexpr size_t kCap         = 1024;   // 고정 크기 큐 깊이 (일부러 좁게 잡아 재시도를 유발한다)
constexpr int    kProducers   = 4;
constexpr int    kConsumers   = 4;
constexpr int    kPerProducer = 100000; // 생산자 1명이 넣는 개수

// 생산이 끝난 뒤 이만큼 연속으로 빼기에 실패하면 정말 빈 것으로 본다.
// 고정 크기 큐는 다른 소비자가 칸을 잡고 있는 짧은 순간에도 실패를 돌려주므로, 한 번 실패했다고
// 바로 끝내면 아직 남은 원소를 두고 나가버린다(거짓 실패가 된다).
constexpr int kDrainGiveUp = 100000;

template <typename Q>
void Stress()
{
    Q q(kCap);

    std::atomic<bool>      producersDone{ false };
    std::atomic<long long> popCount{ 0 };
    std::atomic<long long> popSum{ 0 };
    std::atomic<long long> pushRetry{ 0 };

    std::vector<std::thread> threads;

    // 소비자
    for (int c = 0; c < kConsumers; ++c) {
        threads.emplace_back([&] {
            Value     v    = nullptr;
            long long n    = 0;
            long long s    = 0;
            int       miss = 0;

            for (;;) {
                if (q.TryPop(v)) {
                    ++n;
                    s += FromValue(v);
                    miss = 0;
                } else if (producersDone.load(std::memory_order_acquire)) {
                    if (++miss >= kDrainGiveUp)
                        break;
                }
            }

            popCount.fetch_add(n, std::memory_order_relaxed);
            popSum.fetch_add(s, std::memory_order_relaxed);
        });
    }

    // 생산자 — 겹치지 않는 구간을 맡는다. 값 0은 널 포인터라 쓰지 않으므로 1부터 센다.
    for (int p = 0; p < kProducers; ++p) {
        threads.emplace_back([&, p] {
            const intptr_t base    = static_cast<intptr_t>(p) * kPerProducer;
            long long      retries = 0;

            for (int i = 1; i <= kPerProducer; ++i) {
                const Value v = ToValue(base + i);
                while (!q.TryPush(v)) // 규칙 3 — 재시도는 어댑터가 아니라 여기서 한다
                    ++retries;
            }

            pushRetry.fetch_add(retries, std::memory_order_relaxed);
        });
    }

    // 생산자만 먼저 거둔다(뒤쪽 kProducers 개)
    for (size_t i = kConsumers; i < threads.size(); ++i)
        threads[i].join();

    producersDone.store(true, std::memory_order_release);

    for (int i = 0; i < kConsumers; ++i)
        threads[i].join();

    const long long expectCount = static_cast<long long>(kProducers) * kPerProducer;
    // 각 생산자가 1..kPerProducer 에 자기 구간 시작점을 더한 값을 넣었다.
    long long expectSum = 0;
    for (int p = 0; p < kProducers; ++p) {
        const long long base = static_cast<long long>(p) * kPerProducer;
        expectSum += base * kPerProducer + static_cast<long long>(kPerProducer) * (kPerProducer + 1) / 2;
    }

    const bool ok = (popCount.load() == expectCount) && (popSum.load() == expectSum);
    if (!ok)
        ++g_fail;

    std::printf("  %-14s %s  개수 %lld/%lld  합 %s  재시도 %lld\n",
                Q::Name(),
                ok ? "OK  " : "FAIL",
                popCount.load(),
                expectCount,
                popSum.load() == expectSum ? "일치" : "불일치",
                pushRetry.load());
}

} // namespace

int main()
{
    std::printf("[adapter_stress] 생산자 %d · 소비자 %d · 각 %d개 · 깊이 %zu\n",
                kProducers, kConsumers, kPerProducer, kCap);

    Stress<qbench::MutexStdQueue>();
    Stress<qbench::MoodycamelQueue>();
    Stress<qbench::RigtorpQueue>();
    Stress<qbench::AtomicQueueQueue>();
    Stress<qbench::VyukovQueue>();
    Stress<qbench::BoostQueue>();
#ifdef QBENCH_WITH_TBB
    Stress<qbench::TbbQueue>();
#endif
    Stress<qbench::OurQueue>();

    std::printf("[adapter_stress] %s\n", g_fail == 0 ? "ALL PASS" : "FAIL 있음");
    return g_fail == 0 ? 0 : 1;
}

// 후보 큐들이 어댑터를 거쳐 같은 코드 한 벌로 돌아가는지 확인한다.
// 성능은 재지 않는다 — 환경이 갖춰졌는지와 어댑터가 제대로 감쌌는지만 본다.
//
// 여기서 8종이 같은 함수를 통과한다는 것 자체가 검증이다. 큐마다 다른 코드를 쓰고 있으면
// 측정 단계에서 "큐 성능"이 아니라 "그 큐용으로 짠 루프의 성능"을 재게 된다.

#include "QueueAdapters.h"

#include <cstdio>
#include <cstdint>

namespace {

using qbench::Value;

int g_fail = 0;

inline Value    ToValue(intptr_t i) { return reinterpret_cast<Value>(i); }
inline intptr_t FromValue(Value v) { return reinterpret_cast<intptr_t>(v); }

constexpr int    kSmoke = 8;    // 넣고 빼는 횟수
constexpr size_t kCap   = 1024; // 고정 크기 큐의 깊이 (2의 거듭제곱 — Vyukov 요구)

// 어댑터 하나를 검사한다. 실패 지점을 알 수 있게 단계마다 다른 메시지를 준다.
template <typename Q>
void Check()
{
    Q     q(kCap);
    Value out  = nullptr;
    const char* why = nullptr;

    do {
        // 1. 빈 큐에서 빼기는 실패해야 한다
        if (q.TryPop(out)) { why = "빈 큐에서 빼기가 성공함"; break; }

        // 2. 넣기 — 값은 1부터 시작한다(0은 널 포인터라 큐에 따라 취급이 다를 수 있다)
        for (intptr_t i = 1; i <= kSmoke; ++i)
            if (!q.TryPush(ToValue(i))) { why = "넣기 실패"; break; }
        if (why) break;

        // 3. 빼기 — 개수와 합이 맞아야 한다(순서는 큐마다 보장이 달라 합으로 본다)
        intptr_t sum = 0;
        for (int i = 0; i < kSmoke; ++i) {
            if (!q.TryPop(out)) { why = "넣은 만큼 빼지 못함"; break; }
            sum += FromValue(out);
        }
        if (why) break;

        constexpr intptr_t kExpect = kSmoke * (kSmoke + 1) / 2;
        if (sum != kExpect) { why = "빼낸 값의 합이 다름"; break; }

        // 4. 다 뺐으면 다시 비어 있어야 한다
        if (q.TryPop(out)) { why = "다 뺐는데 더 나옴"; break; }
    } while (false);

    if (why) {
        std::printf("  %-14s FAIL  (%s)\n", Q::Name(), why);
        ++g_fail;
    } else {
        std::printf("  %-14s OK\n", Q::Name());
    }
}

} // namespace

int main()
{
    std::printf("[compile_check] 어댑터 경유 스모크 (값=포인터, 깊이=%zu)\n", kCap);

    Check<qbench::MutexStdQueue>();
    Check<qbench::MoodycamelQueue>();
    Check<qbench::RigtorpQueue>();
    Check<qbench::AtomicQueueQueue>();
    Check<qbench::VyukovQueue>();
    Check<qbench::BoostQueue>();
#ifdef QBENCH_WITH_TBB
    Check<qbench::TbbQueue>();
#else
    std::printf("  %-14s 건너뜀 (QBENCH_WITH_TBB 꺼짐)\n", "tbb");
#endif
    Check<qbench::OurQueue>();

    // boost 는 자기가 락프리로 동작 중인지 물어볼 수 있다. 나머지 큐는 이 질의가 없어서
    // 디스어셈블로 봐야 한다(측정 하네스 붙이기 전에 할 일).
    {
        qbench::BoostQueue b(kCap);
        std::printf("\n  boost is_lock_free = %d\n", (int)b.IsLockFree());
    }

    std::printf("[compile_check] %s\n", g_fail == 0 ? "ALL PASS" : "FAIL 있음");
    return g_fail == 0 ? 0 : 1;
}

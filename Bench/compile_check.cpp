// 벤치 후보 큐들이 한 번역 단위에서 함께 컴파일되고, 최소 동작(넣고 빼기)을 하는지 본다.
// 성능은 재지 않는다 — 환경이 갖춰졌는지만 확인하는 파일이다.
//
// [포함 순서 주의] 외부 라이브러리를 먼저 들이고 우리 큐를 나중에 넣는다.
//   우리 큐는 LockFreeCompat.h 를 거쳐 windows.h 를 끌어오는데, 그게 먼저 들어가면
//   min/max 매크로가 외부 라이브러리의 std::min/max 호출을 깨뜨린다. (NOMINMAX 도 함께 준다)

#include <cstdio>
#include <cstring>
#include <mutex>
#include <queue>

// ── 외부 후보 ──
#include "concurrentqueue.h"           // moodycamel : MPMC, unbounded, 근사 FIFO
#include "rigtorp/MPMCQueue.h"         // rigtorp    : MPMC, bounded
#include "atomic_queue/atomic_queue.h" // atomic_queue : MPMC, bounded
#include "vyukov/VyukovMPMCQueue.h"    // Vyukov     : MPMC, bounded (직접 작성)
#include <boost/lockfree/queue.hpp>    // boost      : 태그드 포인터, 우리 큐와 직계 비교

#ifdef QBENCH_WITH_TBB
#include <tbb/concurrent_queue.h> // TBB : 마이크로 락, "잘 만든 락" 기준선
#endif

// ── 우리 큐 (반드시 마지막) ──
#include "LockFree/LockFreeQueue.h"

namespace {

int g_fail = 0;

void Check(const char* name, bool ok)
{
    std::printf("  %-16s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok)
        ++g_fail;
}

constexpr int kSmoke = 8; // 넣고 빼는 횟수
constexpr int kCap   = 1024;

} // namespace

int main()
{
    std::printf("[compile_check] 후보 큐 스모크\n");

    // 1. 바닥 기준선 : 뮤텍스 + std::queue
    {
        std::mutex m;
        std::queue<int> q;
        int sum = 0;
        for (int i = 0; i < kSmoke; ++i) {
            std::lock_guard<std::mutex> lk(m);
            q.push(i);
        }
        for (int i = 0; i < kSmoke; ++i) {
            std::lock_guard<std::mutex> lk(m);
            sum += q.front();
            q.pop();
        }
        Check("mutex+std", sum == kSmoke * (kSmoke - 1) / 2 && q.empty());
    }

    // 2. moodycamel
    {
        moodycamel::ConcurrentQueue<int> q;
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.enqueue(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.try_dequeue(v))
                sum += v;
        Check("moodycamel", sum == kSmoke * (kSmoke - 1) / 2);
    }

    // 3. rigtorp
    {
        rigtorp::MPMCQueue<int> q(kCap);
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.try_push(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.try_pop(v))
                sum += v;
        Check("rigtorp", sum == kSmoke * (kSmoke - 1) / 2);
    }

    // 4. atomic_queue
    //    B2 변종을 쓰는 이유 : 기본 AtomicQueue 는 "빈 칸" 표시로 특정 값(NIL)을 예약하는데,
    //    나중에 포인터를 담으면 그 값과 충돌해 컴파일이 막힌다. B2 는 그 예약이 없다.
    {
        atomic_queue::AtomicQueueB2<int> q(kCap);
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.try_push(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.try_pop(v))
                sum += v;
        Check("atomic_queue", sum == kSmoke * (kSmoke - 1) / 2);
    }

    // 5. Vyukov
    {
        vyukov::MPMCQueue<int> q(kCap);
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.try_push(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.try_pop(v))
                sum += v;
        Check("vyukov", sum == kSmoke * (kSmoke - 1) / 2);
    }

    // 6. boost::lockfree
    {
        boost::lockfree::queue<int> q(kCap);
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.push(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.pop(v))
                sum += v;
        Check("boost", sum == kSmoke * (kSmoke - 1) / 2);
        std::printf("  %-16s is_lock_free=%d\n", "boost(질의)", (int)q.is_lock_free());
    }

#ifdef QBENCH_WITH_TBB
    // 7. TBB
    {
        tbb::concurrent_queue<int> q;
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.push(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.try_pop(v))
                sum += v;
        Check("tbb", sum == kSmoke * (kSmoke - 1) / 2);
    }
#endif

    // 8. 우리 큐
    {
        LockFree::CLockFreeQueue<int> q;
        q.Init(kCap);
        int sum = 0, v = 0;
        for (int i = 0; i < kSmoke; ++i)
            q.Enqueue(i);
        for (int i = 0; i < kSmoke; ++i)
            if (q.Dequeue(&v))
                sum += v;
        Check("ours", sum == kSmoke * (kSmoke - 1) / 2);
    }

    std::printf("[compile_check] %s\n", g_fail == 0 ? "ALL PASS" : "FAIL 있음");
    return g_fail == 0 ? 0 : 1;
}

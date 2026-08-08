// 각 큐의 넣기/빼기를 "인라인되지 않는 함수" 하나씩으로 감싼다.
// 목적은 실행이 아니라 컴파일 결과를 보는 것 — 이 파일은 오브젝트만 만들어 디스어셈블한다.
//
// 왜 감싸나 — 어댑터는 전부 인라인이라 그냥 두면 측정 루프 안에 녹아들어 어느 명령이 어느 큐의
// 것인지 구분할 수 없다. 함수로 잘라내면 심볼 이름으로 구간을 집어낼 수 있다.
//
// 무엇을 보려는 건가 — 그 안에 CAS 명령(lock cmpxchg 계열)이 박혀 있는지, 아니면 함수 호출로
// 빠졌는지. 리눅스에서 16바이트 CAS 가 libatomic 호출로 내려가는 것을 이미 실측했기 때문에
// (LockFreeCompat.h 참고), 외부 라이브러리도 같은 일을 당하고 있지 않은지 확인해야 한다.
// 조용히 함수 호출로 내려간 큐가 있으면 "느리다"는 결과가 설계 탓인지 빌드 탓인지 구분되지 않는다.

#include "QueueAdapters.h"

#if defined(_MSC_VER)
#define QB_NOINLINE __declspec(noinline)
#else
#define QB_NOINLINE __attribute__((noinline))
#endif

// extern "C" 로 두는 이유 : 이름 맹글링이 없어야 어셈블리에서 심볼을 그대로 찾을 수 있다.
// (참조 인자를 써도 링크 이름만 C 방식이 될 뿐 동작은 그대로다)
#define QB_PROBE(cls, tag)                                                        \
	extern "C" QB_NOINLINE bool qbprobe_push_##tag(qbench::cls& q, qbench::Value v) \
	{                                                                             \
		return q.TryPush(v);                                                      \
	}                                                                             \
	extern "C" QB_NOINLINE bool qbprobe_pop_##tag(qbench::cls& q, qbench::Value& o) \
	{                                                                             \
		return q.TryPop(o);                                                       \
	}

QB_PROBE(MutexStdQueue, mutexstd)
QB_PROBE(MoodycamelQueue, moodycamel)
QB_PROBE(RigtorpQueue, rigtorp)
QB_PROBE(AtomicQueueQueue, atomicqueue)
QB_PROBE(VyukovQueue, vyukov)
QB_PROBE(BoostQueue, boost)
#ifdef QBENCH_WITH_TBB
QB_PROBE(TbbQueue, tbb)
#endif
QB_PROBE(OurQueue, ours)

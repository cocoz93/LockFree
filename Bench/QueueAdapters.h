#pragma once

//=============================================================================
// 후보 큐 8종을 같은 인터페이스로 감싼다.
//
// 왜 어댑터가 필요한가 — 큐마다 호출 이름이 다르다(enqueue / try_push / push / Enqueue).
// 감싸지 않으면 측정 루프를 큐마다 따로 써야 하고, 그 순간 "큐 성능"이 아니라
// "내가 그 큐용으로 짠 루프의 성능"을 재게 된다.
//
// 공정성 규칙 (여기서 어긋나면 결과 전체가 무의미해진다)
//   1. 담는 값은 8바이트 포인터로 통일한다. 실사용(세션·버퍼 포인터)과 같은 크기다.
//      int 로 재면 실제보다 유리하게 나온다.
//   2. 큐 전용 가속 장치는 쓰지 않는다. 대표적으로 moodycamel 의 토큰(ProducerToken)은
//      다른 큐에 없는 물건이라 뺐다. **moodycamel 에 불리한 선택이므로 결과에 명시할 것.**
//   3. 어댑터는 넣기/빼기 한 번만 시도한다. 실패했을 때 재시도할지는 하네스가 정한다.
//      어댑터가 재시도를 품으면 큐마다 다른 코드가 섞여 비교가 흐려진다.
//   4. 크기가 고정인 큐는 모두 같은 깊이를 받는다. 무제한 큐는 그 값을 "미리 확보할 양"으로 쓴다.
//      (한쪽만 매번 새로 할당하면 할당기 성능을 재는 꼴이 된다)
//
// [포함 순서] 외부 라이브러리를 먼저, 우리 큐를 마지막에. 우리 큐가 windows.h 를 끌어오는데
//   min/max 매크로가 외부 라이브러리를 깨뜨린다. 빌드 스크립트가 /DNOMINMAX 도 함께 준다.
//=============================================================================

#include <cstddef>
#include <mutex>
#include <queue>

// ── 외부 후보 ──
#include "concurrentqueue.h"
#include "rigtorp/MPMCQueue.h"
#include "atomic_queue/atomic_queue.h"
#include "vyukov/VyukovMPMCQueue.h"
#include <boost/lockfree/queue.hpp>

#ifdef QBENCH_WITH_TBB
#include <tbb/concurrent_queue.h>
#endif

// ── 우리 큐 (반드시 마지막) ──
#include "LockFree/LockFreeQueue.h"

namespace qbench {

// 큐에 담는 값. 포인터 하나 크기로 고정한다.
using Value = void*;

//-----------------------------------------------------------------------------
// 어댑터가 지켜야 할 모양 (상속은 쓰지 않는다 — 가상 호출 비용이 측정에 섞인다)
//
//   static const char* Name();
//   explicit XxxQueue(size_t capacity);
//   bool TryPush(Value v);      // 한 번만 시도. 실패 시 false
//   bool TryPop(Value& out);    // 한 번만 시도. 비었으면 false
//
// 템플릿으로 받으면 호출이 전부 인라인되므로 감싸는 비용이 0에 수렴한다.
//-----------------------------------------------------------------------------

// ── 1. 바닥 기준선 : 뮤텍스 + std::queue ──
//    락프리가 여기를 못 이기면 존재 이유가 없다. 반대로 여기가 이기는 구간이 있다면
//    그게 이 실험에서 제일 값진 발견이다.
class MutexStdQueue
{
public:
	static const char* Name() { return "mutex+std"; }

	explicit MutexStdQueue(size_t /*capacity*/) {}

	bool TryPush(Value v)
	{
		std::lock_guard<std::mutex> lk(_m);
		_q.push(v);
		return true; // 무제한이라 실패하지 않는다
	}

	bool TryPop(Value& out)
	{
		std::lock_guard<std::mutex> lk(_m);
		if (_q.empty())
			return false;
		out = _q.front();
		_q.pop();
		return true;
	}

private:
	std::mutex        _m;
	std::queue<Value> _q;
};

// ── 2. moodycamel ──
//    생성자 인자는 "미리 잡아둘 칸 수" 힌트다. 토큰은 규칙 2에 따라 쓰지 않는다.
class MoodycamelQueue
{
public:
	static const char* Name() { return "moodycamel"; }

	explicit MoodycamelQueue(size_t capacity) : _q(capacity) {}

	bool TryPush(Value v) { return _q.enqueue(v); }
	bool TryPop(Value& out) { return _q.try_dequeue(out); }

private:
	moodycamel::ConcurrentQueue<Value> _q;
};

// ── 3. rigtorp ──
class RigtorpQueue
{
public:
	static const char* Name() { return "rigtorp"; }

	explicit RigtorpQueue(size_t capacity) : _q(capacity) {}

	bool TryPush(Value v) { return _q.try_push(v); }
	bool TryPop(Value& out) { return _q.try_pop(out); }

private:
	rigtorp::MPMCQueue<Value> _q;
};

// ── 4. atomic_queue ──
//    B2 변종을 쓰는 이유 : 기본 변종은 "빈 칸" 표시로 특정 값을 예약하는데,
//    포인터를 담으면 그 예약값과 충돌해 컴파일이 막힌다.
class AtomicQueueQueue
{
public:
	static const char* Name() { return "atomic_queue"; }

	// 이 큐는 칸 수를 unsigned 로 받는다. 우리 인터페이스는 size_t 로 통일돼 있어 좁히는 변환이
	// 생기므로 명시해 둔다(깊이가 40억을 넘을 일은 없다).
	explicit AtomicQueueQueue(size_t capacity) : _q(static_cast<unsigned>(capacity)) {}

	bool TryPush(Value v) { return _q.try_push(v); }
	bool TryPop(Value& out) { return _q.try_pop(out); }

private:
	atomic_queue::AtomicQueueB2<Value> _q;
};

// ── 5. Vyukov ──
class VyukovQueue
{
public:
	static const char* Name() { return "vyukov"; }

	explicit VyukovQueue(size_t capacity) : _q(capacity) {}

	bool TryPush(Value v) { return _q.try_push(v); }
	bool TryPop(Value& out) { return _q.try_pop(out); }

private:
	vyukov::MPMCQueue<Value> _q;
};

// ── 6. boost::lockfree ── 우리 큐와 직계 비교 상대
//    bounded_push 가 아니라 push 를 쓴다. 우리 큐가 무제한이므로 성격을 맞춘 것이다.
//    생성자 인자는 미리 잡아둘 노드 수다.
class BoostQueue
{
public:
	static const char* Name() { return "boost"; }

	explicit BoostQueue(size_t capacity) : _q(capacity) {}

	bool TryPush(Value v) { return _q.push(v); }
	bool TryPop(Value& out) { return _q.pop(out); }

	bool IsLockFree() { return _q.is_lock_free(); }

private:
	boost::lockfree::queue<Value> _q;
};

#ifdef QBENCH_WITH_TBB
// ── 7. TBB ── "잘 만든 락"의 기준선
class TbbQueue
{
public:
	static const char* Name() { return "tbb"; }

	explicit TbbQueue(size_t /*capacity*/) {}

	bool TryPush(Value v)
	{
		_q.push(v);
		return true; // 무제한이라 실패하지 않는다
	}

	bool TryPop(Value& out) { return _q.try_pop(out); }

private:
	tbb::concurrent_queue<Value> _q;
};
#endif

// ── 8. 우리 큐 ──
//    Init(n) 으로 노드를 미리 잡아둔다. 규칙 4 — 다른 큐가 배열을 미리 잡는 것과 맞춘다.
class OurQueue
{
public:
	static const char* Name() { return "ours"; }

	explicit OurQueue(size_t capacity) { _q.Init(static_cast<int>(capacity)); }

	bool TryPush(Value v) { return _q.Enqueue(v); }
	bool TryPop(Value& out) { return _q.Dequeue(&out); }

private:
	LockFree::CLockFreeQueue<Value> _q;
};

} // namespace qbench

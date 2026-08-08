#pragma once

//=============================================================================
// Vyukov bounded MPMC queue
//
// Dmitry Vyukov 가 1024cores.net 에 공개한 설계를 그대로 옮긴 것이다. 후보 중 유일하게
// 우리가 직접 작성한 코드이므로, 다른 후보와 같은 조건에 두려고 표준 std::atomic 만 쓴다.
// (플랫폼 인트린식을 쓰면 "우리가 손으로 튜닝한 것"이 되어 비교가 불공정해진다)
//
// 구조 — 크기가 2의 거듭제곱인 칸 배열. 각 칸이 순번(sequence)을 들고 있어서
//   "지금 이 칸에 쓸 차례인가 / 읽을 차례인가"를 순번 비교 하나로 판정한다.
//   생산자와 소비자는 각자의 위치 카운터를 CAS 로 하나씩 밀고, 칸 자체는 순번으로 조율한다.
//
// 이 설계의 값어치 — 노드 할당이 아예 없고(고정 배열), 포인터를 CAS 하지 않으므로 ABA 문제도
//   없다. 우리 큐가 128비트 CAS 로 푸는 문제를 "칸에 번호를 매기는" 방식으로 우회한 셈이다.
//   대신 크기가 고정이라 가득 차면 실패한다.
//=============================================================================

#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace vyukov {

template <typename T>
class MPMCQueue
{
public:
	// bufferSize 는 2의 거듭제곱이어야 한다. 위치 카운터를 마스크로 접어 쓰기 때문이다.
	explicit MPMCQueue(size_t bufferSize)
		: _buffer(new Cell[bufferSize])
		, _bufferMask(bufferSize - 1)
	{
		assert(bufferSize >= 2 && (bufferSize & (bufferSize - 1)) == 0);

		// 초기 순번 = 자기 인덱스. "i번 칸은 i번째 넣기를 기다린다"는 뜻이다.
		for (size_t i = 0; i != bufferSize; ++i)
			_buffer[i].sequence.store(i, std::memory_order_relaxed);

		_enqueuePos.store(0, std::memory_order_relaxed);
		_dequeuePos.store(0, std::memory_order_relaxed);
	}

	~MPMCQueue() { delete[] _buffer; }

	MPMCQueue(const MPMCQueue&)            = delete;
	MPMCQueue& operator=(const MPMCQueue&) = delete;

	bool try_push(const T& data)
	{
		Cell*  cell;
		size_t pos = _enqueuePos.load(std::memory_order_relaxed);

		for (;;)
		{
			cell        = &_buffer[pos & _bufferMask];
			size_t  seq = cell->sequence.load(std::memory_order_acquire);
			intptr_t dif = (intptr_t)seq - (intptr_t)pos;

			if (dif == 0)
			{
				// 내 차례다. 자리를 선점하면 루프 탈출.
				if (_enqueuePos.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed))
					break;
				// 실패하면 pos 가 최신값으로 갱신돼 있으므로 그대로 재시도한다.
			}
			else if (dif < 0)
			{
				return false; // 아직 안 비워진 칸 = 가득 참
			}
			else
			{
				// 남이 먼저 밀고 갔다. 위치를 다시 읽어 따라간다.
				pos = _enqueuePos.load(std::memory_order_relaxed);
			}
		}

		cell->data = data;
		// release 로 올려야 소비자가 acquire 로 읽을 때 위 대입이 보인다.
		cell->sequence.store(pos + 1, std::memory_order_release);
		return true;
	}

	bool try_pop(T& data)
	{
		Cell*  cell;
		size_t pos = _dequeuePos.load(std::memory_order_relaxed);

		for (;;)
		{
			cell        = &_buffer[pos & _bufferMask];
			size_t  seq = cell->sequence.load(std::memory_order_acquire);
			intptr_t dif = (intptr_t)seq - (intptr_t)(pos + 1);

			if (dif == 0)
			{
				if (_dequeuePos.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed))
					break;
			}
			else if (dif < 0)
			{
				return false; // 아직 안 채워진 칸 = 비어 있음
			}
			else
			{
				pos = _dequeuePos.load(std::memory_order_relaxed);
			}
		}

		data = cell->data;
		// 이 칸의 다음 차례를 예약한다 — 한 바퀴 뒤의 넣기가 이 순번을 기다린다.
		cell->sequence.store(pos + _bufferMask + 1, std::memory_order_release);
		return true;
	}

private:
	static constexpr size_t kCacheLine = 64;

	struct Cell
	{
		std::atomic<size_t> sequence;
		T                   data;
	};

	// 세 덩어리를 각자 다른 캐시 라인에 앉힌다. 생산자는 _enqueuePos 만, 소비자는 _dequeuePos 만
	// 두드리므로, 같은 라인에 있으면 서로의 쓰기가 상대 코어의 라인을 무효화한다(false sharing).
	alignas(kCacheLine) Cell* const _buffer;
	const size_t                    _bufferMask;

	alignas(kCacheLine) std::atomic<size_t> _enqueuePos;
	alignas(kCacheLine) std::atomic<size_t> _dequeuePos;

	// 뒤에 놓이는 다른 객체가 _dequeuePos 의 라인에 끼어들지 않도록 꼬리를 채운다.
	char _tailPad[kCacheLine - sizeof(std::atomic<size_t>)];
};

} // namespace vyukov

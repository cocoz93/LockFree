# LockFree

C++17 락프리 자료구조 — 큐 · 스택 · 메모리풀 두 종.
[MMO_Zone](https://github.com/cocoz93/MMO_Zone) 의 세션 송신 경로에 쓰려고 만들었고,
지금은 [ServerCore](https://github.com/cocoz93/ServerCore) 가 직렬화 버퍼 풀로 가져다 씁니다.

헤더만 넣으면 됩니다 — 따로 빌드해 링크할 라이브러리가 없습니다.
**x64 전용**(128비트 CAS 를 씁니다) · Windows · 리눅스.

📚 **설계·문제해결 기록** — [노션 「LockFree 자료구조」](https://feline-vacation-d6d.notion.site/34216a0b9f59808fb0f4e1eedfe96801)
왜 이렇게 만들었는지, 무엇이 막혔고 어떻게 풀었는지를 자료구조별로 적어 두었습니다.

## 무엇이 들어 있나

```
CLockFreeQueue<T>    넣은 순서대로 나오는 큐 — 여러 스레드가 동시에 넣고 뺀다
CLockFreeStack<T>    마지막에 넣은 것이 먼저 나오는 스택
   │
   │  노드를 꺼내 쓰고, 다 쓰면 돌려준다
   ▼
CInternalFreeList<T>       노드 재활용 풀 — OS 에 안 돌려주고 스스로 돌려 쓴다
   ▲
   │  뭉치 단위로 받아 간다
CExternalTlsFreeList<T>    스레드마다 한 뭉치씩 떼어다 쓰는 풀 — 평소에는 원자 연산 없이 집어간다
```

화살표는 「이것을 안에서 가져다 쓴다」는 뜻입니다. 넷 다 따로 쓸 수도 있습니다.

## 본체는 헤더 다섯 개

```
LockFree_Test/
└─ LockFree/
   ├─ LockFreeQueue.h         큐
   ├─ LockFreeStack.h         스택
   ├─ InternalFreeList.h      노드 풀
   ├─ ExternalTlsFreeList.h   스레드별 풀
   └─ LockFreeCompat.h        Windows 원자 연산을 리눅스로 잇는 경계
```

시험 프로그램 안에 본체를 두고 시작한 구조라 폴더 이름이 `LockFree_Test` 입니다.
가져다 쓸 때는 그 폴더를 포함 경로에 넣고 `<LockFree/...>` 로 엽니다.

```cmake
target_include_directories(내프로젝트 PRIVATE <클론한곳>/LockFree_Test)
```

```cpp
#include <LockFree/LockFreeQueue.h>

LockFree::CLockFreeQueue<MyItem*> q;
q.Init(1024);                 // 노드를 미리 확보해 둔다 (생략 가능)

q.Enqueue(item);
MyItem* out;
if (q.Dequeue(&out)) { /* ... */ }
```

`T` 는 **바이트 단위 복사가 안전한 타입**이어야 합니다. 큐는 경쟁에서 이기기 전에 값을 먼저
복사하고 지면 버리는데, 그 사이 재활용 중인 노드를 읽을 수 있기 때문입니다. 안 지키면
컴파일 단계에서 막힙니다.

## 찾아낸 결함

락프리는 「돌려 보니 되더라」가 증거가 못 됩니다. 틈이 나노초라 평소에는 열리지 않습니다.
그래서 **그 틈을 일부러 벌리는 훅**을 헤더 안에 심어 두었습니다. 평소 빌드에서는 빈 매크로라
비용이 0 이고, 시험 빌드가 이것을 「확률적 멈춤」으로 바꾸면 나노초 틈이 마이크로초로 벌어집니다.
락프리 자료구조는 어느 지점에서 얼마나 멈춰도 옳아야 하므로, 멈춰서 깨진다면 원래 있던 결함입니다.

이렇게 잡아 고친 것들입니다.

| 어느 자리 | 겉으로 보이던 모습 |
|---|---|
| 빼기 `Dequeue` | 40스레드에서 **큐 전체가 멈춤** — 낡은 앞쪽 스냅샷이 뒤쪽을 오염시켰습니다 (10초 안에 재현) |
| 빼기 `Dequeue` | 데이터가 있는데 **비었다고 응답** — 재활용된 노드의 빈 연결을 보고 판정했습니다 |
| 빼기 `Dequeue` | 실패를 돌려주면서 **호출자 버퍼를 건드림** |
| 넣기 `Enqueue` | 개수도 내용도 멀쩡한데 **넣은 순서만 뒤집힘** — 성공을 돌려준 항목이 한동안 큐에서 안 보였습니다 |

마지막 넣기 결함이 이 저장소에서 제일 오래 숨어 있었습니다. **개수 · 중복 · 유실을 보는 시험은
이걸 구조적으로 못 잡습니다** — 그 셋이 전부 보존되고 순서만 깨지기 때문입니다. 순서를 보는
시험을 따로 만들고서야 잡혔습니다.

정확성 결함은 아니지만 하나 더 — 스레드별 풀에서 칸 배열이 카운터와 같은 캐시 줄에 얹혀 있던 자리를
`alignas(64)` 로 떼어냈습니다. 개선 폭은 따로 재지 않았습니다.

하나하나 어떻게 찾았고 왜 그렇게 고쳤는지는 [노션 기록](https://feline-vacation-d6d.notion.site/34216a0b9f59808fb0f4e1eedfe96801) 에 남겨 두었습니다.

## 시험 프로그램

`LockFree_Test/TestCode.cpp` 하나가 전부입니다. 인자 없이 실행하면 메뉴가 뜨고,
자동 회귀용 헤드리스 모드는 종료 코드로 답합니다 — **0 = 무결 · 2 = 위반 검출 · 1 = 인자 오류**.

```
TestCode.exe cons      안 비었는데 비었다고 하나 · 멈추나 · 잃어버리나
TestCode.exe repro     생산자별 순서가 뒤집히나
TestCode.exe fl        풀이 같은 자리를 두 번 내주나
TestCode.exe tls       스레드별 풀의 크로스스레드 정합성
```

틈을 벌린 빌드로 같이 돌리면 드물게만 열리던 창이 수천 배 빨리 나옵니다.

```
cl /O2 /DNDEBUG /DUSE_RACE_HOOK /std:c++17 /EHsc TestCode.cpp
```

시험이 무엇을 어떻게 보는지(단계별 표 · 반복 횟수를 그렇게 잡은 근거)는
[LockFree_Test/README.md](LockFree_Test/README.md) 에 있습니다.

## 서버에 넣어 본 결과 — 기각

[MMO_Zone](https://github.com/cocoz93/MMO_Zone) 의 세션 송신 큐를 링버퍼에서 이 큐로 바꿔
A/B 로 쟀습니다. 동접 200 · 맵 1 · 초당 8.3만 패킷:

| | 링버퍼 | 이 큐 |
|---|---|---|
| 브로드캐스트 / 틱 | 2.59 ms | 2.82 ms (**+9%**) |
| 게임 로직 / 틱 | 3.73 ms | 4.31 ms (**+15%**) |
| 넣기 1회 | 849 ns | 911 ns (**+62 ns**) |

**기각했습니다.** 그 자리는 한 쪽이 넣고 한 쪽이 빼는 구조라 애초에 다툴 일이 없었습니다.
없는 대기를 지우려다 CAS 비용만 얹은 것입니다. 서버는 `USE_LOCKFREE_SENDQ = 0` 으로 고정돼 있습니다.

락프리는 **여러 스레드가 정말로 같은 자리를 다툴 때만** 값을 합니다.
이 저장소를 어디에 쓸지 고를 때 이 실측이 기준입니다.

## 빌드할 때 걸리는 것

- **x64 전용** — 16바이트 CAS(`cmpxchg16b`)를 씁니다
- **리눅스는 `-mcx16` 이 필수** — 없으면 CAS 가 조용히 라이브러리 호출로 내려가 **락프리인 줄 알고
  락을 쓰게 됩니다**. `LockFreeCompat.h` 가 `#error` 로 막아 둡니다
- 리눅스는 `g++-13` 에서 빌드·동작을 확인했습니다
- Windows 는 Visual Studio 2022 — `LockFree_Test.sln`
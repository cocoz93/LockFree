# 비교 대상과 고정 버전

우리 큐를 외부 라이브러리와 같은 조건에서 재기 위한 자료다. 여기 적힌 버전을 벗어나면
"컴파일러 차이"와 "라이브러리 버전 차이"가 섞여 결과를 읽을 수 없게 된다.

## 왜 이 8종인가

락을 쓰는지 × 크기가 고정인지, 두 축으로 칸을 채우고 여기에 직계 비교 상대를 더했다.

| 후보 | 성격 | 고른 이유 |
|---|---|---|
| 우리 큐 | 락프리 · 무제한 · 진짜 FIFO | 비교의 주인공 |
| mutex + std::queue | 락 · 무제한 | 바닥 기준선. 락프리가 여기를 못 이기면 의미가 없다 |
| moodycamel | 락프리 · 무제한 · 근사 FIFO | 가장 널리 쓰이는 실전 큐 |
| boost::lockfree | 락프리 · 무제한 · 태그드 포인터 | **직계 비교** — 우리와 같은 계열의 정석 구현 |
| rigtorp | 락프리 · 고정 | 고정 크기 계열의 단순·빠른 구현 |
| atomic_queue | 락프리 · 고정 | 고정 크기 계열의 튜닝된 구현 |
| Vyukov | 락프리 · 고정 | 칸마다 순번을 매겨 ABA 를 우회하는 설계 |
| TBB | 마이크로 락 | **잘 만든 락**의 기준선. 락프리가 항상 이기는 게 아님을 보이는 자리 |

## 저장소에 넣어둔 것 (헤더만 추출)

원본 저장소에는 벤치·테스트가 딸려와 30MB가 넘는다. 실제로 쓰는 헤더와 라이선스만 남겼다.

| 폴더 | 출처 | 고정 커밋 | 라이선스 |
|---|---|---|---|
| `third_party/moodycamel` | github.com/cameron314/concurrentqueue | `683b9e31ea15` (2026-07-11) | Simplified BSD / Boost |
| `third_party/rigtorp` | github.com/rigtorp/MPMCQueue | `b9808ede08f2` (2023-09-17) | MIT |
| `third_party/atomic_queue` | github.com/max0x7ba/atomic_queue | `97ddb62f989a` (2026-07-21) | MIT |
| `third_party/vyukov` | 직접 작성 (1024cores.net 설계) | — | 설계 출처는 헤더 주석에 표기 |

되돌리려면 해당 저장소를 clone 한 뒤 위 커밋으로 checkout 하면 된다.

## 저장소에 넣지 않은 것 (덩치가 커서 재현 절차로 대신함)

| 이름 | 버전 | Windows | 리눅스 |
|---|---|---|---|
| boost (lockfree) | **1.91.0** | `vcpkg install boost-lockfree:x64-windows` | Windows 쪽 헤더를 그대로 본다 (`/mnt/c/vcpkg/...`) |
| oneTBB | **v2023.1.0** | `vcpkg install tbb:x64-windows` | `./build_tbb.sh` (같은 태그를 소스에서 빌드) |

- boost 는 헤더만 있으면 되므로 리눅스에서도 vcpkg 헤더를 직접 include 한다.
  **같은 파일을 양쪽이 보므로 버전 불일치가 원천적으로 불가능하다.**
- TBB 는 실제 라이브러리가 필요해 각 플랫폼에서 빌드한다. 버전 일치는 인터페이스 번호로 확인했다 —
  Windows `TBB_INTERFACE_VERSION 12190` / 리눅스 `libtbb.so.12.19`.
- 우분투의 `libtbb-dev` 는 버전이 달라 **쓰지 않는다**.

## 빌드

```
build_msvc.bat            # Windows,  Visual Studio 2022
./build_gcc.sh            # 리눅스,   WSL2 Ubuntu 24.04 / g++-13
```

두 스크립트 모두 인자로 소스 파일을 받는다(기본값 `compile_check.cpp`).

## 밟았던 함정

- **g++ 라는 이름이 없다.** 이 배포판에는 `g++-13` 만 있다.
- **`-mcx16` 은 필수다.** 없으면 우리 큐의 16바이트 CAS 가 인라인되지 않고 libatomic 호출로 내려간다.
  `LockFreeCompat.h` 가 `#error` 로 막아두긴 했다.
- **`/DNOMINMAX` + 포함 순서.** 외부 라이브러리를 먼저, 우리 큐를 나중에. 반대로 하면 windows.h 의
  min/max 매크로가 외부 라이브러리를 깨뜨린다.
- **atomic_queue 는 `AtomicQueueB2` 를 쓴다.** 기본 변종은 "빈 칸" 표시로 특정 값을 예약해서
  포인터를 담으면 충돌한다.
- **한글 주석이 든 새 헤더는 UTF-8 BOM 필수.** 없으면 MSVC 가 CP949 로 읽어 깨진 바이트가
  네임스페이스 닫기를 삼킨다(실제로 밟았다 — `vyukov::boost::is_reference` 같은 엉뚱한 오류로 나타난다).
- **rigtorp 의 `hardware_destructive_interference_size` 경고.** GCC 가 값이 튈 수 있다고 경고하므로
  `--param destructive-interference-size=64` 로 못박아 MSVC 쪽과 같은 값을 쓰게 한다.

## 락프리 확인 결과 (2026-08-08)

재기 전에 "각 큐가 실제로 어떤 명령으로 컴파일됐는지"를 봤다. 조용히 함수 호출로 내려간 큐가
있으면 나중에 "느리다"는 결과가 설계 탓인지 빌드 탓인지 구분되지 않기 때문이다.

**방법** — `disasm_probe.cpp` 가 큐마다 넣기/빼기를 인라인되지 않는 함수로 감싼다(어댑터는 전부
인라인이라 그냥 두면 어느 명령이 어느 큐 것인지 구분되지 않는다). 오브젝트만 만들어 디스어셈블한다.

```
# Windows
cl /c /std:c++17 /O2 ... disasm_probe.cpp /Fo:disasm_probe.obj
dumpbin /disasm:nobytes disasm_probe.obj

# 리눅스
g++-13 -std=c++17 -O2 -mcx16 ... -c disasm_probe.cpp -o probe.o
objdump -dr --no-show-raw-insn --demangle probe.o
```

**결과 — 우려했던 함정은 없었다.**

| 확인 항목 | 결과 |
|---|---|
| 리눅스 libatomic(`__atomic_*`) 호출 | **0건**. `-mcx16` + `__sync` 조합이 제대로 인라인된다 |
| 128비트 CAS(`lock cmpxchg16b`) | **우리 큐만 쓴다.** MSVC 16곳·GCC 6곳 전부 `CLockFreeQueue` 와 그 내부 풀 |
| 나머지 6종 | 전부 `lock cmpxchg` / `lock xadd` / `xchg` 로 락프리 |
| mutex + std::queue | `pthread_mutex_lock` / `_Mtx_lock` 호출 — 기준선이므로 정상 |

**부수적으로 알게 된 것**

- **boost 는 128비트 CAS 를 쓰지 않는다.** 우리와 같은 태그드 포인터 계열인데 `lock cmpxchg`(64비트)만
  나온다. 포인터를 접어 태그와 한 워드에 담는 방식으로 보이는데, **이건 관찰에서 나온 추정이라
  단정하지 않는다.** 직계 비교 대상이니 결과를 읽을 때 이 차이를 같이 봐야 한다.
- **같은 소스인데 컴파일러가 다르게 자른다.** MSVC 는 우리 큐의 `Enqueue`/`Dequeue` 를 프로브 안까지
  인라인했고, GCC 는 별도 함수로 두고 꼬리 점프(`jmp`)로 넘겼다. 결함이 아니라 컴파일러 차이지만,
  디스어셈블을 읽을 때 "프로브가 비어 보인다"고 오판하기 쉬운 자리다.

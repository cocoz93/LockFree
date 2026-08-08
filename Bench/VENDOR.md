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

## 아직 안 한 것

각 라이브러리가 **실제로 락프리로 인라인됐는지** 확인하는 절차. boost 는 `is_lock_free()` 질의로
양쪽 다 `1` 을 확인했지만(compile_check 출력), 나머지는 디스어셈블로 봐야 한다.
측정 하네스를 붙이기 전에 이걸 먼저 해야 "무엇을 재고 있는지"가 확실해진다.

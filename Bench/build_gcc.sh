#!/usr/bin/env bash
# 리눅스(g++) 빌드. WSL2 Ubuntu 24.04 / g++-13 기준.
#
# 사용법:  ./build_gcc.sh [소스파일]        기본값 compile_check.cpp
#
# [주의] 이 배포판에는 g++ 라는 이름이 없고 g++-13 만 있다.
# [주의] -mcx16 은 선택이 아니다. 없으면 우리 큐의 16바이트 CAS 가 인라인되지 않고
#        libatomic 함수 호출로 내려간다(LockFreeCompat.h 가 #error 로 막아둠).
set -euo pipefail

cd "$(dirname "$0")"

SRC="${1:-compile_check.cpp}"
OUT="${SRC%.cpp}_gcc"

CXX=g++-13
TBB_ROOT="$HOME/bench_deps/oneTBB"
# boost 는 Windows vcpkg 가 받아둔 헤더를 그대로 본다 — 양쪽이 같은 버전(1.91.0)임을 물리적으로 보장한다.
BOOST_INC="/mnt/c/vcpkg/installed/x64-windows/include"

# TBB 는 소스에서 직접 빌드한다(apt 판은 버전이 달라 비교가 깨진다). build_tbb.sh 참고.
TBB_LIB="$(ls -d "$TBB_ROOT"/build/gnu_* 2>/dev/null | head -1 || true)"

FLAGS=(
  -std=c++17 -O2 -mcx16 -pthread
  # rigtorp 가 std::hardware_destructive_interference_size 를 쓰는데 GCC 는 값이 튈 수 있다고
  # 경고한다. 64로 못박아 MSVC 쪽과 같은 값을 쓰게 한다.
  --param destructive-interference-size=64
  -I third_party
  -I third_party/moodycamel
  -I third_party/rigtorp/include
  -I third_party/atomic_queue/include
  -I ../LockFree_Test
)

LINK=()

if [[ -n "$TBB_LIB" && -d "$TBB_ROOT/include" ]]; then
  FLAGS+=( -DQBENCH_WITH_TBB -I "$TBB_ROOT/include" )
  LINK+=( -L "$TBB_LIB" -ltbb -Wl,-rpath,"$TBB_LIB" )
  echo "[tbb ] $TBB_LIB"
else
  echo "[tbb ] 없음 — TBB 빼고 빌드한다 (build_tbb.sh 를 먼저 돌릴 것)"
fi

# boost 용 vcpkg 경로는 반드시 뒤쪽에 둔다.
#   vcpkg 폴더에는 TBB 헤더도 같이 들어 있어서, 앞에 두면 여기서 빌드한 oneTBB 대신 그쪽 헤더가
#   잡힌다(-H 로 실제 확인함). 같은 버전이라 빌드 자체는 성공하지만, 그러면 헤더는 vcpkg 것을
#   보면서 링크는 리눅스에서 빌드한 .so 와 하게 된다 — 지금은 무해해도 버전이 어긋나는 날
#   조용히 틀어지는 자리라 순서로 막아둔다.
FLAGS+=( -I "$BOOST_INC" )

echo "[빌드] $CXX $SRC -> $OUT"
"$CXX" "${FLAGS[@]}" "$SRC" -o "$OUT" "${LINK[@]}"
echo "[완료] $OUT"

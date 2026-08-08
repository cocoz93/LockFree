#!/usr/bin/env bash
# 리눅스용 TBB 를 소스에서 빌드한다.
#
# apt 의 libtbb-dev 를 쓰지 않는 이유 — 우분투가 주는 버전이 Windows(vcpkg) 쪽과 다르다.
# 버전이 다르면 "GCC 에서 TBB 가 느리다"는 결과가 컴파일러 차이인지 버전 차이인지 구분되지 않는다.
# vcpkg 의 tbb 포트가 oneapi-src/oneTBB 의 v2023.1.0 태그를 쓰므로 여기서도 같은 태그를 박는다.
set -euo pipefail

TBB_TAG="v2023.1.0"
DEPS="$HOME/bench_deps"
ROOT="$DEPS/oneTBB"

mkdir -p "$DEPS"

if [[ -d "$ROOT/.git" ]]; then
  echo "[tbb ] 이미 받아둠: $ROOT"
else
  echo "[tbb ] clone $TBB_TAG"
  git clone -q --depth 1 --branch "$TBB_TAG" https://github.com/oneapi-src/oneTBB.git "$ROOT"
fi

echo "[tbb ] configure"
cmake -S "$ROOT" -B "$ROOT/build" \
      -DCMAKE_BUILD_TYPE=Release \
      -DTBB_TEST=OFF \
      -DTBB_EXAMPLES=OFF \
      -DCMAKE_CXX_COMPILER=g++-13 > /dev/null

echo "[tbb ] build"
cmake --build "$ROOT/build" -j "$(nproc)" > /dev/null

LIBDIR="$(ls -d "$ROOT"/build/gnu_* | head -1)"
echo "[완료] $LIBDIR"
ls -1 "$LIBDIR"/libtbb.so*

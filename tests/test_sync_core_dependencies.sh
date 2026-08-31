#!/usr/bin/env bash
set -euo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
setup_script="$root/scripts/setup-linux-deps.sh"

if grep -Eiq '\bpython3?\b' "$root/Makefile" "$root/INSTALL.md"; then
  echo "Python is still documented as a Linux sync runtime dependency" >&2
  exit 1
fi

grep -Eiq '\b(cargo|rust)\b' "$root/Makefile" || {
  echo "Makefile does not document Rust/Cargo dependency for source builds" >&2
  exit 1
}

grep -Eiq '\b(Cargo|Rust)\b' "$root/INSTALL.md" || {
  echo "INSTALL.md does not document Rust/Cargo dependency for source builds" >&2
  exit 1
}

grep -Fq 'bash scripts/setup-linux-deps.sh --need-cargo --need-git' "$root/Makefile" || {
  echo "Makefile setup does not delegate to the shared Linux dependency checker" >&2
  exit 1
}

grep -Fq 'for pkg in ibus-1.0 rime libnotify gtk+-3.0 libsecret-1' "$setup_script" || {
  echo "Linux dependency checker should check the rime pkg-config module, not a non-portable librime module" >&2
  exit 1
}

for expected in cmake make pkg-config cargo rustc git; do
  if ! grep -q -- "$expected" "$setup_script"; then
    echo "Linux dependency checker does not verify $expected" >&2
    exit 1
  fi
done

for expected in 'min_rust_version="1.85.0"' 'Rust 2024 edition' 'rustup'; do
  if ! grep -q -- "$expected" "$setup_script"; then
    echo "Linux dependency checker does not explain modern Rust/Cargo requirements: $expected" >&2
    exit 1
  fi
done

for expected in 'QIWO_MIN_RUST_VERSION "1.85.0"' 'Rust 2024 edition' 'VERSION_LESS QIWO_MIN_RUST_VERSION'; do
  if ! grep -q -- "$expected" "$root/CMakeLists.txt"; then
    echo "CMake does not enforce modern Rust/Cargo requirements: $expected" >&2
    exit 1
  fi
done

for manager in apt apt-get dnf pacman zypper; do
  if ! grep -q -- "$manager" "$setup_script"; then
    echo "Linux dependency checker does not support $manager" >&2
    exit 1
  fi
done

if grep -q 'submodule update --init --recursive 2>/dev/null || true' "$root/Makefile"; then
  echo "Makefile setup should not initialize every submodule during Linux installs" >&2
  exit 1
fi

# 曾经断言 cmake/FindRimeData.cmake 要求目标目录里有 default.yaml。共享层改由
# 齐我自己分发之后不再探测发行版的 rime-data，那个模块已删；改为反向断言，
# 防止探测逻辑被重新引入。
if [[ -e "$root/cmake/FindRimeData.cmake" ]]; then
  echo "FindRimeData.cmake is back; the shared data layer is Qiwo's own now" >&2
  exit 1
fi

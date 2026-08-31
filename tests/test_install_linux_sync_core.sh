#!/usr/bin/env bash
set -euo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
help_text="$("$root/install-linux.sh" --help)"
script_text="$(cat "$root/install-linux.sh")"

for expected in \
  "--sync-bin" \
  "--sync-core-dir" \
  "QIWO_RIME_SYNC_BIN" \
  "QIWO_SYNC_CORE_DIR"; do
  if ! grep -q -- "$expected" <<<"$help_text"; then
    echo "install-linux.sh --help does not mention $expected" >&2
    exit 1
  fi
done

for expected in \
  'scripts/setup-linux-deps.sh' \
  '$HOME/.cargo/bin' \
  '--need-cargo' \
  '--need-git' \
  '--no-install'; do
  if ! grep -q -- "$expected" <<<"$script_text"; then
    echo "install-linux.sh does not wire dependency setup option: $expected" >&2
    exit 1
  fi
done

if ! grep -q 'git -C "$script_dir" submodule update --init --recursive "$name"' <<<"$script_text"; then
  echo "install-linux.sh does not auto-initialize required submodules by name" >&2
  exit 1
fi

if ! grep -q '"qiwo-rime-data"' <<<"$script_text"; then
  echo "install-linux.sh does not require the qiwo-rime-data submodule" >&2
  exit 1
fi

if ! grep -q '"qiwo-sync-core"' <<<"$script_text"; then
  echo "install-linux.sh does not require the bundled qiwo-sync-core submodule" >&2
  exit 1
fi

if ! grep -q 'git submodule update --init --recursive qiwo-rime-data' <<<"$script_text"; then
  echo "install-linux.sh does not give a targeted qiwo-rime-data submodule hint" >&2
  exit 1
fi

if ! grep -q 'git submodule update --init --recursive qiwo-sync-core' <<<"$script_text"; then
  echo "install-linux.sh does not give a targeted qiwo-sync-core submodule hint" >&2
  exit 1
fi

if grep -q 'git submodule update --init --recursive librime' <<<"$script_text"; then
  echo "install-linux.sh should not initialize the librime submodule for Linux installs" >&2
  exit 1
fi

if grep -q 'git submodule update --init --recursive plum' <<<"$script_text"; then
  echo "install-linux.sh should not initialize the plum submodule for Linux installs" >&2
  exit 1
fi

# 共享数据层归 Qiwo 自己所有，不再探测发行版的 rime-data。
# 原先那套 pkg-config / dpkg-query / rpm / pacman 探测，连同「找不到就退出」
# 的硬失败已删除：装机不依赖发行版的 rime-data 包，也不覆盖同机其他 Rime 前端。
if ! grep -qF -- 'rime_data_dir="$prefix/share/qiwo/rime-data"' <<<"$script_text"; then
  echo "install-linux.sh does not default to Qiwo own bundled Rime data dir" >&2
  exit 1
fi
if ! grep -qF -- '-DQIWO_RIME_DATA_DIR=' <<<"$script_text"; then
  echo "install-linux.sh does not pass QIWO_RIME_DATA_DIR to CMake" >&2
  exit 1
fi
for stale in \
  'pkg-config --variable=pkgdatadir rime' \
  'dpkg-query -L librime-data rime-data' \
  'rpm -ql rime-data librime-data librime' \
  'pacman -Ql rime-data librime'; do
  if grep -qF -- "$stale" <<<"$script_text"; then
    echo "install-linux.sh still probes the distro rime-data package: $stale" >&2
    exit 1
  fi
done

# 装完必须验数据层装全了。这三样各自对应一个曾经真实存在的缺口：
# default.yaml 被 CMake 的 PATTERN EXCLUDE 掉（schema_list / F4 /
# save_options 全丢），lua/ 没有 FILES_MATCHING pattern（方案引用不存在的脚本）。
for expected in \
  '$rime_data_dir/default.yaml' \
  'auto_commit_spacing' \
  '$rime_data_dir/lua/corrector.lua'; do
  if ! grep -qF -- "$expected" <<<"$script_text"; then
    echo "install-linux.sh does not verify the installed shared data: $expected" >&2
    exit 1
  fi
done

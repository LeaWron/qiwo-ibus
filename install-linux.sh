#!/usr/bin/env bash
set -euo pipefail

# BEGIN GENERATED QIWO GRAMMAR
# Generated from qiwo-releases/updates/grammar-models.json; no network at startup.
QIWO_MODEL_FILENAME=wanxiang-lts-zh-hans.gram
QIWO_MODEL_SIZE=383928364
QIWO_MODEL_SHA256=9dee9f9135e46dd953cfd4d233d566d839f2447738503d6047211b2313ef8bf6
QIWO_MODEL_URL=https://github.com/amzxyz/rime-wanxiang-data/releases/download/LTS/wanxiang-lts-zh-hans.gram

qiwo_grammar_init() {
  grammar_owner=""
  grammar_mode=ask
  grammar_explicit=0
  grammar_file="${QIWO_GRAMMAR_FILE:-}"
  grammar_mirror="${QIWO_GRAMMAR_MIRROR:-}"
  grammar_skip_sha256=0
  if [[ -n "$grammar_file" ]]; then
    grammar_mode=file
    grammar_explicit=1
  elif [[ "${QIWO_INSTALL_GRAMMAR:-}" == 1 ]]; then
    grammar_mode=download
    grammar_explicit=1
  elif [[ -n "${QIWO_INSTALL_GRAMMAR:-}" ]]; then
    grammar_mode=off
    grammar_explicit=1
  fi
}

qiwo_grammar_priv() {
  if [[ -n "$grammar_owner" ]]; then
    run_as_login_user "$@"
  elif [[ -w "$grammar_target" || "$(id -u)" -eq 0 ]]; then
    "$@"
  else
    sudo "$@"
  fi
}

qiwo_grammar_verified() {
  local file="$1" actual size
  [[ -f "$file" ]] || return 1
  size="$(wc -c < "$file")" || return 1
  [[ "$size" -eq "$QIWO_MODEL_SIZE" ]] || return 1
  if [[ "$grammar_hash_tool" == shasum ]]; then
    actual="$(shasum -a 256 "$file")" || return 1
  else
    actual="$(sha256sum "$file")" || return 1
  fi
  [[ "${actual%% *}" == "$QIWO_MODEL_SHA256" ]]
}

qiwo_grammar_enabled() {
  [[ -f "$1" ]] && grep -Eq "^[[:space:]]*language:[[:space:]]*['\"]?${QIWO_MODEL_FILENAME%.gram}['\"]?([[:space:]]|$)" "$1"
}

qiwo_grammar_prepare() (
  # The subshell owns its cleanup trap, without changing the main installer's traps.
  local work url reuse=0 work_root="${TMPDIR:-/tmp}"
  if [[ -n "$grammar_owner" && "$(id -un)" != "$grammar_owner" ]]; then
    work_root=/tmp
  fi
  work="$(mktemp -d "$work_root/qiwo-grammar.XXXXXX")" || return 1
  trap 'rm -rf "$work"' EXIT
  if [[ "$grammar_mode" == file ]]; then
    cp -- "$grammar_file" "$work/model" || return 1
  elif qiwo_grammar_verified "$grammar_target/$QIWO_MODEL_FILENAME"; then
    echo "Wanxiang grammar already installed (SHA-256 verified), skipping download."
    if qiwo_grammar_enabled "$grammar_target/qiwo_grammar.yaml"; then
      return 0
    fi
    reuse=1
  else
    url="$QIWO_MODEL_URL"
    if [[ -n "$grammar_mirror" ]]; then
      url="${grammar_mirror%/}/$url"
    fi
    curl -fSL --connect-timeout 20 --max-time 1800 --retry 2 \
      --output "$work/model" "$url" || return 1
  fi
  if [[ "$reuse" == 0 ]]; then
    [[ -s "$work/model" ]] || return 1
    if [[ "$grammar_mode" == file && "$grammar_skip_sha256" == 1 ]]; then
      echo "WARNING: skipping SHA-256 for the explicitly supplied local grammar file." >&2
    elif ! qiwo_grammar_verified "$work/model"; then
      echo "ERROR: grammar size or SHA-256 mismatch (expected $QIWO_MODEL_SHA256)" >&2
      return 1
    fi
  fi
  cat > "$work/config" <<'QIWO_GRAMMAR_CONFIG'
grammar:
  language: wanxiang-lts-zh-hans
  collocation_max_length: 6
  collocation_min_length: 2
  collocation_penalty: -14
  non_collocation_penalty: -6
  weak_collocation_penalty: -100
  rear_penalty: -18
QIWO_GRAMMAR_CONFIG
  # A sudo-launched macOS installer must write user data as the login user.
  if [[ -n "$grammar_owner" && "$(id -un)" != "$grammar_owner" ]]; then
    chown "$grammar_owner" "$work"/* "$work" || return 1
  fi
  qiwo_grammar_priv mkdir -p "$grammar_target" || return 1
  # Stage on the destination filesystem. Enable the configuration only after
  # the model is installed; restore an earlier model if the config swap fails.
  qiwo_grammar_priv bash -s -- "$grammar_target" "$QIWO_MODEL_FILENAME" \
    "$work/model" "$work/config" "$reuse" <<'QIWO_GRAMMAR_COMMIT'
set -euo pipefail
root="$1"
name="$2"
txn="$(mktemp -d "$root/.qiwo-grammar.XXXXXX")"
trap 'rm -rf "$txn"' EXIT
cp "$4" "$txn/config"
chmod 644 "$txn/config"
if [[ "$5" == 1 ]]; then
  mv "$txn/config" "$root/qiwo_grammar.yaml"
  exit 0
fi
cp "$3" "$txn/model"
chmod 644 "$txn/model"
if [[ -e "$root/$name" ]]; then
  mv "$root/$name" "$txn/previous-model"
fi
if ! mv "$txn/model" "$root/$name"; then
  [[ ! -e "$txn/previous-model" ]] || mv "$txn/previous-model" "$root/$name"
  exit 1
fi
if ! mv "$txn/config" "$root/qiwo_grammar.yaml"; then
  rm -f "$root/$name"
  [[ ! -e "$txn/previous-model" ]] || mv "$txn/previous-model" "$root/$name"
  exit 1
fi
QIWO_GRAMMAR_COMMIT
)

qiwo_grammar_install() {
  grammar_target="$1"
  local answer=""
  if [[ "$grammar_mode" == ask ]]; then
    grammar_mode=off
    if [[ "$grammar_explicit" == 0 && -t 0 ]]; then
      read -r -p "是否联网下载万象长句语法模型（~366 MB，可显著提升长句准确率）？[y/N] " answer || answer=""
      case "$answer" in y|Y|yes|YES|Yes) grammar_mode=download ;; esac
    fi
  fi
  [[ "$grammar_mode" != off ]] || return 0
  if qiwo_grammar_prepare; then
    echo "==> Wanxiang grammar installed: $grammar_target/$QIWO_MODEL_FILENAME"
  else
    echo "WARNING: 模型安装失败，保留原有语法配置，主程序安装不受影响。" >&2
  fi
  return 0
}
# END GENERATED QIWO GRAMMAR

# Both CMake and binary package upgrades overwrite the offline YAML. Restore
# the exact active settings even if the installer exits with an error.
install_with_grammar_preserved() (
  local grammar_target="$1" saved config="$1/qiwo_grammar.yaml"
  shift
  if [[ -f "$grammar_target/$QIWO_MODEL_FILENAME" ]] && qiwo_grammar_enabled "$config"; then
    saved="$(qiwo_grammar_priv mktemp "$grammar_target/.qiwo-grammar.XXXXXX")"
    qiwo_grammar_priv cp -p "$config" "$saved" || { qiwo_grammar_priv rm -f "$saved"; exit 1; }
    trap 'qiwo_grammar_priv mv -f "$saved" "$config" || exit 1' EXIT
  fi
  "$@"
)

# Package installers share these helpers but never prompt during auto-update.
install_binary_data() {
  local target="$1/share/qiwo/rime-data" source="$2" prefix="$1" option="${3:-}"
  shift 3
  qiwo_grammar_init
  grammar_hash_tool=sha256sum
  case "$option" in
    --with-grammar) grammar_mode=download ;;
    --without-grammar) grammar_mode=off ;;
    *) [[ "$grammar_mode" != ask ]] || grammar_mode=off ;;
  esac
  install_with_grammar_preserved "$target" "$@" cp -a --remove-destination "$source/usr/." "$prefix/"
  qiwo_grammar_install "$target"
}
# END QIWO BINARY INSTALLER HELPERS

usage() {
  cat <<'EOF'
Usage: ./install-linux.sh [options]

Build and install qiwo-ibusr on Linux.

Options:
  --prefix PATH          Install prefix, default: /usr
  --build-dir PATH       Build directory, default: build
  --rime-data-dir PATH   Override where Qiwo's bundled Rime data is installed
                         (default: PREFIX/share/qiwo/rime-data)
  --sync-bin PATH        Use a prebuilt shared qiwo-rime-sync executable
  --sync-core-dir PATH   Build shared qiwo-rime-sync from this qiwo-sync-core tree
  --with-grammar         Download and enable optional Wanxiang grammar (~366 MB)
  --without-grammar      Skip grammar download/import (default without a TTY)
  --grammar-file PATH    Import a local .gram file; verify the catalog SHA-256
  --grammar-mirror URL   Prefix the original download URL with this mirror
  --skip-grammar-sha256  Allow a custom local model (never bypasses download checks)
  --run-tests            Run CTest before installation
  --skip-setup           Do not auto-install system dependencies
  --skip-ibus-restart    Do not restart IBus after installation
  -h, --help             Show this help

Environment:
  PREFIX                 Same as --prefix
  builddir               Same as --build-dir
  RIME_DATA_DIR          Same as --rime-data-dir
  QIWO_RIME_SYNC_BIN     Same as --sync-bin
  QIWO_SYNC_CORE_DIR     Same as --sync-core-dir
  QIWO_INSTALL_GRAMMAR=1  Same as --with-grammar (0 skips)
  QIWO_GRAMMAR_FILE       Same as --grammar-file
  QIWO_GRAMMAR_MIRROR     Same as --grammar-mirror
EOF
}

prefix="${PREFIX:-/usr}"
build_dir="${builddir:-build}"
rime_data_dir="${RIME_DATA_DIR:-}"
sync_bin="${QIWO_RIME_SYNC_BIN:-}"
sync_core_dir="${QIWO_SYNC_CORE_DIR:-}"
run_tests=0
skip_setup=0
skip_ibus_restart=0
qiwo_grammar_init
grammar_hash_tool=sha256sum

while [[ $# -gt 0 ]]; do
  case "$1" in
    --with-grammar) grammar_mode=download; grammar_explicit=1; shift ;;
    --without-grammar) grammar_mode=off; grammar_explicit=1; shift ;;
    --grammar-file)
      grammar_file="${2:?missing value for --grammar-file}"
      grammar_mode=file; grammar_explicit=1; shift 2 ;;
    --grammar-mirror)
      grammar_mirror="${2:?missing value for --grammar-mirror}"
      grammar_explicit=1; shift 2 ;;
    --skip-grammar-sha256) grammar_skip_sha256=1; grammar_explicit=1; shift ;;
    --prefix)
      prefix="${2:?missing value for --prefix}"
      shift 2
      ;;
    --build-dir)
      build_dir="${2:?missing value for --build-dir}"
      shift 2
      ;;
    --rime-data-dir)
      rime_data_dir="${2:?missing value for --rime-data-dir}"
      shift 2
      ;;
    --sync-bin)
      sync_bin="${2:?missing value for --sync-bin}"
      shift 2
      ;;
    --sync-core-dir)
      sync_core_dir="${2:?missing value for --sync-core-dir}"
      shift 2
      ;;
    --run-tests)
      run_tests=1
      shift
      ;;
    --skip-setup)
      skip_setup=1
      shift
      ;;
    --skip-ibus-restart)
      skip_ibus_restart=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "ERROR: unknown option: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

if [[ "$(uname -s)" != "Linux" ]]; then
  echo "ERROR: install-linux.sh must be run on Linux." >&2
  exit 1
fi

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
if [[ -n "${HOME:-}" && -d "$HOME/.cargo/bin" ]]; then
  export PATH="$HOME/.cargo/bin:$PATH"
fi

build_path="$build_dir"
if [[ "$build_path" != /* ]]; then
  build_path="$script_dir/$build_path"
fi

need_cargo=1

need_git=0
if [[ -f "$script_dir/.gitmodules" ]]; then
  if [[ ! -f "$script_dir/qiwo-input-format-core/Cargo.toml" ]]; then
    need_git=1
  fi
  if [[ ! -e "$script_dir/qiwo-rime-data/rime_frost.schema.yaml" ]]; then
    need_git=1
  fi
  if [[ -z "$sync_bin" && -z "$sync_core_dir" &&
        ! -f "$script_dir/qiwo-sync-core/Cargo.toml" &&
        ! -f "$script_dir/../qiwo-sync-core/Cargo.toml" ]]; then
    need_git=1
  fi
fi

setup_args=()
[[ $need_cargo -eq 1 ]] && setup_args+=(--need-cargo)
[[ $need_git -eq 1 ]] && setup_args+=(--need-git)
[[ $skip_setup -eq 1 ]] && setup_args+=(--no-install)
bash "$script_dir/scripts/setup-linux-deps.sh" "${setup_args[@]}"

ensure_required_submodule() {
  local name="$1"
  local marker="$2"
  local hint="$3"

  if [[ -e "$script_dir/$marker" ]]; then
    return 0
  fi
  if [[ ! -f "$script_dir/.gitmodules" ]]; then
    echo "ERROR: required submodule $name is missing: $script_dir/$marker" >&2
    echo "$hint" >&2
    exit 1
  fi
  if ! command -v git >/dev/null 2>&1; then
    echo "ERROR: required submodule $name is missing and git is not available." >&2
    echo "$hint" >&2
    exit 1
  fi

  echo "--> $name submodule missing, initializing..."
  if ! git -C "$script_dir" submodule update --init --recursive "$name"; then
    echo "ERROR: failed to initialize $name submodule." >&2
    echo "$hint" >&2
    exit 1
  fi
  if [[ ! -e "$script_dir/$marker" ]]; then
    echo "ERROR: $name submodule is still missing after initialization." >&2
    echo "Expected: $script_dir/$marker" >&2
    exit 1
  fi
}

ensure_rime_frost() {
  ensure_required_submodule \
    "qiwo-rime-data" \
    "qiwo-rime-data/rime_frost.schema.yaml" \
    "Run git submodule update --init --recursive qiwo-rime-data, or clone with --recursive."
}

ensure_sync_core_source() {
  if [[ -n "$sync_bin" || -n "$sync_core_dir" ]]; then
    return 0
  fi
  if [[ -f "$script_dir/qiwo-sync-core/Cargo.toml" ]]; then
    return 0
  fi
  if [[ -f "$script_dir/../qiwo-sync-core/Cargo.toml" ]]; then
    return 0
  fi
  ensure_required_submodule \
    "qiwo-sync-core" \
    "qiwo-sync-core/Cargo.toml" \
    "Run git submodule update --init --recursive qiwo-sync-core, or pass --sync-bin PATH."
}

ensure_required_submodule "qiwo-input-format-core" "qiwo-input-format-core/Cargo.toml" \
  "Run git submodule update --init --recursive qiwo-input-format-core."
ensure_rime_frost
ensure_sync_core_source


# Qiwo 自带完整的 Rime 数据（qiwo-rime-data 子模块），共享层装进自己的目录，
# 不再借发行版共用的 /usr/share/rime-data。原先那 80 行探测（pkg-config /
# dpkg-query / rpm / pacman）连同「找不到就退出」的硬失败一并删掉：装机不再
# 依赖发行版的 rime-data 包，也不会覆盖同机其他 Rime 前端的数据。
if [[ -z "$rime_data_dir" ]]; then
  rime_data_dir="$prefix/share/qiwo/rime-data"
fi

cmake_args=(
  -S "$script_dir"
  -B "$build_path"
  -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_INSTALL_PREFIX="$prefix"
  -DCMAKE_INSTALL_DATADIR="$prefix/share"
  -DCMAKE_INSTALL_LIBEXECDIR="$prefix/lib"
  -DBUILD_TESTING=ON
  "-DQIWO_RIME_DATA_DIR=$rime_data_dir"
)
if [[ -n "$sync_bin" ]]; then
  if [[ ! -x "$sync_bin" ]]; then
    echo "ERROR: --sync-bin must point to an executable shared qiwo-rime-sync: $sync_bin" >&2
    exit 1
  fi
  sync_bin="$(cd -- "$(dirname -- "$sync_bin")" && pwd)/$(basename -- "$sync_bin")"
  cmake_args+=("-DQIWO_RIME_SYNC_BIN=$sync_bin")
fi
if [[ -n "$sync_core_dir" ]]; then
  if [[ ! -f "$sync_core_dir/Cargo.toml" ]]; then
    echo "ERROR: --sync-core-dir must point to qiwo-sync-core containing Cargo.toml: $sync_core_dir" >&2
    exit 1
  fi
  sync_core_dir="$(cd -- "$sync_core_dir" && pwd)"
  if ! command -v cargo >/dev/null 2>&1; then
    echo "ERROR: cargo is required to build qiwo-input-format-core. Install Rust/Cargo." >&2
    exit 1
  fi
  cmake_args+=("-DQIWO_SYNC_CORE_DIR=$sync_core_dir")
fi

cmake "${cmake_args[@]}"
cmake --build "$build_path"

if [[ $run_tests -eq 1 ]]; then
  (cd "$build_path" && ctest --output-on-failure)
fi

can_install_without_sudo=0
if [[ "$(id -u)" -eq 0 ]]; then
  can_install_without_sudo=1
elif [[ -d "$prefix" && -w "$prefix" ]]; then
  can_install_without_sudo=1
elif [[ ! -e "$prefix" ]]; then
  prefix_parent="$(dirname -- "$prefix")"
  if [[ -d "$prefix_parent" && -w "$prefix_parent" ]]; then
    can_install_without_sudo=1
  fi
fi

if [[ $can_install_without_sudo -eq 1 ]]; then
  install_with_grammar_preserved "$rime_data_dir" cmake --build "$build_path" --target install
else
  if ! command -v sudo >/dev/null 2>&1; then
    echo "ERROR: sudo is required for installing to $prefix. Re-run as root or use --prefix." >&2
    exit 1
  fi
  install_with_grammar_preserved "$rime_data_dir" sudo cmake --build "$build_path" --target install
fi

component_file="$prefix/share/ibus/component/qiwo.xml"
engine_file="$prefix/lib/qiwo/ibus-engine-qiwo"
settings_file="$prefix/bin/qiwo-webdav-settings"
settings_desktop_file="$prefix/share/applications/qiwo-webdav-settings.desktop"
sync_file="$prefix/share/qiwo/qiwo-rime-sync"
rime_frost_schema_file="$rime_data_dir/rime_frost.schema.yaml"
if [[ ! -f "$component_file" ]]; then
  echo "ERROR: IBus component was not installed: $component_file" >&2
  echo "Installed qiwo.xml files under $prefix:" >&2
  find "$prefix" -path '*/ibus/component/qiwo.xml' -print 2>/dev/null || true
  exit 1
fi
if [[ ! -x "$engine_file" ]]; then
  echo "ERROR: IBus engine executable was not installed or is not executable: $engine_file" >&2
  exit 1
fi
if [[ ! -x "$settings_file" ]]; then
  echo "ERROR: WebDAV settings executable was not installed or is not executable: $settings_file" >&2
  exit 1
fi
if [[ ! -f "$settings_desktop_file" ]]; then
  echo "ERROR: WebDAV settings desktop entry was not installed: $settings_desktop_file" >&2
  exit 1
fi
if [[ ! -x "$sync_file" ]]; then
  echo "ERROR: WebDAV sync executable was not installed or is not executable: $sync_file" >&2
  exit 1
fi
if ! sync_help="$("$sync_file" --help 2>&1)"; then
  echo "ERROR: installed qiwo-rime-sync did not run --help successfully: $sync_file" >&2
  echo "$sync_help" >&2
  exit 1
fi
if ! grep -Eq 'init-frost|sync-user-dict' <<<"$sync_help"; then
  echo "ERROR: installed qiwo-rime-sync does not look like the shared qiwo-sync-core CLI: $sync_file" >&2
  echo "Expected --help output to mention init-frost or sync-user-dict." >&2
  exit 1
fi
if [[ ! -f "$rime_frost_schema_file" ]]; then
  echo "ERROR: bundled schema was not installed: $rime_frost_schema_file" >&2
  echo "Make sure the qiwo-rime-data submodule is initialized:" >&2
  echo "  git submodule update --init --recursive qiwo-rime-data" >&2
  exit 1
fi

# 只查 schema 是不够的：它在时 default.yaml、lua/ 都可能是缺的。
# 这三样各自对应一个曾经真实存在的缺口——
#   default.yaml 被 CMake 的 PATTERN EXCLUDE 掉，于是 schema_list、F4 热键、
#     switcher/save_options 全都没装上，自动空格的状态从来没被记住过；
#   lua/ 没有对应的 FILES_MATCHING pattern，装出来的是一批引用不存在脚本的方案。
rime_default_file="$rime_data_dir/default.yaml"
if [[ ! -f "$rime_default_file" ]]; then
  echo "ERROR: bundled default.yaml was not installed: $rime_default_file" >&2
  echo "Without it Rime falls back to its own schema_list, so Qiwo's schemas," >&2
  echo "the F4 switcher hotkey and switcher/save_options are all missing." >&2
  exit 1
fi
if ! grep -q 'auto_commit_spacing' "$rime_default_file"; then
  echo "ERROR: installed default.yaml has no switcher/save_options entry for" >&2
  echo "auto_commit_spacing; the remembered auto-spacing state would be lost: $rime_default_file" >&2
  exit 1
fi
if [[ ! -f "$rime_data_dir/lua/corrector.lua" ]]; then
  echo "ERROR: bundled lua scripts were not installed: $rime_data_dir/lua/" >&2
  echo "Every distributed schema references them (lua_translator@*date_translator," >&2
  echo "lua_processor@*select_character, ...), so they would fail to load." >&2
  exit 1
fi

# 旧版本把内置数据装进发行版共用的 /usr/share/rime-data。共享层迁到齐我自己
# 的目录之后，那批文件不会被覆盖也不会被删掉，而且它们当年**覆盖过发行版自己
# 的 14 个同名文件**（essay.txt、symbols.yaml、punctuation.yaml、
# luna_pinyin.dict.yaml，以及 bopomofo / cangjie5 / stroke 各方案），同机其他
# Rime 前端从那以后一直在用白霜的版本。
#
# 这里只检测并提示，不自动删除：这是系统共享目录，而且删掉齐我装进去的文件也
# 恢复不了被覆盖的发行版原件——那要重装发行版的数据包。该怎么处置是使用者的
# 决定，不是安装脚本的。
legacy_data_dir=""
for candidate in /usr/share/rime-data /usr/local/share/rime-data /usr/share/rime/data; do
  if [[ -f "$candidate/rime_frost.schema.yaml" && "$candidate" != "$rime_data_dir" ]]; then
    legacy_data_dir="$candidate"
    break
  fi
done
if [[ -n "$legacy_data_dir" ]]; then
  cat >&2 <<LEGACY_EOF

WARNING: 检测到旧版本装在发行版共用目录里的内置数据：
  ${legacy_data_dir}

齐我现在把共享数据装在 ${rime_data_dir}，不再动这个目录。旧文件不影响齐我，
但它们仍会被同机其他 Rime 前端（fcitx5-rime 等）读到；当年安装时还覆盖过
发行版自己的 essay.txt / symbols.yaml / punctuation.yaml /
luna_pinyin.dict.yaml 以及 bopomofo / cangjie5 / stroke 等方案文件。

要恢复发行版原样，重装数据包即可（会覆盖回官方版本）：
  Debian/Ubuntu:  sudo apt install --reinstall librime-data
  Fedora/RHEL:    sudo dnf reinstall rime-data
  Arch:           sudo pacman -S rime-data

只属于白霜、发行版没有的文件（rime_frost*、moqi*、cn_dicts*/ 等）需要手工删：
  ls ${legacy_data_dir}/rime_frost* ${legacy_data_dir}/cn_dicts* 2>/dev/null

LEGACY_EOF
fi

qiwo_grammar_install "$rime_data_dir"

if [[ $skip_ibus_restart -eq 0 ]]; then
  if command -v ibus >/dev/null 2>&1; then
    ibus restart || echo "WARNING: failed to restart IBus; restart it manually." >&2
  else
    echo "WARNING: ibus command not found; restart IBus manually after installing." >&2
  fi
fi

cat <<EOF

Installed qiwo-ibusr to $prefix.

Next steps:
  1. Run ibus-setup and add Qiwo/Rime if it is not already listed.
  2. Switch to the input method from your desktop input source menu.
  3. Open "WebDAV 设置" from the IBus panel to configure sync.

Installed files checked:
  $component_file
  $engine_file
  $settings_file
  $settings_desktop_file
  $sync_file
  $rime_frost_schema_file
EOF

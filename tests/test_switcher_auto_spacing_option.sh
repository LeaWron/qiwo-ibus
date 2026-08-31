#!/usr/bin/env bash
set -euo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

python3 - "$root" <<'PY'
import sys
from pathlib import Path

root = Path(sys.argv[1])


def fail(message: str) -> None:
    print(message, file=sys.stderr)
    sys.exit(1)


def require_contains(text: str, needle: str, label: str) -> None:
    if needle not in text:
        fail(f"{label} missing: {needle}")


def require_not_contains(text: str, needle: str, label: str) -> None:
    if needle in text:
        fail(f"{label} should not contain: {needle}")


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


settings_header = read(root / "rime_settings.h")
settings_source = read(root / "rime_settings.c")
engine_source = read(root / "rime_engine.c")
main_source = read(root / "rime_main.c")
cmake_source = read(root / "CMakeLists.txt")

# The switcher hotkey and the auto_commit_spacing switch ship in the bundled
# data. They used to be spliced into the user's default.custom.yaml, which
# destroyed hand-edited configs: a file starting with `patch: # comment` did not
# match the anchor, so a second top-level `patch:` key was appended and yaml-cpp
# kept only the last one, discarding the user's schema_list.
if (root / "qiwo_rime_default_config.c").exists():
    fail("qiwo_rime_default_config.c is back; settings belong to the bundled data")
require_not_contains(main_source, "qiwo_rime_default_config",
                     "startup must not write to the user's config")
require_not_contains(cmake_source, "qiwo_rime_default_config",
                     "build must not include the removed splicer")

frost_default = read(root / "qiwo-rime-data" / "default.yaml")
require_contains(frost_default, "- F4",
                 "bundled default.yaml adds the F4 switcher hotkey")
require_contains(frost_default, "- auto_commit_spacing",
                 "bundled default.yaml persists the auto spacing option")
frost_schema = read(root / "qiwo-rime-data" / "rime_frost.schema.yaml")
require_contains(frost_schema, "- name: auto_commit_spacing",
                 "bundled schema declares the auto spacing switch")
require_contains(frost_schema, "关闭中英数字自动空格",
                 "switch keeps its Chinese state labels")
require_contains(frost_schema, "开启中英数字自动空格",
                 "switch keeps its Chinese state labels")

# Auto spacing is opt-in and remembered per device, so a machine with no saved
# choice must start with it off.
require_contains(settings_source, ".auto_commit_spacing_enabled = FALSE,",
                 "auto spacing defaults to off")
require_not_contains(settings_source, ".auto_commit_spacing_enabled = TRUE,",
                     "auto spacing must not default to on")

if "ibus_rime_get_initial_auto_commit_spacing_option" not in settings_header:
    fail("rime_settings.h does not declare the auto_commit_spacing option helper")
if "user_config_open" not in settings_source:
    fail("rime_settings.c does not use Rime user_config_open for user.yaml")
if "var/option/auto_commit_spacing" not in settings_source:
    fail("rime_settings.c does not read the switcher-saved user option")
if "input/auto_commit_spacing" not in settings_source:
    fail("rime_settings.c does not preserve input/auto_commit_spacing fallback")
if "auto_commit_spacing" not in engine_source or "set_option" not in engine_source:
    fail("rime_engine.c does not seed auto_commit_spacing on Rime sessions")
if "get_option" not in engine_source or '"auto_commit_spacing"' not in engine_source:
    fail("rime_engine.c does not read live auto_commit_spacing before commit")
if "g_ibus_rime_settings.auto_commit_spacing_enabled)" in engine_source:
    fail("rime_engine.c still formats commits from the static global setting")
if "ibus_engine_get_surrounding_text" not in engine_source:
    fail("rime_engine.c does not pass IBus surrounding text to the formatter")
if "commit.text, before_cursor, after_cursor" not in engine_source:
    fail("rime_engine.c does not pass cursor context to qiwo-input-format-core")
if "ibus_rime_engine_maybe_commit_direct_text" not in engine_source:
    fail("rime_engine.c does not format safe direct ASCII input after Rime passes it through")
if "IBUS_RELEASE_MASK | IBUS_CONTROL_MASK | IBUS_MOD1_MASK" not in engine_source:
    fail("rime_engine.c direct input fallback is missing conservative modifier guards")
if "g_strcmp0(formatted_text, direct_text)" not in engine_source:
    fail("rime_engine.c direct input fallback must only eat changed formatted text")
if "switcher_auto_spacing_option" not in cmake_source:
    fail("CMakeLists.txt does not register the switcher auto spacing smoke test")

# The device id lands in a sync/ directory name, a WebDAV path segment and a
# double-quoted YAML scalar, so it is whitelisted the same way as in
# qiwo-sync-core and qiwo-android.
require_contains(main_source, "c == '.' ||",
                 "installation_id sanitiser keeps the shared whitelist")
require_not_contains(main_source, "if (c == ' ' || c == ':' || c == '\\\\' || c == '/') c = '-';",
                     "installation_id sanitiser must not use the old blacklist")
PY

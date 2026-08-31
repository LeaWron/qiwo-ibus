# 齐我输入法 Linux 端安装指南

## 系统要求

- Linux（任何发行版）
- IBus 1.5+
- librime 1.x
- CMake 3.10+
- make
- GCC 或 Clang（支持 C11）
- Rust/Cargo 1.85+（从源码构建共享同步命令和中英数字自动空格库时需要；使用 `--sync-bin` 只能跳过同步命令构建）
- libnotify
- GTK 3
- libsecret（Secret Service 密码存储）

## 依赖安装

### Debian / Ubuntu

```bash
sudo apt install \
  ibus libibus-1.0-dev \
  librime-dev \
  libnotify-dev libgtk-3-dev libsecret-1-dev \
  cmake make gcc pkg-config cargo rustc
```

### Fedora

```bash
sudo dnf install \
  ibus ibus-devel \
  librime librime-devel \
  libnotify-devel gtk3-devel libsecret-devel \
  cmake make gcc pkg-config cargo rust
```

### Arch Linux

```bash
sudo pacman -S \
  ibus \
  librime \
  libnotify gtk3 libsecret \
  cmake make gcc pkgconf rust
```

### openSUSE

```bash
sudo zypper install \
  ibus ibus-devel \
  librime-devel \
  libnotify-devel gtk3-devel libsecret-devel \
  cmake make gcc pkg-config cargo rust
```

如果发行版仓库里的 Cargo/Rust 低于 1.85（例如 Debian 10 常见旧版本），系统包安装后仍然无法编译 `qiwo-sync-core`。这种情况下使用 rustup 安装当前稳定工具链，并确保 `~/.cargo/bin` 在 `PATH` 中：

```bash
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
. "$HOME/.cargo/env"
rustup default stable
cargo --version
rustc --version
```

## 源码准备

qiwo-ibusr 使用系统包管理器安装的 librime，不需要本地 `librime` 子模块。普通克隆即可：

```bash
git clone https://github.com/qiwo/qiwo-ibusr.git
cd qiwo-ibusr
```

`install-linux.sh` 会在需要时自动初始化必需子模块：

- `qiwo-rime-data`：默认输入方案与词库（rime-frost 的 Qiwo 修改版）
- `qiwo-sync-core`：共享 WebDAV 同步命令
- `qiwo-input-format-core`：共享提交文本格式化库

如果要手动初始化 `qiwo-ibusr` 内部子模块，只需要拉这三个：

```bash
git submodule update --init --recursive qiwo-rime-data qiwo-sync-core qiwo-input-format-core
```

> 注意：librime 和 plum 子模块仅用于参考，编译时使用系统中已安装的 `librime-dev`。
> WebDAV 同步命令来自共享的 `qiwo-sync-core`。源码安装默认使用仓库内置的 `qiwo-sync-core` 子模块；如果需要覆盖，可以用 `--sync-core-dir` 指定其他源码目录，或用 `--sync-bin` 指定预构建的 `qiwo-rime-sync`。
> 中英数字自动空格来自共享的 `qiwo-input-format-core`，源码安装会构建 `libqiwo_input_format` 并随 IBus engine 一起安装。

## 编译

推荐直接使用一键安装脚本：

```bash
cd qiwo-ibusr
./install-linux.sh
```

脚本会在 apt/dnf/pacman/zypper 系发行版上自动安装系统依赖，初始化必需子模块，配置 CMake、编译、安装并重启 IBus。依赖检查覆盖 IBus、librime、Rime 数据、GTK 3、libnotify、libsecret、CMake、make、C 编译器、pkg-config，以及默认源码构建同步命令所需的 Rust/Cargo 1.85+。其他发行版请先按本机包管理器安装这些依赖。常用参数：

```bash
# 指定安装前缀
./install-linux.sh --prefix /usr/local

# 改变内置 Rime 数据的安装位置（默认 PREFIX/share/qiwo/rime-data）
./install-linux.sh --rime-data-dir /opt/qiwo/rime-data

# 可选：指定其他 qiwo-sync-core 源码目录构建共享同步命令
./install-linux.sh --sync-core-dir ../qiwo-sync-core

# 或指定预构建的共享同步命令
./install-linux.sh --sync-bin /path/to/qiwo-rime-sync

# 安装前运行 CTest
./install-linux.sh --run-tests
```

也可以手动编译安装：

```bash
cd qiwo-ibusr
git submodule update --init --recursive qiwo-rime-data qiwo-sync-core

# 配置（默认安装到 /usr）
mkdir -p build && cd build
cmake .. -DCMAKE_INSTALL_PREFIX=/usr

# 如果 qiwo-input-format-core 不在 ../qiwo-input-format-core：
# cmake .. -DCMAKE_INSTALL_PREFIX=/usr -DQIWO_INPUT_FORMAT_CORE_DIR=/path/to/qiwo-input-format-core

# 编译
make

# 安装
sudo make install
```

安装后的文件布局：

```
/usr/lib/qiwo/ibus-engine-rime          # IBus 引擎可执行文件
/usr/lib/qiwo/libqiwo_input_format.so   # qiwo-input-format-core 提交文本格式化库
/usr/share/qiwo/qiwo-rime-sync          # qiwo-sync-core 共享 WebDAV 同步命令
/usr/bin/qiwo-webdav-settings           # WebDAV 图形设置窗口
/usr/share/qiwo/icons/                   # 图标文件
/usr/share/applications/qiwo-webdav-settings.desktop  # 桌面菜单入口
/usr/share/ibus/component/qiwo.xml       # IBus 组件注册文件
/usr/share/qiwo/rime-data/               # 内置 Rime 共享数据（齐我独有，不与发行版共用）
/usr/share/qiwo/rime-data/default.yaml   # 方案列表、F4 热键、switcher/save_options
/usr/share/qiwo/rime-data/ibus_rime.yaml # 默认 UI 配置文件
/usr/share/qiwo/rime-data/lua/           # 各方案引用的 31 个 lua 脚本
```

## 启用输入法

### 1. 重启 IBus

```bash
ibus restart
```

### 2. 添加输入法

```bash
# 方式一：命令行
ibus-setup

# 在 IBus 设置窗口中：
# 点击「输入法」标签 → 「添加」→ 搜索「齐我」→ 添加
```

### 3. 切换到齐我输入法

使用 IBus 快捷键 `Super + Space`（或你的自定义快捷键）切换输入法。

### 从旧版本升级：`/usr/share/rime-data` 里的残留

**旧版本把内置数据装进了发行版共用的 `/usr/share/rime-data`。** 共享层迁到
`/usr/share/qiwo/rime-data` 之后，那批文件不会被覆盖也不会被删除。它们不影响齐我，
但仍会被同机其他 Rime 前端（fcitx5-rime 等）读到。

更要紧的是，当年安装时**覆盖过发行版自己的 14 个同名文件**——`essay.txt`（共享的
二元语法模型）、`symbols.yaml`、`punctuation.yaml`、`key_bindings.yaml`、
`luna_pinyin.dict.yaml`，以及 `bopomofo` / `cangjie5` / `stroke` / `radical_pinyin`
各方案。删掉齐我装进去的文件并**不能**把这些恢复原样，需要重装发行版的数据包：

```bash
sudo apt install --reinstall librime-data   # Debian/Ubuntu
sudo dnf reinstall rime-data                # Fedora/RHEL
sudo pacman -S rime-data                    # Arch
```

只属于白霜、发行版没有的文件（`rime_frost*`、`moqi*`、`cn_dicts*/`、`lua/` 等）需要
手工删除。`install-linux.sh` 检测到这种残留时会提示，但**不会自动删** —— 那是系统
共享目录，且删除也恢复不了被覆盖的原件，该怎么处置由你决定。

安装会把 `qiwo-rime-data` 子模块中的方案文件平铺安装到**齐我自己的**共享数据
目录 `/usr/share/qiwo/rime-data/`，而不是发行版共用的 `/usr/share/rime-data/`。
这样既不会改变同机其他 Rime 前端（fcitx5-rime 等）看到的数据，也不会被发行版
更新 rime-data 时覆盖。
方案列表、`F4` 方案选单热键与 `中英数字自动空格` 开关都随这份分发数据一起提供，
**齐我不会创建或修改你的 `default.custom.yaml`**——那是你的文件，你在其中写的
任何 patch 都会照 Rime 的规则覆盖分发层的默认值。

（早期版本会往 `default.custom.yaml` 里拼接这些设置。那套做法在文件被手工编辑过时
会出错：例如首行写成 `patch: # 我的配置`，拼接找不到锚点就会再追加一个顶层
`patch:` 键，而 yaml-cpp 只取最后一个，你原有的 `schema_list` 会被静默丢弃。）

`中英数字自动空格` **默认关闭**，从方案选单打开后状态会被记住（写入
`~/.config/ibus/rime/user.yaml` 的 `var/option/`）。该状态是**本机设置，不参与
WebDAV 同步**——在一台机器上打开不会影响其他设备。真正的提交文本格式化由
`qiwo-input-format-core` 执行。

如果列表里没有「齐我输入法」，先确认 IBus component 已安装并重启 IBus：

```bash
ls /usr/share/ibus/component/qiwo.xml
ibus restart
ibus list-engine | grep -i qiwo
```

如果使用 `--prefix /usr/local` 安装，component 路径通常是 `/usr/local/share/ibus/component/qiwo.xml`；部分发行版的 IBus 默认只扫描 `/usr/share/ibus/component`，这种情况下请安装到 `/usr`。

## 配置中英数字自动空格

Linux 端默认开启提交文本自动空格。该功能只在 Rime commit text 进入 IBus 提交接口前生效，不会修改候选、preedit、输入码、词库或学习数据。默认配置位于 `ibus_rime.yaml`：

```yaml
input:
  auto_commit_spacing: true
```

也可以在 Rime 方案选单中切换：按 `Ctrl + \`` 或 `F4` 打开方案选单，切换 **中英数字自动空格**。通过方案选单切换的状态会被 Rime 记住，并立即影响后续上屏文本。

需要设定默认值时，在用户 Rime 配置中覆盖 `input/auto_commit_spacing: false`，然后重新部署或重启输入法。Linux 端会优先使用方案选单保存的状态；没有保存状态时才使用 `input/auto_commit_spacing`，最后默认开启。Linux 端会在提交文本时读取 IBus surrounding text，用于处理光标前后边界；如果目标应用不提供 surrounding text，则退回为只处理本次提交文本内部的空格规则。

## 配置 WebDAV 同步

WebDAV 同步可以在图形窗口中配置。可以从桌面应用菜单搜索 **Qiwo WebDAV Settings** / **齐我 WebDAV 设置**，也可以直接运行：

```bash
qiwo-webdav-settings
```

切换到齐我输入法后，如果当前桌面显示 IBus 属性菜单，也可以在 IBus 输入法面板中点击 **「WebDAV 设置」**。填写 WebDAV Server URL、Remote Path、用户名、密码、设备标识和自动同步间隔，然后点击保存。

图形设置的地址格式和 Windows/macOS 保持一致：Server URL 是 WebDAV 账号或目录的基础地址，Remote Path 是齐我同步目录，默认值为 `qiwo-rime-sync`。例如：

```text
Server URL:  https://dav.example.com/remote.php/dav/files/username
Remote Path: qiwo-rime-sync
```

同步命令实际使用的完整远端目录 URL 会拼成：

```text
https://dav.example.com/remote.php/dav/files/username/qiwo-rime-sync
```

设置窗口还提供 **测试连接** 和 **立即同步**：

- **测试连接** 使用当前窗口内容执行一次 dry-run，不会修改远端或本地数据。
- **立即同步** 使用当前有效配置执行完整同步，并在窗口中显示结果或失败原因。完整同步会先调用 Rime 的 `sync_user_data()` 导出词库到 `sync/<device-id>/`，再通过 `qiwo-sync-core` 同步配置文件和词库快照，成功后再次调用 `sync_user_data()` 导入合并结果，并触发一次 Rime 完整重新部署。

`Sync Now` 会把同步请求交给正在运行的 Qiwo IBus engine 执行，避免独立设置窗口直接打开 Rime 用户词库。如果提示无法联系 engine，请先切换到齐我输入法或执行 `ibus engine qiwo` 后重试。

密码优先保存到桌面 Secret Service（例如 GNOME Keyring、KWallet 兼容服务）。如果当前桌面没有可用的 Secret Service，会回退写入 `~/.config/qiwo/webdav.conf`，文件权限会设置为 `0600`，设置窗口会显示当前密码存储模式。

环境变量仍然可用，并且优先级高于图形保存的配置。需要临时覆盖或继续使用脚本配置时，在 shell 配置文件（`~/.bashrc`、`~/.zshrc` 或 `~/.profile`）中添加：

```bash
# 完整 WebDAV 远端目录 URL；这是兼容旧版脚本的覆盖入口
export QIWO_WEBDAV_URL="https://dav.example.com/qiwo-rime-sync"

# 凭据（如需要）
export QIWO_WEBDAV_USERNAME="username"
export QIWO_WEBDAV_PASSWORD="password"

# 设备标识（可选，默认使用系统 hostname）
export QIWO_DEVICE_ID="linux-main"

# 自动同步间隔，单位分钟；0 表示禁用
export QIWO_AUTO_SYNC_INTERVAL_MINUTES="30"
```

配置完成后，重新登录或执行 `source ~/.bashrc` 使环境变量生效。

自动同步间隔的优先级如下：

1. `QIWO_AUTO_SYNC_INTERVAL_MINUTES` 环境变量。
2. `ibus_rime.yaml` 中的 `sync/auto_sync_interval_minutes`。
3. 图形窗口保存的自动同步间隔。
4. 默认禁用（`0`）。

## 使用同步

### 手动同步

在 IBus 输入法面板中，点击齐我输入法旁边的 **「WebDAV 同步」** 按钮（同步图标）。

该入口和 Windows/macOS 的完整同步流程一致，会同步配置文件和 Rime 导出的用户词库快照。同步完成后，结果会通过桌面通知显示。

### 命令行测试

```bash
cd /usr/share/qiwo

# 预览模式（不实际写入）
QIWO_WEBDAV_URL="https://dav.example.com/qiwo-rime-sync" \
QIWO_WEBDAV_USERNAME="username" \
QIWO_WEBDAV_PASSWORD="password" \
qiwo-rime-sync sync \
  --rime-user-dir ~/.config/ibus/rime \
  --remote-url "$QIWO_WEBDAV_URL" \
  --username "$QIWO_WEBDAV_USERNAME" \
  --password-env QIWO_WEBDAV_PASSWORD \
  --device-id "linux-main" \
  --dry-run
```

### 定时自动同步

自动同步由 IBus 引擎按分钟间隔触发。可在 **WebDAV 设置** 窗口中填写间隔，或在 `ibus_rime.yaml` 中配置：

```yaml
sync:
  auto_sync_interval_minutes: 30
```

设置为 `0` 表示禁用自动同步。

## 命令行参考

```bash
qiwo-rime-sync <mode> [options]

模式:
  sync                    双向同步（默认）
  push                    仅上传本地文件到远程
  pull                    仅从远程下载文件
  init-frost              自检共享数据目录是否完整
  sync-user-dict          仅同步 Rime 用户词典快照

选项:
  --rime-user-dir <dir>   Rime 用户数据目录（必填）
  --remote-url <url>      完整 WebDAV 远端目录 URL（必填）
  --username <name>       WebDAV Basic Auth 用户名
  --password-env <var>    从环境变量读取密码
  --device-id <id>        设备标识（默认使用主机名）
  --json                  以 JSON 格式输出结果
```

## 数据存储位置

| 内容 | 路径 |
|------|------|
| Rime 用户配置 | `~/.config/ibus/rime/` |
| Rime 共享数据 | `/usr/share/qiwo/rime-data/` |
| 同步清单 | `~/.config/ibus/rime/.qiwo-sync/manifest.json` |
| 冲突备份 | `~/.config/ibus/rime/.qiwo-sync/backups/` |
| WebDAV 图形配置 | `~/.config/qiwo/webdav.conf` |
| WebDAV 环境覆盖 | `QIWO_WEBDAV_URL`、`QIWO_WEBDAV_USERNAME`、`QIWO_WEBDAV_PASSWORD`、`QIWO_DEVICE_ID`、`QIWO_AUTO_SYNC_INTERVAL_MINUTES` |

## 同步命令排障

Linux 安装的 `qiwo-rime-sync` 应来自 `qiwo-sync-core`。可用以下命令确认：

```bash
/usr/share/qiwo/qiwo-rime-sync --help | grep -E 'init-frost|sync-user-dict'
```

如果安装时报 `qiwo-sync-core source tree was not found`，请确认已初始化子模块，或显式传入源码目录：

```bash
git submodule update --init --recursive qiwo-sync-core
./install-linux.sh --sync-core-dir ../qiwo-sync-core
```

如果安装时报 `cargo was not found`，请安装 Rust/Cargo，或改用预构建命令：

```bash
./install-linux.sh --sync-bin /path/to/qiwo-rime-sync
```

如果机器上曾安装过旧的同步脚本，重新安装后确认 `/usr/share/qiwo/qiwo-rime-sync --help` 能看到 `init-frost` 或 `sync-user-dict`。看不到这些命令时，说明仍在运行旧文件，需要重新安装或检查安装前缀。

## 卸载

```bash
cd qiwo-ibusr/build
sudo make uninstall
# 或手动删除安装的文件
```

删除用户数据（可选）：

```bash
rm -rf ~/.config/ibus/rime
```

重新启动 IBus：

```bash
ibus restart
```

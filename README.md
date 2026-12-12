# 齐我输入法 · Linux（IBus）

> **开源声明与上游说明**
>
> 本项目基于 [rime/ibus-rime](https://github.com/rime/ibus-rime) 二次开发，遵循上游的 [GNU GPL-3.0+](LICENSE)。
> 在上游基础上，我们集成了齐我词库、WebDAV 跨端同步和伴侣端（齐我助手），并优化了 Linux 下的 IBus 安装流程。

Qiwo Input Method for Linux —— 基于 [RIME | 中州韵输入法引擎](https://rime.im)
的 IBus 引擎，派生自 [rime/ibus-rime](https://github.com/rime/ibus-rime)。

仓库：[LeaWron/qiwo-ibus](https://github.com/LeaWron/qiwo-ibus)。
仓库名与 Linux IBus 前端对应；新版本使用 `ibus-v<版本>`，历史 `lin-v0.1.0` 至 `lin-v0.1.9` 的标签与下载链接继续有效。

授权条款：GPLv3-or-later

## 安装

从 [qiwo-releases](https://github.com/LeaWron/qiwo-releases/releases) 下载
IBus 发布中的 `qiwo-ibus-<版本>.tar.gz`：

```sh
tar -xzf qiwo-ibus-0.1.1.tar.gz
cd qiwo-ibus-0.1.1
./install.sh
```

装到 `/usr`（可用 `PREFIX=` 覆盖）。装完在 IBus 设置里添加「齐我输入法」。

装出来的东西：

| 路径 | 内容 |
|------|------|
| `/usr/libexec/qiwo/ibus-engine-qiwo` | IBus 引擎 |
| `/usr/libexec/qiwo/libqiwo_input_format.so` | 中英数字自动空格（qiwo-input-format-core） |
| `/usr/libexec/qiwo/qiwo-companion` | 齐我助手（桌面伴随应用，随包分发） |
| `/usr/share/qiwo/rime-data/` | 内置白霜数据（`shared_data_dir`） |
| `/usr/share/qiwo/VERSION` | 版本号，助手靠它判断本机装的是哪一版 |

## 面板菜单

| 菜单项 | 作用 |
|--------|------|
| 中/英 | 切换 `ascii_mode` |
| 重新部署 | 重新加载用户目录 |
| 同步 | WebDAV 同步用户数据 |
| 齐我助手 | 打开桌面伴随应用 |
| 检查更新 | 拉起助手并直接进更新流程 |

「检查更新」发现新版时给「立即更新」按钮：下载 tarball → 解包 →
`pkexec` 提权跑包内 `install.sh` → 重启 ibus。`pkexec` 弹的是图形授权框，
全程不需要终端。

## 与上游 ibus-rime 的差别

- **自带数据**：不依赖发行版的 `rime-data` / plum，安装包内含
  [白霜拼音](https://github.com/gaboolic/rime-frost)（经 qiwo-rime-data 整理），
  装完即用。数据装在 `/usr/share/qiwo/rime-data`，不与系统 rime-data 混淆。
- **WebDAV 同步**：链接 `qiwo-sync-core`，与 Windows / macOS / Android 共用
  同一套同步协议。配置在 `$XDG_CONFIG_HOME/qiwo/webdav.conf`（GKeyFile 格式），
  密码优先存进 Secret Service（GNOME Keyring / KWallet，schema `im.qiwo.webdav`），
  没有可用钥匙环时才落到文件明文并标 `password_storage_mode=local-file`。
  齐我助手读写的是同一份文件与同一个钥匙环条目，两边改哪边都一样。
- **中英数字自动空格**：链接 `qiwo-input-format-core`，默认关闭，
  由 `switcher/save_options` 记忆开关状态。
- **桌面助手**：面板菜单可拉起 `qiwo-companion`，并支持一键应用内更新。

## 从源码构建

依赖可以用脚本一次装好（支持 apt / apt-get / dnf / pacman / zypper）：

```sh
./scripts/setup-linux-deps.sh
```

它装的是（以 Debian/Ubuntu 包名为例）：

- 构建：`cmake`（≥3.10）、`make`、`gcc`、`pkg-config`
- 引擎：`libibus-1.0-dev`、`librime-dev`、`librime-data`、`libnotify-dev`、
  `libgtk-3-dev`、`libsecret-1-dev`
- 助手运行期：`libwebkit2gtk-4.1-0`
- `cargo` / `rustc`（构建 qiwo-sync-core 与 qiwo-input-format-core，缺了才装）

然后：

```sh
git submodule update --init --recursive
cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -S . -B build
cmake --build build -j$(nproc)
sudo cmake --install build
```

## 发布

打 `ibus-v<版本>` tag 触发 `release-ci`：构建 → 从 qiwo-releases 取最新
`companion-v*` 的 deb 抽出助手一起打包 → 校验产物 → 发布到 qiwo-releases。

**tag 版本必须与 `CMakeLists.txt` 里的 `qiwo_ibus_version` 一致**，
CI 会对账，不一致直接失败。原因是 `/usr/share/qiwo/VERSION` 的内容来自 CMake
而非 tag：两者不一致时，用户点完「立即更新」装好了，助手再查还是说有新版本，
陷入永远更新不完的循环。

## 致谢

派生自 [rime/ibus-rime](https://github.com/rime/ibus-rime)，
构建于 [librime](https://github.com/rime/librime) 之上，
默认方案来自 [rime-frost](https://github.com/gaboolic/rime-frost)。

### 助手发布基线

内置齐我助手由 `companion.lock.json` 固定通用版本及源码提交。构建从三端齐全的正式通用发布下载，校验发布清单和 SHA-256；取用失败会停止发布，不再选择各自的“最新版本”或省略助手。更新基线时同步各端锁文件。

同步内容管理已接入本体：助手先生成预览，再由原生任务执行共享 `cleanup-residuals` 命令，备份后清理所选旧设备快照，并保留学习词库。清理与本机同步、部署互斥；其他设备须按助手提示暂停。旧版本助手或输入法需一并升级。

清理接口使用 `qiwo-cleanup-v2`，支持按预览任务 ID 取消；须与通用助手 0.1.12 一同分发。

共享助手 0.1.17 起支持独立更新：助手里分别提供“更新助手”和“更新输入法”。新版助手下载校验后安装到用户数据目录，启动确认成功后才切换；保留旧版，不修改输入法程序或词库。后续从输入法菜单打开，会使用比内置版更新且校验通过的用户版；输入法整包内置版本更高时优先使用更高版本。旧整包需先升级一次，以部署支持这段启动逻辑的助手。

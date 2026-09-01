#ifndef QIWO_UPDATE_H_
#define QIWO_UPDATE_H_

#include <gio/gio.h>
#include <glib.h>

G_BEGIN_DECLS

/**
 * 一次更新检查的结果。
 *
 * 数据来自分发仓 qiwo-releases 的 appcast/linux.ini —— 一份 GKeyFile 格式的
 * 极简清单，由 qiwo-lin 的发布流程写入。没有走 GitHub 的 releases API：那要
 * 解析 JSON（等于新增 json-glib 依赖，或者用 grep 硬凑），而且
 * /releases/latest 返回的是全仓最新的一个，可能是 win 或 android 的。
 */
typedef struct {
  gchar* version;    /* "0.2.6" */
  gchar* url;        /* tar.gz 下载地址 */
  gchar* sha256;     /* tar.gz 的十六进制摘要，安装前必须核对 */
  gchar* notes_url;  /* release 页面，给「查看更新内容」用 */
} QiwoUpdateInfo;

/** 编译进二进制的当前版本（CMake 的 qiwo_ibus_version）。 */
const gchar* qiwo_update_current_version(void);

/**
 * 比较两个点分版本号。
 *
 * 返回 <0 / 0 / >0，语义同 strcmp。按段做数值比较而不是字符串比较——
 * "0.2.10" 字符串上小于 "0.2.9"，数值上大于。段数不同时短的补 0，
 * 所以 "0.2" 与 "0.2.0" 相等。
 */
gint qiwo_update_compare_versions(const gchar* a, const gchar* b);

/**
 * 拉取清单并与当前版本比较。
 *
 * @param info 有更新时填充，调用方负责 qiwo_update_info_clear()
 * @return TRUE 表示有更新可用；FALSE 表示已是最新或检查失败（看 error）
 */
gboolean qiwo_update_check(QiwoUpdateInfo* info, GError** error);

/**
 * 下载、校验摘要、以 pkexec 提权安装。
 *
 * Linux 上的「应用内更新」到此为止：安装到 /usr 需要 root，不可能静默完成。
 * pkexec 会弹出图形化的授权框，用户可以拒绝。
 *
 * 摘要不符时直接失败且不执行任何东西——这一步之后要跑的是提权脚本。
 */
gboolean qiwo_update_download_and_install(const QiwoUpdateInfo* info,
                                          GError** error);

void qiwo_update_info_clear(QiwoUpdateInfo* info);
void qiwo_update_info_free(QiwoUpdateInfo* info);

/**
 * 在工作线程里做检查，结果回到调用方的主上下文。
 *
 * 必须异步：检查要跑 curl，最长等 15 秒，在输入法的主循环里同步做会把键盘
 * 输入一起冻住。
 */
void qiwo_update_check_async(GAsyncReadyCallback callback, gpointer user_data);

/**
 * @return 有更新时返回 QiwoUpdateInfo*（调用方 qiwo_update_info_free）；
 *         已是最新返回 NULL 且不设 error；检查失败返回 NULL 并设 error。
 */
QiwoUpdateInfo* qiwo_update_check_finish(GAsyncResult* result, GError** error);

G_END_DECLS

#endif  /* QIWO_UPDATE_H_ */

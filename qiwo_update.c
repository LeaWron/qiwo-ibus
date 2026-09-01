#include "qiwo_update.h"

#include "rime_config.h"

#include <glib/gstdio.h>
#include <string.h>

/* 分发仓公开可读，匿名 curl 即可，不需要 token。 */
#define QIWO_UPDATE_MANIFEST_URL \
  "https://raw.githubusercontent.com/LeaWron/qiwo-releases/main/appcast/linux.ini"

#define QIWO_UPDATE_GROUP "qiwo-linux"

/* 网络不通时不能让输入法卡住——检查更新是后台行为，用户没在等它。 */
#define QIWO_UPDATE_TIMEOUT_SECONDS "15"

const gchar* qiwo_update_current_version(void) {
  return QIWO_IBUS_VERSION;
}

gint qiwo_update_compare_versions(const gchar* a, const gchar* b) {
  if (!a || !b) {
    return a ? 1 : (b ? -1 : 0);
  }

  g_auto(GStrv) pa = g_strsplit(a, ".", -1);
  g_auto(GStrv) pb = g_strsplit(b, ".", -1);
  const guint na = g_strv_length(pa);
  const guint nb = g_strv_length(pb);
  const guint n = MAX(na, nb);

  for (guint i = 0; i < n; ++i) {
    /* 段数不同时短的补 0，于是 "0.2" == "0.2.0" */
    const gint64 va = (i < na) ? g_ascii_strtoll(pa[i], NULL, 10) : 0;
    const gint64 vb = (i < nb) ? g_ascii_strtoll(pb[i], NULL, 10) : 0;
    if (va != vb) {
      return (va < vb) ? -1 : 1;
    }
  }
  return 0;
}

/* 用 curl 取一个 URL 的内容。这样不必为了 HTTP 引入 libsoup/libcurl —— 引擎
   本身一行网络代码都没有，同步走的是独立进程 qiwo-rime-sync。 */
static gchar* fetch_url(const gchar* url, GError** error) {
  const gchar* argv[] = {"curl", "-fsSL",
                         "--max-time", QIWO_UPDATE_TIMEOUT_SECONDS,
                         url, NULL};
  g_autofree gchar* out = NULL;
  gint status = 0;

  if (!g_spawn_sync(NULL, (gchar**)argv, NULL,
                    G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                    NULL, NULL, &out, NULL, &status, error)) {
    return NULL;
  }
  if (!g_spawn_check_wait_status(status, error)) {
    return NULL;
  }
  return g_steal_pointer(&out);
}

gboolean qiwo_update_check(QiwoUpdateInfo* info, GError** error) {
  g_return_val_if_fail(info != NULL, FALSE);

  g_autofree gchar* body = fetch_url(QIWO_UPDATE_MANIFEST_URL, error);
  if (!body) {
    return FALSE;
  }

  g_autoptr(GKeyFile) kf = g_key_file_new();
  if (!g_key_file_load_from_data(kf, body, (gsize)-1, G_KEY_FILE_NONE, error)) {
    return FALSE;
  }

  g_autofree gchar* version =
      g_key_file_get_string(kf, QIWO_UPDATE_GROUP, "version", error);
  if (!version) {
    return FALSE;
  }

  if (qiwo_update_compare_versions(qiwo_update_current_version(), version) >= 0) {
    return FALSE; /* 已是最新 */
  }

  info->version = g_steal_pointer(&version);
  info->url = g_key_file_get_string(kf, QIWO_UPDATE_GROUP, "url", NULL);
  info->sha256 = g_key_file_get_string(kf, QIWO_UPDATE_GROUP, "sha256", NULL);
  info->notes_url = g_key_file_get_string(kf, QIWO_UPDATE_GROUP, "notes", NULL);

  /* url 与 sha256 缺一不可：没有摘要就无法校验，而下一步要提权执行里面的
     install.sh。宁可当作检查失败，也不提示一个装不了的更新。 */
  if (!info->url || !info->sha256) {
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                "更新清单缺少 url 或 sha256");
    qiwo_update_info_clear(info);
    return FALSE;
  }
  return TRUE;
}

static gboolean verify_sha256(const gchar* path, const gchar* expected,
                              GError** error) {
  g_autofree gchar* contents = NULL;
  gsize length = 0;
  if (!g_file_get_contents(path, &contents, &length, error)) {
    return FALSE;
  }

  g_autofree gchar* actual =
      g_compute_checksum_for_data(G_CHECKSUM_SHA256,
                                  (const guchar*)contents, length);
  if (!actual || g_ascii_strcasecmp(actual, expected) != 0) {
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                "下载内容的 SHA-256 与清单不符（期望 %s，实际 %s）",
                expected, actual ? actual : "(null)");
    return FALSE;
  }
  return TRUE;
}

static gboolean run_sync(const gchar* const* argv, GError** error) {
  gint status = 0;
  if (!g_spawn_sync(NULL, (gchar**)argv, NULL, G_SPAWN_SEARCH_PATH,
                    NULL, NULL, NULL, NULL, &status, error)) {
    return FALSE;
  }
  return g_spawn_check_wait_status(status, error);
}

gboolean qiwo_update_download_and_install(const QiwoUpdateInfo* info,
                                          GError** error) {
  g_return_val_if_fail(info && info->url && info->sha256, FALSE);

  g_autofree gchar* dir = g_dir_make_tmp("qiwo-update-XXXXXX", error);
  if (!dir) {
    return FALSE;
  }

  gboolean ok = FALSE;
  g_autofree gchar* tarball = g_build_filename(dir, "qiwo-ibus.tar.gz", NULL);

  {
    const gchar* argv[] = {"curl", "-fsSL",
                           "--max-time", "300",
                           "-o", tarball, info->url, NULL};
    if (!run_sync(argv, error)) {
      goto out;
    }
  }

  /* 校验必须在解包之前：解包也会往磁盘写东西，而这份内容还没被验证过。 */
  if (!verify_sha256(tarball, info->sha256, error)) {
    goto out;
  }

  {
    const gchar* argv[] = {"tar", "-xzf", tarball, "-C", dir, NULL};
    if (!run_sync(argv, error)) {
      goto out;
    }
  }

  /* 包内是 qiwo-ibus-<版本>/install.sh */
  {
    g_autofree gchar* subdir =
        g_strdup_printf("qiwo-ibus-%s", info->version ? info->version : "");
    g_autofree gchar* installer = g_build_filename(dir, subdir, "install.sh", NULL);
    if (!g_file_test(installer, G_FILE_TEST_IS_REGULAR)) {
      g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_NOENT,
                  "更新包里没有 %s", installer);
      goto out;
    }

    /* 装到 /usr 需要 root。pkexec 会弹出图形授权框，用户可以拒绝——
       Linux 上的「应用内更新」到此为止，不可能静默完成。 */
    const gchar* argv[] = {"pkexec", "bash", installer, NULL};
    if (!run_sync(argv, error)) {
      goto out;
    }
  }

  ok = TRUE;

out:
  /* 无论成败都清掉临时目录：里面有刚下载的、可能未通过校验的内容。 */
  {
    const gchar* rm[] = {"rm", "-rf", dir, NULL};
    g_autoptr(GError) ignored = NULL;
    run_sync(rm, &ignored);
  }
  return ok;
}

void qiwo_update_info_clear(QiwoUpdateInfo* info) {
  if (!info) {
    return;
  }
  g_clear_pointer(&info->version, g_free);
  g_clear_pointer(&info->url, g_free);
  g_clear_pointer(&info->sha256, g_free);
  g_clear_pointer(&info->notes_url, g_free);
}

void qiwo_update_info_free(QiwoUpdateInfo* info) {
  if (!info) {
    return;
  }
  qiwo_update_info_clear(info);
  g_free(info);
}

static void qiwo_update_check_thread(GTask* task,
                                     gpointer source_object,
                                     gpointer task_data,
                                     GCancellable* cancellable) {
  (void)source_object;
  (void)task_data;
  (void)cancellable;

  QiwoUpdateInfo* info = g_new0(QiwoUpdateInfo, 1);
  GError* error = NULL;

  if (qiwo_update_check(info, &error)) {
    g_task_return_pointer(task, info, (GDestroyNotify)qiwo_update_info_free);
    return;
  }

  g_free(info);
  if (error) {
    g_task_return_error(task, error);
  } else {
    /* 已是最新：不是错误，返回 NULL */
    g_task_return_pointer(task, NULL, NULL);
  }
}

void qiwo_update_check_async(GAsyncReadyCallback callback, gpointer user_data) {
  GTask* task = g_task_new(NULL, NULL, callback, user_data);
  g_task_set_source_tag(task, qiwo_update_check_async);
  g_task_run_in_thread(task, qiwo_update_check_thread);
  g_object_unref(task);
}

QiwoUpdateInfo* qiwo_update_check_finish(GAsyncResult* result, GError** error) {
  g_return_val_if_fail(g_task_is_valid(result, NULL), NULL);
  return g_task_propagate_pointer(G_TASK(result), error);
}

#include "qiwo_native_sync.h"
#include "qiwo_sync_command.h"
#include "rime_engine.h"
#include "qiwo_webdav_config.h"
#include "qiwo-sync-core/native/rime_sync.h"
#include <gio/gio.h>
#include <rime_api.h>
#include <signal.h>
#include <unistd.h>
#include <string.h>
#include <sys/wait.h>
extern RimeApi *rime_api;
extern void qiwo_ensure_installation_yaml(const char*, const char*);
extern void ibus_rime_load_settings(void);

typedef enum { CHECK_MERGE, WAIT_EXPORT, EXPORTING, NETWORK, WAIT_MERGE, MERGING, WAIT_DEPLOY, DEPLOYING, FINISHING } Stage;
typedef struct {
  gchar *id, *token;
  Stage stage;
  gboolean file_ok, notify_deploy, reload_settings;
  gint pending;
  gchar *tool;
  const gchar *final_phase;
  GThread *thread;
  GSubprocess *process;
  QiwoEffectiveWebDavSettings settings;
} Job;
static Job *job;
static gchar *root_dir;
static guint timer_id;
static gint dictionary_busy;
static gint stopping;
static gint native_success;
static gint worker_done = 1;
static gint worker_result;

static gint control(const gchar *command, const gchar *option, const gchar *value, gchar **output) {
  gchar *argv[] = {job->tool, (gchar*)command, "--rime-user-dir", root_dir,
                   (gchar*)option, (gchar*)value, NULL};
  if (!option) argv[4] = NULL;
  gint status = -1; gchar *text = NULL;
  if (!g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &text, NULL, &status, NULL)) return -1;
  if (output) { *output = text; if (text) g_strstrip(text); } else g_free(text);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
static void phase(const gchar *value) {
  gchar *argv[] = {job->tool, "native-task", "--rime-user-dir", root_dir, "--id", job->id, "--phase", (gchar*)value, NULL};
  g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL);
}
static gboolean cancelled(void) {
  if (g_atomic_int_get(&stopping)) return TRUE;
  if (!job) return FALSE;
  g_autofree gchar *path = g_build_filename(root_dir, ".qiwo-sync", "native-cancel", job->id, NULL);
  return g_file_test(path, G_FILE_TEST_EXISTS);
}
static void acknowledge(gboolean ok) {
  if (!job->token) return;
  gchar *argv[] = {job->tool, "apply-state", "--rime-user-dir", root_dir, "--complete", job->token,
    "--outcome", ok ? "succeeded" : cancelled() ? "cancelled" : "failed", NULL};
  gint status = -1;
  if (!g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, NULL, NULL, &status, NULL) || status != 0) job->file_ok = FALSE;
  g_clear_pointer(&job->token, g_free);
}
static void free_job(void) {
  g_clear_object(&job->process);
  qiwo_effective_webdav_settings_clear(&job->settings);
  g_free(job->tool);
  g_free(job->id);
  g_free(job->token);
  g_clear_pointer(&job, g_free);
}
static gpointer worker(gpointer unused) {
  (void)unused;
  gboolean ok = FALSE;
  switch (job->stage) {
    case CHECK_MERGE:
      job->pending = control("sync-state", "--pending", "merge", NULL);
      break;
    case EXPORTING:
      phase("exporting");
      ok = qiwo_rime_export_own_snapshots(rime_api) != 0;
      if (ok && !cancelled()) phase("network");
      break;
    case NETWORK:
      ok = g_subprocess_wait_check(job->process, NULL, NULL);
      job->notify_deploy = control("sync-state", "--notify-deploy", NULL, NULL) == 0;
      job->pending = control("sync-state", "--pending", "merge", NULL);
      if (!cancelled() && job->pending == 0) phase("waiting-merge");
      break;
    case MERGING:
    case DEPLOYING: {
      gboolean deploy = job->stage == DEPLOYING;
      if (control("apply-state", "--kind", deploy ? "deploy" : "merge", &job->token) != 0)
        break;
      phase(deploy ? "deploying" : "merging");
      if (!cancelled() && (deploy ? rime_api->start_maintenance(TRUE)
                                 : qiwo_rime_start_snapshot_merge(rime_api))) {
        rime_api->join_maintenance_thread();
        ok = g_atomic_int_get(&native_success) == 1;
        if (ok && deploy) ok = rime_api->deploy_config_file("ibus_rime.yaml", "config_version");
      }
      job->reload_settings = deploy && ok;
      acknowledge(ok);
      break;
    }
    case FINISHING:
      phase(job->final_phase);
      break;
    default:
      g_assert_not_reached();
  }
  g_atomic_int_set(&worker_result, ok);
  g_atomic_int_set(&worker_done, 1);
  return NULL;
}
static void start_worker(void) {
  g_atomic_int_set(&worker_done, 0);
  job->thread = g_thread_new("qiwo-native-sync", worker, NULL);
}
static void finish(gboolean ok) {
  job->final_phase = cancelled() ? "cancelled" : ok ? "succeeded" : "failed";
  job->stage = FINISHING;
  start_worker();
}
static void completed(void) {
  gboolean ok = g_atomic_int_get(&worker_result);
  g_atomic_int_set(&dictionary_busy, FALSE);
  if (job->stage == CHECK_MERGE) {
    if (job->pending == 0) job->stage = WAIT_MERGE;
    else finish(job->pending == 10);
    return;
  }
  if (job->stage == FINISHING) {
    free_job();
    return;
  }
  if (job->stage == MERGING || job->stage == DEPLOYING) {
    if (job->reload_settings) ibus_rime_load_settings();
    finish(ok && job->file_ok);
    return;
  }
  if (job->stage == EXPORTING) {
    if (!ok || cancelled()) { finish(FALSE);return; }
    g_auto(GStrv) argv = qiwo_sync_command_build_argv(job->tool, root_dir, &job->settings, FALSE);
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    g_subprocess_launcher_setenv(launcher, "QIWO_NATIVE_TASK_ID", job->id, TRUE);
    if (job->settings.password && job->settings.password[0]) g_subprocess_launcher_setenv(launcher, "QIWO_WEBDAV_PASSWORD", job->settings.password, TRUE);
    job->stage = NETWORK;
    job->process = g_subprocess_launcher_spawnv(launcher, (const gchar* const*)argv, NULL);
    g_object_unref(launcher);
    if (!job->process) { finish(FALSE);return; }
    start_worker();return;
  }
  job->file_ok = ok;
  if (job->notify_deploy)
    ibus_rime_show_message("齐我输入法", "配置或词典已更新，请在齐我助手中查看变更并手动部署。");
  if (cancelled()) { finish(FALSE);return; }
  gint pending = job->pending;
  if (pending == 10) { finish(ok);return; }
  if (pending != 0) { finish(FALSE);return; }
  job->stage = WAIT_MERGE;
}
static gboolean tick(gpointer unused) {
  (void)unused;if (!job) return G_SOURCE_REMOVE;
  if (cancelled() && job->stage == NETWORK && job->process) g_subprocess_send_signal(job->process, SIGTERM);
  if (job->thread && g_atomic_int_get(&worker_done)) {
    g_thread_join(job->thread);
    job->thread = NULL;
    completed();
    if (!job) {
      timer_id = 0;
      return G_SOURCE_REMOVE;
    }
  }
  if (job->stage != WAIT_EXPORT && job->stage != WAIT_MERGE && job->stage != WAIT_DEPLOY) return G_SOURCE_CONTINUE;
  if (cancelled()) { finish(FALSE);return G_SOURCE_CONTINUE; }
  if (rime_api->is_maintenance_mode() || !ibus_rime_input_idle()) return G_SOURCE_CONTINUE;
  g_atomic_int_set(&dictionary_busy, TRUE);g_atomic_int_set(&native_success, 0);
  rime_api->cleanup_all_sessions();
  job->stage = job->stage == WAIT_EXPORT ? EXPORTING :
               job->stage == WAIT_DEPLOY ? DEPLOYING : MERGING;
  start_worker();
  return G_SOURCE_CONTINUE;
}
void qiwo_native_sync_init(const gchar *root) {
  g_atomic_int_set(&stopping, FALSE);
  g_free(root_dir);
  root_dir = g_strdup(root);
}
gboolean qiwo_native_sync_busy(void) { return job != NULL; }
gboolean qiwo_native_dictionary_busy(void) { return g_atomic_int_get(&dictionary_busy); }
gboolean qiwo_native_sync_notification(const gchar *value) {
  if (!g_atomic_int_get(&dictionary_busy)) return FALSE;
  if (!strcmp(value, "success")) g_atomic_int_set(&native_success, 1);
  if (!strcmp(value, "failure")) g_atomic_int_set(&native_success, -1);
  return TRUE;
}
gboolean qiwo_native_sync_start(const gchar *action, gchar **message) {
  if (job) { if (message) *message = g_strdup("另一项原生任务正在进行，请稍后重试");return FALSE; }
  if (strcmp(action, "sync") && strcmp(action, "merge") && strcmp(action, "deploy")) return FALSE;
  g_autofree gchar *tool = qiwo_sync_command_find_tool();
  const gchar *user_id = rime_api && rime_api->get_user_id ? rime_api->get_user_id() : NULL;
  if (!tool || !user_id || !*user_id) {
    if (message) *message = g_strdup(tool ? "Rime user ID unavailable" : "Sync tool unavailable");
    return FALSE;
  }
  Job *next = g_new0(Job, 1);
  qiwo_effective_webdav_settings_init(&next->settings);
  if (!strcmp(action, "sync")) {
    g_autoptr(GError) error = NULL;
    gboolean loaded = qiwo_webdav_config_load_effective(&next->settings, &error);
    if (!next->settings.device_id || !*next->settings.device_id) {
      g_free(next->settings.device_id);
      next->settings.device_id = g_strdup(user_id);
    }
    if (!loaded || !qiwo_webdav_effective_settings_validate(&next->settings, &error)) {
      if (message) *message = g_strdup(error ? error->message : "Invalid WebDAV settings");
      qiwo_effective_webdav_settings_clear(&next->settings);
      g_free(next);
      return FALSE;
    }
    qiwo_ensure_installation_yaml(root_dir, next->settings.device_id);
  }
  g_autofree gchar *pid = g_strdup_printf("%u", (guint)getpid());
  const gchar *initial = !strcmp(action, "deploy") ? "waiting-deploy" : !strcmp(action, "merge") ? "waiting-merge" : "waiting-export";
  gchar *argv[] = {tool, "native-task", "--rime-user-dir", root_dir, "--owner-pid", pid, "--phase", (gchar*)initial, NULL};
  gchar *id = NULL;gint status = -1;
  if (!g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &id, NULL, &status, NULL) || status != 0) {
    g_free(id);qiwo_effective_webdav_settings_clear(&next->settings);g_free(next);return FALSE;
  }
  g_strstrip(id);next->id = id;next->file_ok = TRUE;
  next->stage = !strcmp(action, "deploy") ? WAIT_DEPLOY : !strcmp(action, "merge") ? WAIT_MERGE : WAIT_EXPORT;
  next->tool = g_steal_pointer(&tool);
  job = next;
  if (next->stage == WAIT_MERGE) {
    job->stage = CHECK_MERGE;
    start_worker();
  }
  timer_id = g_timeout_add(200, tick, NULL);
  if (message) *message = g_strdup("任务已排队，等待输入空闲；可在齐我助手查看进度或取消");
  return TRUE;
}
void qiwo_native_sync_shutdown(void) {
  g_atomic_int_set(&stopping, TRUE);
  if (timer_id) {
    g_source_remove(timer_id);
    timer_id = 0;
  }
  if (job) {
    if (job->stage == NETWORK && job->process)
      g_subprocess_send_signal(job->process, SIGTERM);
    if (job->thread) g_thread_join(job->thread);
    if (job->stage != FINISHING) phase("cancelled");
    free_job();
  }
  g_atomic_int_set(&dictionary_busy, FALSE);
  g_clear_pointer(&root_dir, g_free);
}

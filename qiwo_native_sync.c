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

typedef enum { WAIT_EXPORT, EXPORTING, NETWORK, WAIT_MERGE, MERGING, WAIT_DEPLOY, DEPLOYING } Stage;
typedef struct {
  gchar *id, *action, *token;
  Stage stage;
  gboolean file_ok;
  GSubprocess *process;
  QiwoEffectiveWebDavSettings settings;
} Job;
static Job *job;
static gchar *root_dir;
static guint timer_id;
static gint dictionary_busy;
static gint native_success;
static gint worker_done = 1;
static gint worker_result;

static gint control(const gchar *command, const gchar *option, const gchar *value, gchar **output) {
  g_autofree gchar *tool = qiwo_sync_command_find_tool();
  if (!tool) return -1;
  gchar *argv[] = {tool, (gchar*)command, "--rime-user-dir", root_dir,
                   (gchar*)option, (gchar*)value, NULL};
  if (!option) argv[4] = NULL;
  gint status = -1; gchar *text = NULL;
  if (!g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &text, NULL, &status, NULL)) return -1;
  if (output) { *output = text; if (text) g_strstrip(text); } else g_free(text);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
static void phase(const gchar *value) {
  g_autofree gchar *tool = qiwo_sync_command_find_tool(); if (!tool || !job) return;
  gchar *argv[] = {tool, "native-task", "--rime-user-dir", root_dir, "--id", job->id, "--phase", (gchar*)value, NULL};
  g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL);
}
static gboolean cancelled(void) {
  if (!job) return FALSE;
  g_autofree gchar *path = g_build_filename(root_dir, ".qiwo-sync", "native-cancel", job->id, NULL);
  return g_file_test(path, G_FILE_TEST_EXISTS);
}
static void acknowledge(gboolean ok) {
  if (!job->token) return;
  g_autofree gchar *tool = qiwo_sync_command_find_tool(); if (!tool) return;
  gchar *argv[] = {tool, "apply-state", "--rime-user-dir", root_dir, "--complete", job->token,
    "--outcome", ok ? "succeeded" : cancelled() ? "cancelled" : "failed", NULL};
  gint status = -1;
  if (!g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, NULL, NULL, &status, NULL) || status != 0) job->file_ok = FALSE;
  g_clear_pointer(&job->token, g_free);
}
static void finish(gboolean ok) {
  phase(cancelled() ? "cancelled" : ok ? "succeeded" : "failed");
  if (timer_id) { g_source_remove(timer_id);timer_id = 0; }
  if (job->process) g_object_unref(job->process);
  qiwo_effective_webdav_settings_clear(&job->settings);
  g_free(job->id);g_free(job->action);g_free(job->token);g_free(job);job = NULL;
}
static void worker(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
  (void)source;(void)cancel;Job *current = data;gboolean ok = FALSE;
  if (current->stage == EXPORTING) ok = qiwo_rime_export_own_snapshots(rime_api) != 0;
  else if (current->stage == NETWORK) {
    gchar *out = NULL, *err = NULL;
    ok = g_subprocess_communicate_utf8(current->process, NULL, NULL, &out, &err, NULL) && g_subprocess_get_successful(current->process);
    g_free(out);g_free(err);
  } else {
    rime_api->join_maintenance_thread();
    ok = g_atomic_int_get(&native_success) == 1;
    if (ok && current->stage == DEPLOYING) ok = rime_api->deploy_config_file("ibus_rime.yaml", "config_version");
  }
  g_atomic_int_set(&worker_result, ok);
  g_atomic_int_set(&worker_done, 1);
  g_task_return_boolean(task, ok);
}
static void start_worker(void);
static void completed(GObject *source, GAsyncResult *result, gpointer data) {
  (void)source;(void)data;
  gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);
  g_atomic_int_set(&dictionary_busy, FALSE);
  if (job->stage == MERGING || job->stage == DEPLOYING) {
    acknowledge(ok);
    if (job->stage == DEPLOYING && ok) ibus_rime_load_settings();
    finish(ok && job->file_ok);return;
  }
  if (job->stage == EXPORTING) {
    if (!ok || cancelled()) { finish(FALSE);return; }
    g_autofree gchar *tool = qiwo_sync_command_find_tool();
    g_auto(GStrv) argv = qiwo_sync_command_build_argv(tool, root_dir, &job->settings, FALSE);
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_setenv(launcher, "QIWO_NATIVE_TASK_ID", job->id, TRUE);
    if (job->settings.password && job->settings.password[0]) g_subprocess_launcher_setenv(launcher, "QIWO_WEBDAV_PASSWORD", job->settings.password, TRUE);
    phase("network");job->stage = NETWORK;
    job->process = g_subprocess_launcher_spawnv(launcher, (const gchar* const*)argv, NULL);
    g_object_unref(launcher);
    if (!job->process) { finish(FALSE);return; }
    start_worker();return;
  }
  job->file_ok = ok;
  if (control("sync-state", "--notify-deploy", NULL, NULL) == 0)
    ibus_rime_show_message("齐我输入法", "配置或词典已更新，请在齐我助手中查看变更并手动部署。");
  if (cancelled()) { finish(FALSE);return; }
  gint pending = control("sync-state", "--pending", "merge", NULL);
  if (pending == 10) { finish(ok);return; }
  if (pending != 0) { finish(FALSE);return; }
  job->stage = WAIT_MERGE;phase("waiting-merge");
}
static void start_worker(void) {
  g_atomic_int_set(&worker_done, 0);
  GTask *task = g_task_new(NULL, NULL, completed, NULL);
  g_task_set_task_data(task, job, NULL);g_task_run_in_thread(task, worker);g_object_unref(task);
}
static gboolean tick(gpointer unused) {
  (void)unused;if (!job) return G_SOURCE_REMOVE;
  if (cancelled() && job->stage == NETWORK && job->process) g_subprocess_send_signal(job->process, SIGTERM);
  if (job->stage != WAIT_EXPORT && job->stage != WAIT_MERGE && job->stage != WAIT_DEPLOY) return G_SOURCE_CONTINUE;
  if (cancelled()) { finish(FALSE);return G_SOURCE_REMOVE; }
  if (rime_api->is_maintenance_mode() || !ibus_rime_input_idle()) return G_SOURCE_CONTINUE;
  g_atomic_int_set(&dictionary_busy, TRUE);g_atomic_int_set(&native_success, 0);
  if (job->stage == WAIT_EXPORT) {
    rime_api->cleanup_all_sessions();job->stage = EXPORTING;phase("exporting");start_worker();
  } else {
    const gboolean deploy = job->stage == WAIT_DEPLOY;
    if (control("apply-state", "--kind", deploy ? "deploy" : "merge", &job->token) != 0) {
      g_atomic_int_set(&dictionary_busy, FALSE);finish(FALSE);return G_SOURCE_REMOVE;
    }
    job->stage = deploy ? DEPLOYING : MERGING;phase(deploy ? "deploying" : "merging");
    rime_api->cleanup_all_sessions();
    const gboolean started = deploy ? rime_api->start_maintenance(TRUE) : qiwo_rime_start_snapshot_merge(rime_api);
    if (!started) { acknowledge(FALSE);g_atomic_int_set(&dictionary_busy, FALSE);finish(FALSE);return G_SOURCE_REMOVE; }
    start_worker();
  }
  return G_SOURCE_CONTINUE;
}
void qiwo_native_sync_init(const gchar *root) { g_free(root_dir);root_dir = g_strdup(root); }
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
  Job *next = g_new0(Job, 1);qiwo_effective_webdav_settings_init(&next->settings);
  if (!strcmp(action, "sync") && !qiwo_webdav_config_load_effective(&next->settings, NULL)) { g_free(next);return FALSE; }
  if (!next->settings.device_id || !next->settings.device_id[0]) {
    g_free(next->settings.device_id);next->settings.device_id = g_strdup(rime_api->get_user_id());
  }
  if (!strcmp(action, "sync")) qiwo_ensure_installation_yaml(root_dir, next->settings.device_id);
  g_autofree gchar *tool = qiwo_sync_command_find_tool();
  g_autofree gchar *pid = g_strdup_printf("%u", (guint)getpid());
  const gchar *initial = !strcmp(action, "deploy") ? "waiting-deploy" : !strcmp(action, "merge") ? "waiting-merge" : "waiting-export";
  gchar *argv[] = {tool, "native-task", "--rime-user-dir", root_dir, "--owner-pid", pid, "--phase", (gchar*)initial, NULL};
  gchar *id = NULL;gint status = -1;
  if (!tool || !g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &id, NULL, &status, NULL) || status != 0) {
    g_free(id);qiwo_effective_webdav_settings_clear(&next->settings);g_free(next);return FALSE;
  }
  g_strstrip(id);next->id = id;next->action = g_strdup(action);next->file_ok = TRUE;
  next->stage = !strcmp(action, "deploy") ? WAIT_DEPLOY : !strcmp(action, "merge") ? WAIT_MERGE : WAIT_EXPORT;
  job = next;
  if (next->stage == WAIT_MERGE && control("sync-state", "--pending", "merge", NULL) == 10) { finish(TRUE);return TRUE; }
  timer_id = g_timeout_add(200, tick, NULL);
  if (message) *message = g_strdup("任务已排队，等待输入空闲；可在齐我助手查看进度或取消");
  return TRUE;
}
void qiwo_native_sync_shutdown(void) {
  if (!job) return;
  if (job->process && job->stage == NETWORK) { g_subprocess_send_signal(job->process, SIGTERM);g_subprocess_wait(job->process, NULL, NULL); }
  while (!g_atomic_int_get(&worker_done)) g_usleep(10000);
  if (job->stage == MERGING || job->stage == DEPLOYING) acknowledge(g_atomic_int_get(&worker_result) == 1);
  phase("cancelled");
}

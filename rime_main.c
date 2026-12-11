#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
// ibus-rime program entry

#include "rime_config.h"
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <glib.h>
#include <glib-unix.h>
#include <gio/gio.h>
#include <glib-object.h>
#include <glib/gstdio.h>
#include <ibus.h>
#include <libnotify/notify.h>
#include <rime_api.h>
#include "rime_engine.h"
#include "rime_settings.h"
#include "qiwo_sync_command.h"
#include "qiwo_sync_ipc.h"
#include "qiwo_native_sync.h"
#include "qiwo-sync-core/native/rime_sync.h"
#include "qiwo_webdav_config.h"

// TODO:
#define _(x) (x)

#define DISTRIBUTION_NAME _("齐我输入法")
#define DISTRIBUTION_CODE_NAME "qiwo"
#define DISTRIBUTION_VERSION QIWO_IBUS_VERSION
#define IBUS_COMPONENT_NAME "im.rime.Qiwo"

RimeApi *rime_api = NULL;
static gint sync_ipc_fd = -1;
static gboolean native_task_busy = FALSE;
static guint sync_ipc_watch_id = 0;

static gchar *get_ibus_rime_user_data_dir(void) {
  return g_build_filename(g_get_user_config_dir(), "ibus", "rime", NULL);
}

/* 去掉 static：更新检查的结果也要走同一条通知路径，没必要再造一个。
   声明在 rime_engine.h。 */
void ibus_rime_show_message(const char* summary, const char* details) {
  NotifyNotification* notice = notify_notification_new(summary, details, NULL);
  notify_notification_show(notice, NULL);
  g_object_unref(notice);
}

static void notification_handler(void* context_object,
                                 RimeSessionId session_id,
                                 const char* message_type,
                                 const char* message_value) {
  if (!strcmp(message_type, "deploy")) {
    if (qiwo_native_sync_notification(message_value)) return;
    if (!strcmp(message_value, "start")) {
      ibus_rime_show_message(_("Rime is under maintenance ..."), NULL);
    }
    else if (!strcmp(message_value, "success")) {
      ibus_rime_show_message(_("Rime is ready."), NULL);
      ibus_rime_load_settings();
    }
    else if (!strcmp(message_value, "failure")) {
      ibus_rime_show_message(_("Rime has encountered an error."),
                   _("See /tmp/rime.ibus.ERROR for details."));
    }
    return;
  }
}

static void fill_traits(RimeTraits *traits) {
  traits->shared_data_dir = IBUS_RIME_SHARED_DATA_DIR;
  traits->distribution_name = DISTRIBUTION_NAME;
  traits->distribution_code_name = DISTRIBUTION_CODE_NAME;
  traits->distribution_version = DISTRIBUTION_VERSION;
  traits->app_name = "rime.qiwo";
}

void ibus_rime_start(gboolean full_check) {
  if (native_task_busy || qiwo_native_sync_busy()) return;
  g_autofree gchar *user_data_dir = get_ibus_rime_user_data_dir();
  /* Qiwo's schema list, switcher hotkey and auto_commit_spacing switch used to
     be spliced into the user's default.custom.yaml here. That destroyed
     hand-edited configs: a file starting with `patch: # comment` did not match
     the anchor, so a second top-level `patch:` key was appended and yaml-cpp
     kept only the last one, discarding the user's schema_list. The settings now
     ship in the bundled data (qiwo-rime-data), which is Rime's own layering:
     the distributed layer supplies defaults, the user overrides them in their
     own *.custom.yaml, and we never write to files we do not own.

     A freshly created user directory still forces a full deployment, which is
     what the removed "did we just create the config" flag used to signal. */
  const gboolean first_run = !g_file_test(user_data_dir, G_FILE_TEST_IS_DIR);
  if (first_run) {
    g_mkdir_with_parents(user_data_dir, 0700);
  }

  RIME_STRUCT(RimeTraits, ibus_rime_traits);
  fill_traits(&ibus_rime_traits);
  ibus_rime_traits.user_data_dir = user_data_dir;

  rime_api->initialize(&ibus_rime_traits);
  if ((full_check || !qiwo_rime_has_pending_deployment(rime_api, user_data_dir)) &&
      rime_api->start_maintenance((Bool)(full_check || first_run))) {
    // update frontend config
    if (!qiwo_rime_has_pending_deployment(rime_api, user_data_dir))
      rime_api->deploy_config_file("ibus_rime.yaml", "config_version");
  }
}

void ibus_rime_stop() {
  if (rime_api) {
    rime_api->finalize();
  }
}

static void ibus_disconnect_cb(IBusBus *bus, gpointer user_data) {
  g_debug("bus disconnected");
  ibus_quit();
}

static gboolean auto_sync_callback(gpointer user_data);
static void start_sync_ipc_server(void);
static void stop_sync_ipc_server(void);

static void rime_with_ibus() {
  ibus_init();
  IBusBus *bus = ibus_bus_new();
  g_object_ref_sink(bus);

  if (!ibus_bus_is_connected(bus)) {
    g_warning("not connected to ibus");
    exit(0);
  }

  g_signal_connect(bus, "disconnected", G_CALLBACK(ibus_disconnect_cb), NULL);

  IBusFactory *factory = ibus_factory_new(ibus_bus_get_connection(bus));
  g_object_ref_sink(factory);

  ibus_factory_add_engine(factory, "qiwo", IBUS_TYPE_RIME_ENGINE);
  if (!ibus_bus_request_name(bus, IBUS_COMPONENT_NAME, 0)) {
    g_error("error requesting bus name");
    exit(1);
  }

  if (!notify_init("qiwo")) {
    g_error("notify_init failed");
    exit(1);
  }
  rime_api->set_notification_handler(notification_handler, NULL);

  RIME_STRUCT(RimeTraits, ibus_rime_traits);
  fill_traits(&ibus_rime_traits);
  rime_api->setup(&ibus_rime_traits);

  gboolean full_check = FALSE;
  ibus_rime_start(full_check);
  ibus_rime_load_settings();

  // 安装自动同步词库定时器
  guint auto_sync_timer_id = g_timeout_add_seconds(5, auto_sync_callback, NULL);
  g_autofree gchar *native_root = get_ibus_rime_user_data_dir();
  qiwo_native_sync_init(native_root);
  start_sync_ipc_server();

  ibus_main();
  g_source_remove(auto_sync_timer_id);

  stop_sync_ipc_server();
  qiwo_native_sync_shutdown();


  ibus_rime_stop();
  notify_uninit();

  g_object_unref(factory);
  g_object_unref(bus);
}

static gboolean sigterm_cb(gpointer unused) {
  (void)unused;
  ibus_quit();
  return G_SOURCE_CONTINUE;
}

void qiwo_ensure_installation_yaml(const char* user_data_dir,
                                          const char* device_id) {
  g_autofree gchar *file_path = g_build_filename(user_data_dir, "installation.yaml", NULL);

  /* Whitelist, matching installation::safe_device_id in qiwo-sync-core and
     QiwoSync.safeDeviceId in qiwo-android. The id becomes a directory name
     under sync/, a WebDAV path segment, and the value of a double-quoted YAML
     scalar below — the old blacklist replaced only space/colon/slashes and let
     a quote through, which produced `installation_id: "my"device"` and stopped
     Rime deploying with nothing pointing at the cause. */
  char safe_id[256] = {0};
  char* dst = safe_id;
  for (const char* src = device_id; *src; src++) {
    char c = g_ascii_tolower(*src);
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' ||
          c == '_' || c == '-')) {
      c = '-';
    }
    if (c == '-' && dst > safe_id && dst[-1] == '-') {
      continue; /* collapse runs of the replacement character */
    }
    if ((size_t)(dst - safe_id) >= sizeof(safe_id) - 1) {
      break;
    }
    *dst++ = c;
  }
  while (dst > safe_id && dst[-1] == '-') {
    *--dst = '\0'; /* trim trailing */
  }
  const char* trimmed = safe_id;
  while (*trimmed == '-') {
    trimmed++; /* trim leading */
  }
  if (*trimmed == '\0') {
    g_strlcpy(safe_id, "unknown", sizeof(safe_id));
  } else if (trimmed != safe_id) {
    memmove(safe_id, trimmed, strlen(trimmed) + 1);
  }

  // Ensure sync/ export dir exists
  g_autofree gchar *sync_dir = g_build_filename(user_data_dir, "sync", NULL);
  g_autofree gchar *device_dir = g_build_filename(sync_dir, safe_id, NULL);
  g_mkdir_with_parents(device_dir, 0700);
  g_autoptr(GString) escaped = g_string_new(NULL);
  for (const gchar *c = sync_dir; *c; ++c) {
    if (*c == '"' || *c == '\\') g_string_append_c(escaped, '\\');
    if ((guchar)*c < 0x20 || *c == 0x7f)
      g_string_append_printf(escaped, "\\x%02X", (guint)(guchar)*c);
    else
      g_string_append_c(escaped, *c);
  }
  const gchar *sync_dir_yaml = escaped->str;

  gchar* content = NULL;
  if (g_file_get_contents(file_path, &content, NULL, NULL)) {
    gchar** lines = g_strsplit(content, "\n", -1);
    GString* updated = g_string_new("");
    gboolean has_sync_dir = FALSE;
    gboolean has_install_id = FALSE;

    for (int i = 0; lines[i]; i++) {
      if (!lines[i][0] && !lines[i + 1]) break;
      if (g_str_has_prefix(lines[i], "sync_dir:")) {
        has_sync_dir = TRUE;
        g_string_append_printf(updated, "sync_dir: \"%s\"\n", sync_dir_yaml);
        continue;
      }
      if (g_str_has_prefix(lines[i], "installation_id:")) {
        has_install_id = TRUE;
        g_string_append_printf(updated, "installation_id: \"%s\"\n", safe_id);
      } else {
        g_string_append(updated, lines[i]);
        g_string_append_c(updated, '\n');
      }
    }

    if (!has_sync_dir) {
      g_string_append_printf(updated, "sync_dir: \"%s\"\n", sync_dir_yaml);
    }
    if (!has_install_id) {
      g_string_append_printf(updated, "installation_id: \"%s\"\n", safe_id);
    }

    g_file_set_contents(file_path, updated->str, -1, NULL);
    g_string_free(updated, TRUE);
    g_strfreev(lines);
    g_free(content);
  } else {
    gchar* yaml = g_strdup_printf(
        "distribution: \"Qiwo\"\n"
        "distribution_version: \"1.0\"\n"
        "installation_id: \"%s\"\n"
        "sync_dir: \"%s\"\n",
        safe_id, sync_dir_yaml);
    g_file_set_contents(file_path, yaml, -1, NULL);
    g_free(yaml);
  }
}

static gboolean auto_sync_callback(gpointer user_data) {
  (void)user_data;
  static guint configured_minutes;
  static gint64 deadline;
  static gboolean running;
  guint minutes = qiwo_webdav_config_get_effective_auto_sync_interval_minutes(NULL, NULL);
  gint64 now = g_get_monotonic_time();
  if (minutes != configured_minutes) { configured_minutes = minutes;deadline = now + (gint64)minutes * 60000000; }
  if (running && !qiwo_native_sync_busy()) { running = FALSE;deadline = now + (gint64)minutes * 60000000; }
  if (minutes && !running && now >= deadline && !native_task_busy && !qiwo_native_sync_busy()) {
    running = qiwo_native_sync_start("sync", NULL);
    deadline = now + (gint64)minutes * 60000000;
  }
  return G_SOURCE_CONTINUE;

}

static gboolean
write_all_to_fd(gint fd, const gchar *data, gsize length)
{
  gsize offset = 0;
  while (offset < length) {
#ifdef MSG_NOSIGNAL
    ssize_t written = send(fd, data + offset, length - offset, MSG_NOSIGNAL);
#else
    ssize_t written = write(fd, data + offset, length - offset);
#endif
    if (written < 0) {
      if (errno == EINTR) continue;
      return FALSE;
    }
    if (written == 0) {
      return FALSE;
    }
    offset += (gsize)written;
  }
  return TRUE;
}

/* 助手随输入法一起安装（发布流程从分发仓抽 deb 里的二进制塞进 tarball），
   用户不需要另外装。找不到时给出可操作的提示，而不是静默失败。 */
static char* get_qiwo_companion(void) {
  static const char* paths[] = {
#ifdef QIWO_SYNC_DIR
    QIWO_SYNC_DIR "/qiwo-companion",
#endif
    "/usr/libexec/qiwo/qiwo-companion",
    "/usr/local/libexec/qiwo/qiwo-companion",
    "/usr/bin/qiwo-companion",
    "/usr/local/bin/qiwo-companion",
    NULL
  };
  for (int i = 0; paths[i]; i++) {
    if (g_file_test(paths[i], G_FILE_TEST_IS_EXECUTABLE))
      return g_strdup(paths[i]);
  }
  return NULL;
}

/* arg 为 NULL 时不传参数；argv 里的 NULL 会被 g_spawn_async 当作结尾。 */
static void ibus_rime_launch_companion(const char* arg) {
  char* tool = get_qiwo_companion();
  if (!tool) {
    ibus_rime_show_message(_("Qiwo Companion unavailable"),
                 _("qiwo-companion was not found; reinstall the package."));
    return;
  }

  gchar* argv[] = { tool, (gchar*)arg, NULL };
  GError* error = NULL;
  if (!g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                     NULL, NULL, NULL, &error)) {
    g_warning("Qiwo Companion launch failed: %s",
              error ? error->message : "unknown");
    ibus_rime_show_message(_("Qiwo Companion failed"),
                 error ? error->message : _("Unable to launch the companion."));
    g_clear_error(&error);
  }
  g_free(tool);
}

void ibus_rime_open_companion(void) {
  ibus_rime_launch_companion(NULL);
}

/* 托盘的「检查更新」只关心输入法自己，不管助手——助手是随输入法安装包一起
   装的，没有独立更新渠道。带 --update-ime 拉起助手，它一进来就直接跑更新
   检查，发现新版就给「立即更新」按钮（下载 + pkexec 装 + 重启 ibus），
   用户全程不碰终端。win/mac 的同名菜单走的是 WinSparkle/Sparkle。 */
void ibus_rime_check_update(void) {
  ibus_rime_launch_companion("--update-ime");
}

static gboolean ibus_rime_run_webdav_sync(gchar **message) {
  if (native_task_busy) return FALSE;
  return qiwo_native_sync_start("sync", message);
}
void ibus_rime_request_deploy(void) {
  if (!native_task_busy) qiwo_native_sync_start("deploy", NULL);
}

static gboolean run_cleanup(const gchar *id, gchar **message) {
  QiwoEffectiveWebDavSettings settings;
  qiwo_effective_webdav_settings_init(&settings);
  QiwoSyncCommandResult result;
  qiwo_sync_command_result_init(&result);
  GError *error = NULL;
  g_autofree gchar *root = get_ibus_rime_user_data_dir();
  gboolean ok = qiwo_webdav_config_load_effective(&settings, &error) &&
      qiwo_sync_command_run_cleanup(root, &settings, id, &result, &error);
  *message = g_strdup(ok ? "Cleanup completed" : "Cleanup failed; scan again and inspect the backup");
  g_clear_error(&error);
  qiwo_sync_command_result_clear(&result);
  qiwo_effective_webdav_settings_clear(&settings);
  return ok;
}

void ibus_rime_sync_user_data(void) {
  gchar *message = NULL;
  ibus_rime_run_webdav_sync(&message);
  g_free(message);

}

typedef struct {
  gint fd;
  gchar request[128];
  gboolean cleanup, ok;
  gchar *message;
} IpcClient;

static GSList *active_clients;
static gboolean ipc_stopping;

static void read_request(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
  IpcClient *client = data;
  gsize used = 0;
  while (used < sizeof(client->request) - 1) {
    ssize_t n = read(client->fd, client->request + used, sizeof(client->request) - 1 - used);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    used += n;
    if (memchr(client->request, '\n', used)) break;
  }
  g_task_return_boolean(task, used && !memchr(client->request, '\0', used));
}

static void reply_worker(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
  IpcClient *client = data;
  if (client->cleanup) {
    client->ok = run_cleanup(client->request + 8, &client->message);
  } else if (!client->message && !strcmp(client->request, "CAPS\n")) {
    g_autofree gchar *tool = qiwo_sync_command_find_tool();
    if (tool) {
      gchar *argv[] = {tool, "cleanup-capability", NULL};
      g_autofree gchar *output = NULL;
      gint status;
      client->ok = g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &output, NULL, &status, NULL)
          && status == 0 && !g_strcmp0(output, "qiwo-cleanup-v2\n");
    }
    client->message = g_strdup(client->ok ? "qiwo-cleanup-v2" : "Input method needs an update");
  }
  g_autofree gchar *response = g_strdup_printf("%s\n%s\n", client->ok ? "OK" : "ERROR",
      client->message ? client->message : "Invalid native request");
  write_all_to_fd(client->fd, response, strlen(response));
  g_task_return_boolean(task, TRUE);
}

static void reply_done(GObject *source, GAsyncResult *result, gpointer data) {
  IpcClient *client = data;
  if (client->cleanup) native_task_busy = FALSE;
  active_clients = g_slist_remove(active_clients, client);
  close(client->fd);
  g_free(client->message);
  g_free(client);
}

static void request_ready(GObject *source, GAsyncResult *result, gpointer data) {
  IpcClient *client = data;
  gchar *request = client->request;
  if (ipc_stopping || !g_task_propagate_boolean(G_TASK(result), NULL)) {
    client->message = g_strdup("Request unavailable");
  } else if (!strcmp(request, "SYNCAPPLY\n")) {
    client->ok = TRUE;
    client->message = g_strdup("qiwo-sync-apply-v1");
  } else if (!strcmp(request, "SYNC\n") || !strcmp(request, "MERGE\n") || !strcmp(request, "DEPLOY\n")) {
    const gchar *action = request[0] == 'S' ? "sync" : request[0] == 'M' ? "merge" : "deploy";
    if (native_task_busy) client->message = g_strdup("Cleanup is running");
    else client->ok = qiwo_native_sync_start(action, &client->message);
  } else if (strlen(request) == 73 && g_str_has_prefix(request, "CLEANUP ") &&
             request[72] == '\n' && strspn(request + 8, "0123456789abcdef") == 64) {
    if (native_task_busy || qiwo_native_sync_busy() || rime_api->is_maintenance_mode()) {
      client->message = g_strdup("Another sync, deployment or cleanup is running");
    } else {
      request[72] = 0;
      client->cleanup = native_task_busy = TRUE;
    }
  }
  g_autoptr(GTask) task = g_task_new(NULL, NULL, reply_done, client);
  g_task_set_task_data(task, client, NULL);
  g_task_run_in_thread(task, reply_worker);
}

static gboolean
sync_ipc_accept_cb(GIOChannel *source, GIOCondition condition, gpointer user_data)
{
  (void)source;
  (void)user_data;
  if (condition & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) {
    sync_ipc_watch_id = 0;
    return G_SOURCE_REMOVE;
  }

  gint client_fd = accept4(sync_ipc_fd, NULL, NULL, SOCK_CLOEXEC);
  if (client_fd < 0) {
    return G_SOURCE_CONTINUE;
  }

  if (g_slist_length(active_clients) >= 16) {
    close(client_fd);
    return G_SOURCE_CONTINUE;
  }

  struct timeval timeout = {5, 0};
  setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
  struct ucred peer;
  socklen_t peer_size = sizeof(peer);
  if (getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &peer, &peer_size) || peer.uid != getuid()) {
    close(client_fd); return G_SOURCE_CONTINUE;
  }
  IpcClient *client = g_new0(IpcClient, 1);
  client->fd = client_fd;
  active_clients = g_slist_prepend(active_clients, client);
  g_autoptr(GTask) task = g_task_new(NULL, NULL, request_ready, client);
  g_task_set_task_data(task, client, NULL);
  g_task_run_in_thread(task, read_request);
  return G_SOURCE_CONTINUE;
}

static void
start_sync_ipc_server(void)
{
  GError *error = NULL;
  sync_ipc_fd = qiwo_sync_ipc_create_server(&error);
  if (sync_ipc_fd < 0) {
    g_warning("Qiwo sync IPC server failed: %s",
              error ? error->message : "unknown");
    g_clear_error(&error);
    return;
  }

  GIOChannel *channel = g_io_channel_unix_new(sync_ipc_fd);
  sync_ipc_watch_id = g_io_add_watch(
      channel, G_IO_IN | G_IO_ERR | G_IO_HUP | G_IO_NVAL,
      sync_ipc_accept_cb, NULL);
  g_io_channel_unref(channel);
}

static void
stop_sync_ipc_server(void)
{
  ipc_stopping = TRUE;
  if (sync_ipc_watch_id > 0) {
    g_source_remove(sync_ipc_watch_id);
    sync_ipc_watch_id = 0;
  }
  if (sync_ipc_fd >= 0) {
    close(sync_ipc_fd);
    sync_ipc_fd = -1;
  }
  g_autofree gchar *path = qiwo_sync_ipc_socket_path();
  unlink(path);
  for (GSList *item = active_clients; item; item = item->next) {
    IpcClient *client = item->data;
    shutdown(client->fd, SHUT_RD);
  }
  while (active_clients) g_main_context_iteration(NULL, TRUE);
}

int main(gint argc, gchar** argv) {
  g_unix_signal_add(SIGTERM, sigterm_cb, NULL);
  g_unix_signal_add(SIGINT, sigterm_cb, NULL);

  rime_api = rime_get_api();
  rime_with_ibus();
  return 0;
}

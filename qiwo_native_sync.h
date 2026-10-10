#ifndef QIWO_NATIVE_SYNC_H
#define QIWO_NATIVE_SYNC_H
#include <glib.h>
void qiwo_native_sync_init(const gchar *root);
gboolean qiwo_native_sync_start(const gchar *action, gchar **message);
gboolean qiwo_native_sync_busy(void);
gboolean qiwo_native_dictionary_busy(void);
gboolean qiwo_native_sync_notification(const gchar *value);
void qiwo_native_sync_shutdown(void);
#endif

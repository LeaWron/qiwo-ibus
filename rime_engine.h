#ifndef __IBUS_RIME_ENGINE_H__
#define __IBUS_RIME_ENGINE_H__

#include <ibus.h>

#define IBUS_TYPE_RIME_ENGINE \
        (ibus_rime_engine_get_type())

GType ibus_rime_engine_get_type();

void ibus_rime_sync_user_data(void);
void ibus_rime_open_webdav_settings(void);

/* 定义在 rime_main.c（libnotify 在那里初始化）。更新检查的结果复用这条路径。 */
void ibus_rime_show_message(const char* summary, const char* details);

/* 面板菜单「检查更新」。异步执行，结果以通知呈现。 */
void ibus_rime_check_for_updates(void);

#endif

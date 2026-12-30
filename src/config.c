/*
 * config.c — хранение настроек между запусками.
 *
 * Настройки лежат в /mnt/ext1/system/config/ysync.cfg (см. app.h).
 * Если файла нет, берутся значения по умолчанию из app.h — приложение
 * работает «из коробки».
 */
#include "app.h"

#include <stdio.h>

void load_config(void)
{
    iconfig *cfg = OpenConfig(CONFIG_PATH, NULL);
    const char *p;

    snprintf(cfg_token, sizeof cfg_token, "%s", DEFAULT_TOKEN);
    snprintf(cfg_folder, sizeof cfg_folder, "%s", DEFAULT_FOLDER);
    snprintf(cfg_localdir, sizeof cfg_localdir, "%s", DEFAULT_LOCAL_DIR);
    cfg_insecure = 0;

    if (cfg) {
        p = ReadString(cfg, "token", NULL);
        if (p && p[0]) snprintf(cfg_token, sizeof cfg_token, "%s", p);
        p = ReadString(cfg, "folder", NULL);
        if (p && p[0]) snprintf(cfg_folder, sizeof cfg_folder, "%s", p);
        p = ReadString(cfg, "localdir", NULL);
        if (p && p[0]) snprintf(cfg_localdir, sizeof cfg_localdir, "%s", p);
        cfg_insecure = ReadInt(cfg, "insecure", 0);
        CloseConfigNoSave(cfg);      /* при чтении ничего не пишем на диск */
    }
}

void save_config(void)
{
    iconfig *cfg = OpenConfig(CONFIG_PATH, NULL);
    if (cfg) {
        WriteString(cfg, "token", cfg_token);
        WriteString(cfg, "folder", cfg_folder);
        WriteString(cfg, "localdir", cfg_localdir);
        WriteInt(cfg, "insecure", cfg_insecure);
        CloseConfig(cfg);            /* CloseConfig() сохраняет изменения */
    }
}

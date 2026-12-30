/*
 * log.c — простой лог работы приложения.
 *
 * Пишем в /mnt/ext1/system/config/ysync.log. Файл помогает разобраться,
 * что именно пошло не так на устройстве, когда на экране видно только
 * короткое сообщение об ошибке. Лог открывается на дозапись и сразу
 * закрывается, поэтому его можно смотреть, не выходя из приложения
 * (например, подключив читалку по USB).
 *
 * Если записать лог не удалось — молча ничего не делаем: приложение
 * должно работать и без него.
 */
#include "app.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

void ylog(const char *fmt, ...)
{
    FILE *f = fopen(LOG_PATH, "a");
    va_list ap;
    time_t t;
    struct tm tmv;
    char ts[32];

    if (!f) return;

    t = time(NULL);
    localtime_r(&t, &tmv);
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tmv);
    fprintf(f, "[%s] ", ts);

    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);

    fputc('\n', f);
    fclose(f);
}

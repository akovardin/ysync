# Подсказки разработчику PocketBook

Краткая шпаргалка по **InkView** и особенностям читалки PocketBook, собранная
при работе над этим приложением. Пригодится, если будете делать своё
приложение (или дорабатывать это).

## Полезные функции InkView

| Задача | Функция |
| --- | --- |
| Размеры экрана (с учётом ориентации) | `ScreenWidth()`, `ScreenHeight()` |
| Очистить буфер | `ClearScreen()` |
| Показать кадр | `FullUpdate()` (полный), `PartialUpdate(x,y,w,h)` (область) |
| Шрифт | `OpenFont(DEFAULTFONT, size, aa)`, `CloseFont()`, `SetFont(f, color)` |
| Текст | `DrawString(x, y, s)`, `DrawTextRect(x,y,w,h,s, flags)` |
| Фигуры | `DrawLine`, `DrawRect` (рамка), `FillArea` / `FillAreaRect` |
| Меню | `OpenMenu(imenu*, pos, x, y, handler)` |
| Диалог/сообщение | `Dialog(...)`, `DialogSynchro(...)`, `Message(icon,title,text,ms)` |
| Таймеры | `SetWeakTimer(name, fn, ms)`, `ClearTimerByName(name)` |
| Конфиг | `OpenConfig`, `ReadInt`/`WriteInt`, `ReadString`/`WriteString`, `CloseConfig` |
| Открыть книгу | `OpenBook(path, params, flags)` |
| Клавиатура (ввод строки) | `OpenKeyboard(title, buf, len, mode, handler)` |
| Инфо об устройстве | `GetDeviceModel()`, `GetHardwareType()`, `GetSoftwareVersion()` |
| Батарея | `GetBatteryPower()` (0..100) |

Константы выравнивания для `DrawTextRect`: `ALIGN_LEFT/CENTER/RIGHT` +
`VALIGN_TOP/MIDDLE/BOTTOM`. Иконки для диалогов: `ICON_INFORMATION`,
`ICON_QUESTION`, `ICON_WARNING`, `ICON_ERROR`.

## События (`handler(type, par1, par2)`)

| Событие | Когда приходит | `par1` / `par2` |
| --- | --- | --- |
| `EVT_INIT` | один раз, до первого показа | — |
| `EVT_SHOW` | нужно нарисовать экран | — |
| `EVT_POINTERUP` | палец оторван от экрана | x / y |
| `EVT_KEYPRESS` | нажата кнопка | код кнопки (`IV_KEY_*`) |
| `EVT_ORIENTATION` | сменилась ориентация | — |
| `EVT_EXIT` | выход / SIGTERM | — |

Коды кнопок: `IV_KEY_BACK`, `IV_KEY_HOME`, `IV_KEY_MENU`, `IV_KEY_OK`,
`IV_KEY_LEFT/RIGHT/UP/DOWN`, `IV_KEY_PREV/NEXT`, `IV_KEY_POWER`.

Возврат `handler`: `0` — не обработано (система применит поведение по
умолчанию), не `0` — обработано.

## Меню

Массив `imenu` **обязательно** заканчивается полностью нулевой записью:

```c
static imenu menu[] = {
    { ITEM_HEADER,   0,    "Заголовок",  NULL },
    { ITEM_ACTIVE,   101,  "Пункт",      NULL },
    { ITEM_SEPARATOR,0,    NULL,         NULL },
    { ITEM_ACTIVE,   102,  "@Exit",      NULL },
    { 0, 0, NULL, NULL }
};
```

Текст, начинающийся с `@`, — это ключ перевода: система подставит строку на
языке интерфейса (`@Exit` → «Выход»).

## Особенности устройства

- Пользовательская память смонтирована в `/mnt/ext1`; конфиги принято
  держать в `/mnt/ext1/system/config/`.
- Приложения лежат в `/mnt/ext1/applications/` и имеют расширение `.app`
  (это обычный ELF-бинарник, а не бандл).
- ABI: ARMv7 **soft-float** EABI (линкер `/lib/ld-linux.so.3`). Не
  путать с hard-float (`gnueabihf`).
- После установки приложение появляется в списке **Приложения**.

## Отладка

- Приложение пишет в `/mnt/ext1/system/config/` — проверяйте, что файл
  состояния создаётся.
- Если приложение не запускается, проверьте `file build/ysync.app` —
  должен быть `ELF 32-bit LSB executable, ARM, EABI5`.
- Логирование: пишите в stderr макросом `iverror(...)` из `inkview.h`
  или самостоятельно в файл (в `ysync` для этого есть `src/log.c`).

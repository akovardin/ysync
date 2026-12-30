#!/bin/bash
#
# install-icon.sh — установить иконку ysync на подключённую читалку.
#
# Что делает:
#   1. генерирует иконки (icon/ysync.svg, icon/ysync_f.svg -> build/*.bmp);
#   2. кладёт их в /mnt/ext1/applications/icons/ysync.bmp и ysync_f.bmp;
#   3. прописывает приложение в конфиге лаунчера
#      /mnt/ext1/system/config/desktop/view.json: и в объект "applications"
#      (путь, имя, иконка обычная и «в фокусе»), и в список показываемых
#      приложений "view.groups" (без этого записи в списке не будет).
#
# Формат иконок — как у «родных» плиток темы Line: BMP 122x122, 8 бит с
# палитрой, чёрный контурный рисунок на белом (в фокусе — белым по чёрному).
# Пути в view.json абсолютные (/mnt/ext1/...), как в примерах прошивки.
#
# ВАЖНО: лаунчер может сам перезаписывать view.json (например, при загрузке
# читалки), и тогда наша запись пропадёт. Поэтому после `make icon` читалку
# нужно ПЕРЕЗАГРУЗИТЬ, а если плитка снова стала стандартной — повторить.
#
# Конфиг лаунчера — служебный файл прошивки, поэтому:
#   - перед правкой делается резервная копия view.json.bak (один раз);
#   - перед записью результат проверяется на корректность JSON;
#   - запись идемпотентна: повторный запуск ничего не дублирует.
#
# Откат: вернуть сохранённый оригинал
#   cp system/config/desktop/view.json.bak system/config/desktop/view.json
# (или `make unicon`).
#
# Использование:
#   scripts/install-icon.sh [DEVICE]     (по умолчанию /Volumes/PB743K3)
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
DEVICE="${1:-${DEVICE:-/Volumes/PB743K3}}"
APP="ysync"

ICON_DIR="$DEVICE/applications/icons"
VIEW="$DEVICE/system/config/desktop/view.json"

if [ ! -d "$DEVICE/applications" ]; then
    echo "Не найден том читалки: $DEVICE" >&2
    echo "Подключите читалку по USB или передайте путь: scripts/install-icon.sh /Volumes/PB743K3" >&2
    exit 1
fi

# 1. Сгенерировать BMP-иконки.
"$PROJECT_DIR/scripts/prepare-icon.sh"

# 2. Скопировать иконки в пользовательское пространство.
mkdir -p "$ICON_DIR"
COPYFILE_DISABLE=1 cp "$PROJECT_DIR/build/$APP.bmp"   "$ICON_DIR/$APP.bmp"
COPYFILE_DISABLE=1 cp "$PROJECT_DIR/build/${APP}_f.bmp" "$ICON_DIR/${APP}_f.bmp"
echo "Установлены: $ICON_DIR/$APP.bmp, $ICON_DIR/${APP}_f.bmp"

# 3. Прописать приложение в конфиге лаунчера.
if [ ! -f "$VIEW" ]; then
    echo "Не найден файл лаунчера: $VIEW — прописываю только иконки." >&2
    exit 0
fi

python3 - "$VIEW" "$APP" <<'PY'
import json, os, shutil, sys

view_path, app = sys.argv[1], sys.argv[2]
key = "U_" + app
base = "applications/icons/%s.bmp" % app
base_f = "applications/icons/%s_f.bmp" % app

with open(view_path, encoding="utf-8") as fh:
    data = json.load(fh)

# Резервная копия оригинала — только один раз, до первой правки.
bak = view_path + ".bak"
if not os.path.exists(bak):
    shutil.copyfile(view_path, bak)

changed = False

# (а) Описание приложения: путь, имя, иконка (обычная и «в фокусе»).
apps = data.setdefault("applications", {})
entry = {
    "path": "/mnt/ext1/applications/%s.app" % app,
    "title": app,
    "icon": "/mnt/ext1/" + base,
    "focused_icon": "/mnt/ext1/" + base_f,
}
if apps.get(key) != entry:
    apps[key] = entry
    changed = True

# (б) Ссылка на приложение в списке показываемых (первая группа).
groups = data.get("view", {}).get("groups", [])
target = next((g for g in groups if isinstance(g.get("apps"), list)), None)
if target is None:
    print("view.json: не найдено ни одной группы приложений — запись в список не добавлена",
          file=sys.stderr)
elif key not in target["apps"]:
    target["apps"].append(key)
    changed = True

if not changed:
    print("view.json: запись %s уже корректна — оставляю как есть" % key)
    sys.exit(0)

# Проверка, что получился корректный JSON, и атомарная замена.
tmp = view_path + ".tmp"
with open(tmp, "w", encoding="utf-8") as fh:
    json.dump(data, fh, ensure_ascii=False, indent=4)
    fh.write("\n")
with open(tmp, encoding="utf-8") as fh:
    json.load(fh)
os.replace(tmp, view_path)

where = target["title"] if target else "?"
print("view.json: %s добавлено в applications и в группу %s" % (key, where))
PY

# 4. Убрать AppleDouble-мусор macOS, который мог остаться от копирования.
rm -f "$VIEW"._* "$(dirname "$VIEW")/._$(basename "$VIEW")" 2>/dev/null || true
rm -f "$ICON_DIR"/._* 2>/dev/null || true

echo
echo "Готово. ПЕРЕЗАГРУЗИТЕ читалку, чтобы лаунчер подхватил иконку."
echo "Откат: cp \"$VIEW.bak\" \"$VIEW\""

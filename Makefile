# ===========================================================================
#  ysync — синхронизация книг с Яндекс.Диска для PocketBook InkPad Color 3
#
#  make            собрать build/ysync.app (кросс-сборка в контейнере с SDK)
#  make deploy     скопировать .app на подключённую по USB читалку
#  make icon       поставить иконку приложения (правит конфиг лаунчера)
#  make unicon     откатить правку конфига лаунчера
#  make image      пересобрать docker-образ с официальным SDK
#  make shell      зайти в контейнер с SDK (отладка окружения сборки)
#  make clean      удалить артефакты сборки
#
#  Переменные:
#    APP      имя приложения (по умолчанию ysync)
#    DEVICE   путь к тому читалки (по умолчанию /Volumes/PB743K3)
#    DOCKER   docker или podman (по умолчанию docker)
# ===========================================================================

APP     ?= ysync
IMAGE   ?= pocketbook-sdk:b300-6.8
# Все исходники приложения (модули лежат рядом в src/).
SRCS    := $(wildcard src/*.c)
HDRS    := $(wildcard src/*.h)
OUT     := build/$(APP).app

# Том, под которым читалка подключена по USB (macOS).
DEVICE  ?= /Volumes/PB743K3

DOCKER  ?= docker
DOCKER_RUN := $(DOCKER) run --rm --platform linux/amd64 \
                -v "$(CURDIR)":/src -w /src

# --------------------------------------------------------------------------
#  Режим ХОСТА: реальная сборка выполняется внутри контейнера с SDK.
# --------------------------------------------------------------------------
ifeq ($(PB_IN_CONTAINER),)

all: $(OUT)

$(OUT): $(SRCS) $(HDRS) Dockerfile Makefile
	@$(DOCKER) image inspect $(IMAGE) >/dev/null 2>&1 || $(MAKE) image
	@mkdir -p build
	$(DOCKER_RUN) -e PB_IN_CONTAINER=1 $(IMAGE) make

# --------------------------------------------------------------------------
#  Режим КОНТЕЙНЕРА: кросс-компиляция официальным тулчейном PocketBook.
# --------------------------------------------------------------------------
else

# Кросс-компилятор из SDK (обёртка Buildroot, сама подставляет --sysroot,
# поэтому явные -I/-L не нужны: inkview.h и libinkview.so найдутся в sysroot).
CROSS ?= $(shell command -v arm-obreey-linux-gnueabi-gcc 2>/dev/null \
                 || command -v arm-obreey-linux-gnueabi-clang 2>/dev/null)

CC      := $(CROSS)
CFLAGS  := -O2 -g -Wall -Wextra -Wno-unused-parameter -fsigned-char -std=gnu11
# libcurl — сеть (Яндекс.Диск), pthread — фоновая загрузка, чтобы UI не замирал.
LDLIBS  := -linkview -lcurl -lpthread

all: $(OUT)

$(OUT): $(SRCS) $(HDRS)
	@echo "CC = $(CC)"
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDLIBS)

endif # PB_IN_CONTAINER

# --------------------------------------------------------------------------
#  Общие цели (работают из хост-режима).
# --------------------------------------------------------------------------

deploy: all
	@test -d "$(DEVICE)/applications" || \
		{ echo "Не найден том читалки: $(DEVICE)"; \
		  echo "Подключите читалку по USB или задайте DEVICE=..."; exit 1; }
	COPYFILE_DISABLE=1 cp "$(OUT)" "$(DEVICE)/applications/$(APP).app"
	chmod +x "$(DEVICE)/applications/$(APP).app" 2>/dev/null || true
	@echo "Установлено: $(DEVICE)/applications/$(APP).app"
	@echo "На читалке: приложения -> $(APP)"

# Иконка приложения: собрать build/$(APP).bmp, положить на читалку и
# прописать запись в конфиге лаунчера. Отдельная цель (а не часть deploy),
# чтобы правка служебного view.json была осознанным действием.
icon:
	scripts/install-icon.sh "$(DEVICE)"

# Откатить правку конфига лаунчера (вернуть сохранённый оригинал).
unicon:
	@test -f "$(DEVICE)/system/config/desktop/view.json.bak" || \
		{ echo "Нет резервной копии view.json.bak"; exit 1; }
	COPYFILE_DISABLE=1 cp "$(DEVICE)/system/config/desktop/view.json.bak" \
		"$(DEVICE)/system/config/desktop/view.json"
	@echo "Конфиг лаунчера восстановлен. Перезагрузите читалку."

image:
	$(DOCKER) build -t $(IMAGE) .

shell:
	$(DOCKER_RUN) -it $(IMAGE) bash

clean:
	rm -rf build

.PHONY: all deploy icon unicon image shell clean

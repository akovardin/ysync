# syntax=docker/dockerfile:1
# Build-образ с официальным PocketBook SDK.
#
# Инструменты SDK — это Linux-бинарники под x86_64, поэтому образ
# зафиксирован на linux/amd64. На Apple Silicon Docker запускает его
# через Rosetta прозрачно для нас.
#
# Платформа B300 используется читалкой PocketBook InkPad Color 3 (PB743K3).
# SDK 6.8 собирает приложения для прошивок 6.8 и новее — это покрывает
# всю линию прошивок B300.
FROM --platform=linux/amd64 debian:bookworm-slim

ARG SDK_PLATFORM=B300
ARG SDK_VERSION=6.8

# Всё, что нужно, чтобы распаковать SDK и собрать приложение.
#   libarchive-tools -> bsdtar (умеет 7z),  file -> для проверки результата.
RUN apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates \
        curl \
        file \
        make \
        libarchive-tools \
    && rm -rf /var/lib/apt/lists/*

# Скачиваем и распаковываем официальный SDK.
#
# Если в каталоге sdk-cache/ (рядом с Dockerfile) уже лежит архив
# SDK-<платформа>-<версия>.7z — берём его и не ходим в сеть совсем.
# Это заметно быстрее: сеть из Docker на macOS бывает в десятки раз
# медленнее хостовой, а сама закачка с GitHub нестабильна.
# Архив можно положить в sdk-cache/ заранее, например:
#   curl -fL --http1.1 -C - -o sdk-cache/SDK-B300-6.8.7z \
#     https://github.com/pocketbook/SDK_6.3.0/releases/download/6.8/SDK-B300-6.8.7z
#
# Если архива нет — качаем с GitHub в цикле с повторами и докачкой
# (--speed-limit/--speed-time отсекают «зависшие» соединения).
RUN --mount=type=bind,source=sdk-cache,target=/sdk-cache \
    set -eux; \
    sdk="/sdk-cache/SDK-${SDK_PLATFORM}-${SDK_VERSION}.7z"; \
    url="https://github.com/pocketbook/SDK_6.3.0/releases/download/${SDK_VERSION}/SDK-${SDK_PLATFORM}-${SDK_VERSION}.7z"; \
    if [ -f "$sdk" ]; then \
        echo "Использую локальный архив: $sdk"; \
        cp "$sdk" /tmp/sdk.7z; \
    else \
        for i in 1 2 3 4 5 6 7 8 9 10; do \
            curl -fL --http1.1 -C - --speed-limit 20000 --speed-time 20 \
                 -o /tmp/sdk.7z "$url" && break; \
            echo "download attempt $i failed, retrying..."; sleep 3; \
        done; \
    fi; \
    bsdtar -xf /tmp/sdk.7z -C /opt; \
    rm -f /tmp/sdk.7z

# Кросс-компиляторы SDK лежат в usr/bin (обёртки Buildroot:
# arm-obreey-linux-gnueabi-gcc, они сами подставляют --sysroot).
# Сам cc1/ld требуют библиотеки libmpc/libmpfr/libgmp, которые лежат
# в usr/lib — поэтому нужен LD_LIBRARY_PATH.
ENV SDK_ROOT=/opt/SDK-B300-6.8
ENV PB_SDK_ROOT=/opt/SDK-B300-6.8
ENV PATH="${PATH}:${SDK_ROOT}/usr/bin"
ENV LD_LIBRARY_PATH="${SDK_ROOT}/usr/lib"

WORKDIR /src
CMD ["bash"]

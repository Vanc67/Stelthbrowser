# assets/engine/README.txt — что положить в движок перед запуском
#
# APK уже содержит ВЕСЬ связующий код (движок NCX на C, UI на Kotlin):
# авто-диагностику, классификатор образов, распаковку squashfs/ext4/ISO,
# генератор qcow2, низкоуровневый менеджер памяти, QMP-канал, выбор режима.
#
# Сторонние БИНАРНИКИ (не входят в сборку; положите их в файлы приложения
# в каталог engine/bin/ — приложение создаст его при первом запуске):
#   <данные приложения>/files/engine/bin/
#
#  Уровень 1 — Linux-контейнер (против эмуляции железа):
#     proot            — из Termux (github.com/termux/proot-releases) или Alpine
#     box64 / box86    — из github.com/ptitSeb/box64 (релизы; ARM хост → x86 гость)
#     squashfs: unsquashfs — из plougher/squashfs-tools (если сборка без gzip)
#     tar              — обычно уже есть в Android (/system/bin/toybox)
#
#  Уровень 2 — Windows 7 (KVM/AVF или QEMU TCG):
#     qemu-system-x86_64  — github.com/termux/qemu-user-static (или сборка
#                           qemu.org с --enable-sdl, glib, pixman)
#     qemu-img            — для vmdk/чужих форматов (qcow2 наш движок делает сам)
#     Драйверы: положите virtio-win.iso в engine/drivers/virtio.iso
#               (VirtIO-диски/сеть/видео + VBEMP для TCG-режима)
#
#  Загрузочные floppy (KolibriOS и др. образы 1.44М, FAT12):
#     Образ *.img распознаётся классификатором как NCX_KIND_FLOPPY и
#     запускается как есть: -machine pc -drive file=...,if=floppy,format=raw
#     -boot order=a (без сети/USB-тачпада; на Android — -display none).
#     Пример: KolibriOS (kolibrios.org) — выберите файл в приложении,
#     движок сам скопирует его в engine/floppy/image.img и загрузится.
#     Требуется тот же qemu-system-x86_64 в files/engine/bin/.
#
#  Уровень 3 — .exe (Box86 + Wine/ReactOS-lite):
#     box64/box86 + wine  — wine (wine-mono достаточно) в engine/bin или
#                           контейнер с установленным wine.
#
# Примечания:
#  * Каталог engine/bin добавляется приложением в PATH/LD_LIBRARY_PATH при
#    запуске контейнера — положите бинарники именно туда.
#  * В песочнице сборки (без сети до release-ассетов GitHub) эти файлы не
#    включены в APK — это осознанное разделение: связующий код написан с нуля,
#    бинарники подключаются как drop-in.
#  * Логи движка: engine/logs/*.log, конфиг: engine/engine.json,
#    журнал NCX: engine/ncx.log

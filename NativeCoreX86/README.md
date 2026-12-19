# NativeCoreX86

Гибридный движок запуска x86 Linux/Windows на Android (arm64-v8a, armeabi-v7a).
Три уровня: Linux-контейнер без эмуляции (proot/chroot + Box86/Box64) →
Windows 7 через KVM/AVF либо оптимизированный QEMU TCG → .exe через Box86+Wine.

## Сборка

**В песочнице (без Android SDK):**
```bash
bash tools/build_apk.sh        # → NativeCoreX86/app/build/outputs/NativeCoreX86-debug.apk
```

**На машине с Android SDK + Gradle:**
```bash
cd NativeCoreX86 && ./gradlew assembleDebug
```

Подробности: [REPORT.md](../REPORT.md) (механизмы, указатели на код, тесты на 1/4 ГБ).

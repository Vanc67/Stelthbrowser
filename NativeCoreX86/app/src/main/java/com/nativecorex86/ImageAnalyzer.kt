package com.nativecorex86

import java.io.RandomAccessFile
import java.nio.charset.Charset

/**
 * Анализатор образов (Kotlin-уровень, раздел 4.3 ТЗ).
 * Определяет, что внутри файла: Linux LiveCD, Windows ISO, .exe, дисковый образ.
 * Работает и по content://-дескриптору (путь /proc/self/fd/N).
 *
 * Сигнатуры продублированы в нативном nx_img.c — обе реализации
 * обязаны выдавать одинаковый kind (это проверяется юнит-тестами).
 */
object ImageAnalyzer {

    const val KIND_UNKNOWN = NativeBridge.KIND_UNKNOWN
    const val KIND_LINUX = NativeBridge.KIND_LINUX
    const val KIND_WINDOWS_ISO = NativeBridge.KIND_WINDOWS_ISO
    const val KIND_EXE = NativeBridge.KIND_EXE
    const val KIND_DISK = NativeBridge.KIND_DISK
    const val KIND_SQUASH = NativeBridge.KIND_SQUASH
    const val KIND_EXT4 = NativeBridge.KIND_EXT4
    const val KIND_BOOTIMG = NativeBridge.KIND_BOOTIMG
    const val KIND_FLOPPY = NativeBridge.KIND_FLOPPY

    data class Result(
        val kind: Int,
        val arch: String,     // "x86_64" | "x86" | "arm64" | "unknown"
        val boot: String,     // "bios" | "efi" | "none"
        val label: String,    // человекочитаемое описание
        val detail: String
    ) {
        val kindName: String
            get() = when (kind) {
                KIND_LINUX -> "Linux (rootfs/LiveCD) → Уровень 1: контейнер"
                KIND_WINDOWS_ISO -> "Windows ISO → Уровень 2: KVM/TCG"
                KIND_EXE -> "Windows .exe → Уровень 2C: Box86+Wine"
                KIND_DISK -> "Дисковый образ → Уровень 2: KVM/TCG"
                KIND_SQUASH -> "SquashFS → Уровень 1: контейнер"
                KIND_EXT4 -> "ext4 rootfs → Уровень 1: контейнер"
                KIND_BOOTIMG -> "Android boot.img (не поддерживается как гость)"
                KIND_FLOPPY -> "Загрузочный floppy (KolibriOS) → Уровень 2: KVM/TCG"
                else -> "Неизвестный формат"
            }
    }

    private const val SCAN_LIMIT = 96L * 1024 * 1024  // глубина сканирования маркеров

    fun analyze(path: String): Result {
        return try {
            RandomAccessFile(path, "r").use { raf ->
                val head = ByteArray(4096)
                raf.read(head)

                // ——— MZ / PE (.exe) ———
                if (head.size > 2 && head[0] == 'M'.code.toByte() && head[1] == 'Z'.code.toByte()) {
                    val eLfanewL = le32(head, 0x3C)          // беззнаковый Long
                    val eLfanew = eLfanewL.toInt()           // индекс в head (4096)
                    var isPe = false
                    if (eLfanew >= 0 && eLfanew + 4 <= head.size) {
                        isPe = head[eLfanew] == 'P'.code.toByte() && head[eLfanew + 1] == 'E'.code.toByte() &&
                            head[eLfanew + 2] == 0.toByte() && head[eLfanew + 3] == 0.toByte()
                    } else if (eLfanewL + 4 <= raf.length()) {
                        raf.seek(eLfanewL)
                        val sig = ByteArray(4); raf.read(sig)
                        isPe = sig[0] == 'P'.code.toByte() && sig[1] == 'E'.code.toByte() &&
                            sig[2] == 0.toByte() && sig[3] == 0.toByte()
                    }
                    return Result(
                        KIND_EXE, "x86", "none",
                        if (isPe) "PE-исполняемый файл (Windows)" else "DOS/PE-исполняемый файл",
                        if (isPe) "PE32" else "MZ"
                    )
                }

                // ——— ISO 9660 ———
                if (raf.length() > 0x8010) {
                    raf.seek(0x8000)
                    val sect = ByteArray(6); raf.read(sect)
                    if (String(sect, 1, 5, Charsets.US_ASCII) == "CD001") {
                        return scanIso(raf)
                    }
                }

                // ——— Специфичные magics ———
                val magic32le = le32(head, 0)
                when {
                    head[0] == 'Q'.code.toByte() && head[1] == 'F'.code.toByte() &&
                        head[2] == 'I'.code.toByte() && head[3] == 0x73.toByte() ->
                        return Result(KIND_DISK, "x86", "none", "QEMU qcow2", "QFI fb")

                    String(head, 0, 4, Charsets.US_ASCII) == "KDMV" ->
                        return Result(KIND_DISK, "x86", "none", "VMware VMDK", "KDMV")

                    head.size > 520 && String(head, 512, 8, Charsets.US_ASCII) == "conectix" ->
                        return Result(KIND_DISK, "x86", "none", "Microsoft VHD", "conectix@512")

                    magic32le == 0x73717368L || String(head, 0, 4, Charsets.US_ASCII) == "sqsh" ->
                        return Result(KIND_SQUASH, "unknown", "none", "SquashFS-образ", "hsqs/sqsh")

                    head.size > 0x43A && (le16(head, 0x438).toInt() and 0xFFFF) == 0xEF53 ->
                        return Result(KIND_EXT4, "unknown", "none", "ext4/ext2/ext3 rootfs", "ext magic")

                    String(head, 0, 9, Charsets.US_ASCII) == "ANDROID!" ->
                        return Result(KIND_BOOTIMG, "arm", "none", "Android boot.img", "ANDROID!")
                }
                // ——— Загрузочный floppy FAT12 1.44М (KolibriOS и др.) ———
                if (raf.length() == 1474560L && head.size > 512 &&
                    head[510] == 0x55.toByte() && head[511] == 0xAA.toByte() &&
                    le16(head, 11) == 512 && (head[21].toInt() and 0xFF) == 0xF0) {
                    val oem = String(head, 3, 8, Charsets.US_ASCII)
                    return if (oem.startsWith("KOLIBRI"))
                        Result(KIND_FLOPPY, "x86", "bios",
                            "KolibriOS — загрузочный floppy 1.44М", "FAT12/$oem")
                    else
                        Result(KIND_FLOPPY, "x86", "bios",
                            "Загрузочный floppy 1.44М (FAT12)", "FAT12/$oem")
                }

                // GPT
                if (head.size > 520 && String(head, 512, 8, Charsets.US_ASCII) == "EFI PART") {
                    return Result(KIND_DISK, "x86", "none", "GPT-диск", "EFI PART")
                }
                // MBR
                if (head.size > 512 && head[510] == 0x55.toByte() && head[511] == 0xAA.toByte()) {
                    return Result(KIND_DISK, "x86", "none", "MBR-диск/raw образ", "55 AA")
                }

                // ——— Squash/ext4 без magics выше (нестандартные смещения) ———
                Result(KIND_UNKNOWN, "unknown", "none", "Формат не распознан", "нет известных сигнатур")
            }
        } catch (e: Exception) {
            Result(KIND_UNKNOWN, "unknown", "none", "Ошибка чтения: ${e.message}", e.javaClass.simpleName)
        }
    }

    /** Сканирует ISO: El Torito, метки Windows vs LiveLinux, EFI-архитектуру. */
    private fun scanIso(raf: RandomAccessFile): Result {
        var isWindows = false
        var isLive = false
        var isEfi = false
        var arch = "x86"
        var boot = "none"
        var markers = LinkedHashSet<String>()

        // PVD label @ sector 16, offset 40 (32-char volume identifier)
        try {
            raf.seek(0x8000 + 40)
            val lbl = ByteArray(32); raf.read(lbl)
            val label = String(lbl, Charsets.US_ASCII).trim()
            if (label.isNotEmpty()) markers.add("label=$label")
            val upper = label.uppercase()
            if (upper.contains("GSP1") || upper.contains("WIN") || upper.contains("ESD") || upper.contains("DVD")) {
                // слабый сигнал, усилим сканом ниже
            }
        } catch (_: Exception) {}

        // Сканируем первые SCAN_LIMIT байт по 64 KiB-окнам со сдвигом (маркеры ≤64К — не промахнемся)
        val buf = ByteArray(64 * 1024)
        var off = 0L
        val len = raf.length()
        while (off < len && off < SCAN_LIMIT) {
            raf.seek(off)
            val n = raf.read(buf)
            if (n <= 0) break
            val s = String(buf, 0, n, Charsets.ISO_8859_1).uppercase()
            fun hit(m: String): Boolean = s.contains(m)
            if (hit("EL TORITO SPECIFICATION")) { boot = "bios"; if (markers.add("el-torito")) {} }
            if (hit("INSTALL.WIM") || hit("INSTALL.ESD") || hit("ETFSBOOT") ||
                hit("SOURCES\\INSTALL") || hit("SOURCES/INSTALL")
            ) { isWindows = true; markers.add("windows-marker") }
            if (hit("CASPER") || hit("LIVE\\") || hit("LIVE/") || hit("GNOME") ||
                hit("KDE") || hit("MINIMAL.CP") || hit("UBUNTU") || hit("DEBIAN") ||
                hit("ARCHBOOT") || hit("TRISQUEL") || hit("GNEWRES")
            ) { isLive = true; markers.add("linux-marker") }
            if (hit("BOOTX64.EFI")) { isEfi = true; arch = "x86_64" }
            if (hit("BOOTAA64.EFI")) { isEfi = true; arch = "arm64" }
            if (hit("BOOTIA32.EFI")) { isEfi = true; if (arch == "unknown") arch = "x86" }
            if (hit("REACTOS")) { isWindows = true; markers.add("reactos") }
            off += (n - 8).coerceAtLeast(1).toLong()
        }
        if (isEfi) boot = "efi"
        if (boot == "none" && !isEfi) boot = "bios"

        val kind = when {
            isWindows && !isLive -> KIND_WINDOWS_ISO
            isLive -> KIND_LINUX
            isEfi && arch == "arm64" -> KIND_LINUX   // EFI-ARM64 обычно Linux-дистрибутив
            isWindows -> KIND_WINDOWS_ISO
            else -> KIND_LINUX   // LiveCD-по умолчанию: изоляция контейнера безопаснее
        }
        val label = when (kind) {
            KIND_WINDOWS_ISO -> "Windows ISO-образ"
            else -> "Linux LiveCD/ISO-образ"
        }
        return Result(kind, arch, boot, label, markers.joinToString(", "))
    }

    private fun le16(b: ByteArray, off: Int): Int =
        (b[off].toInt() and 0xFF) or ((b[off + 1].toInt() and 0xFF) shl 8)

    private fun le32(b: ByteArray, off: Int): Long {
        if (off + 4 > b.size) return -1
        return (b[off].toLong() and 0xFF) or
            ((b[off + 1].toLong() and 0xFF) shl 8) or
            ((b[off + 2].toLong() and 0xFF) shl 16) or
            ((b[off + 3].toLong() and 0xFF) shl 24)
    }
}

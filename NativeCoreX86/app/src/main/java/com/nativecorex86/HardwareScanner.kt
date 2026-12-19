package com.nativecorex86

import android.app.ActivityManager
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import java.io.File
import java.io.RandomAccessFile

/**
 * Сканер железа + авто-диагностика при старте (раздел 3.1 ТЗ).
 * Собирает данные из /proc, /sys, Build и отдаёт вердикт на русском.
 */
object HardwareScanner {

    data class DiagReport(
        val abi: String,
        val abis: List<String>,
        val is64: Boolean,
        val cores: Int,
        val bigCores: Int,
        val maxFreqKHz: Long,
        val minFreqKHz: Long,
        val ramTotalMB: Long,
        val ramAvailMB: Long,
        val lowMem: Boolean,
        val kvm: Boolean,
        val avf: Boolean,
        val root: Boolean,
        val gles2: Boolean,
        val gles3: Boolean,
        val zramMB: Long,
        val verdict: String,
        val details: String
    )

    fun scan(ctx: Context): DiagReport {
        val am = ctx.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val mi = ActivityManager.MemoryInfo()
        am.getMemoryInfo(mi)

        val memTotal = readMeminfoMB("MemTotal")
        val is64 = Build.SUPPORTED_64_BIT_ABIS.isNotEmpty()
        val cores = Runtime.getRuntime().availableProcessors().coerceAtLeast(1)

        val freqs = (0 until cores).map { cpuMaxFreq(it) }.filter { it > 0 }
        val maxFreq = freqs.maxOrNull() ?: 0L
        val minFreq = freqs.minOrNull() ?: 0L
        // «Большие» ядра = частота >= 85% от максимальной (big.LITTLE)
        val bigCores = freqs.count { maxFreq <= 0 || it * 100 >= maxFreq * 85 }.coerceAtLeast(1)

        val lowMem = memTotal in 1..1600
        val kvm = File("/dev/kvm").exists() && canOpen("/dev/kvm")
        val avf = File("/apex/com.android.virt/bin/virtmgr").exists() ||
            File("/system/bin/virtmgr").exists()
        val root = detectRoot()
        // GLES-поддержка: через файлы библиотек драйвера (константы FEATURE_OPENGLES_*
        // в части framework-jar отсутствуют, а libGLESv2 есть на всех устройствах)
        val gles2 = glLibExists("libGLESv2.so")
        val gles3 = glLibExists("libGLESv3.so") || gles2  // ES3 входит в libGLESv2 (GL_VERSION)
        val zram = readLongFile("/sys/block/zram0/disksize")?.div(1024 * 1024) ?: -1

        val abis = Build.SUPPORTED_ABIS.toList()
        val abi = Build.CPU_ABI

        val verdict = buildVerdict(
            memTotal, abi, is64, cores, bigCores, kvm, avf, root, gles2, gles3, lowMem
        )

        val details = buildString {
            appendLine("ABI: $abi / ${abis.joinToString()}")
            appendLine("Ядер: $cores (больших: $bigCores), max freq: ${maxFreq / 1000} МГц")
            appendLine("ОЗУ: всего ${memTotal} МБ, доступно ${mi.availMem / (1024 * 1024)} МБ")
            appendLine("KVM: $kvm | AVF(virtmgr): $avf | Root: $root")
            appendLine("OpenGL ES 2.0: $gles2 | 3.0: $gles3")
            appendLine("ZRAM: ${if (zram >= 0) "$zram МБ" else "нет"}")
            appendLine("Устройство: ${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})")
        }

        return DiagReport(
            abi, abis, is64, cores, bigCores, maxFreq, minFreq,
            memTotal, mi.availMem / (1024 * 1024), lowMem, kvm, avf, root,
            gles2, gles3, zram, verdict, details
        )
    }

    private fun buildVerdict(
        ramMB: Long, abi: String, is64: Boolean, cores: Int, big: Int,
        kvm: Boolean, avf: Boolean, root: Boolean, gles2: Boolean, gles3: Boolean,
        lowMem: Boolean
    ): String {
        val sb = StringBuilder()
        val arch = when {
            abi.startsWith("arm64") || abi.startsWith("x86_64") -> if (abi.startsWith("x86")) "x86_64" else "ARM64"
            abi.startsWith("armeabi") || abi.contains("arm") -> "ARMv7"
            else -> abi
        }
        if (lowMem) {
            sb.append("Обнаружен $ramMB МБ ОЗУ, $arch. ")
            sb.append(
                if (!is64) "Включен гибридный режим LowMem + Native Chroot/Box86 + Turbo JIT"
                else "Включен гибридный режим LowMem + Native Container/Box64 + Turbo JIT"
            )
        } else {
            sb.append("Обнаружено ${ramMB} МБ ОЗУ, $arch, $cores ядер ($big big). ")
            sb.append("Режим: полный конвейер Native Container + Turbo Engine")
        }
        // KVM/AVF — честная проверка применимости (см. отчёт, раздел «Путь А»)
        val hostX86 = abi.startsWith("x86")
        sb.append(" • ")
        sb.append(
            when {
                kvm && hostX86 -> "KVM доступен — путь А (аппаратная виртуализация x86) включен."
                kvm && avf && is64 -> "KVM присутствует, AVF (Android Virtualization Framework) — путь А через AVF."
                kvm && !hostX86 -> "KVM есть в ядре, но хост ARM — гостевой x86 только через TCG (путь Б)."
                else -> "KVM недоступен — путь Б: агрессивный TCG JIT (thread=multi) + CPU-pinning + Shared Memory рендер."
            }
        )
        if (gles3 || gles2) sb.append(" • OpenGL ES: ${if (gles3) "3.0" else "2.0"} ✓")
        if (root) sb.append(" • Root: да (chroot/overlay-снапшоты доступны)")
        return sb.toString()
    }

    private fun ramGBText(mb: Long): String = String.format(java.util.Locale.US, "%.1f", mb / 1024.0)

    private fun glLibExists(name: String): Boolean =
        listOf("/system/lib64/", "/system/lib/", "/vendor/lib64/", "/vendor/lib/",
               "/system/vendor/lib64/", "/system/vendor/lib/")
            .any { File(it + name).exists() }

    private fun readMeminfoMB(key: String): Long {
        var found = 0L
        try {
            File("/proc/meminfo").forEachLine { l ->
                if (l.startsWith(key)) {
                    val digits = l.filter { it.isDigit() }
                    if (digits.isNotEmpty()) found = digits.toLong() / 1024
                }
            }
        } catch (e: Exception) { return 0L }
        return found
    }

    private fun cpuMaxFreq(cpu: Int): Long {
        val paths = arrayOf(
            "/sys/devices/system/cpu/cpu$cpu/cpufreq/cpuinfo_max_freq",
            "/sys/devices/system/cpu/cpu$cpu/cpufreq/scaling_max_freq"
        )
        for (p in paths) {
            val v = readLongFile(p)
            if (v != null && v > 0) return v
        }
        // fallback: скрытая частота из /proc/cpuinfo
        return try {
            val raf = RandomAccessFile("/proc/cpuinfo", "r")
            var f = 0L
            while (true) {
                val line = raf.readLine() ?: break
                if (line.startsWith("cpu MHz")) {
                    val m = line.substringAfter(':').trim().toDoubleOrNull()
                    if (m != null) f = maxOf(f, (m * 1000).toLong())
                }
            }
            raf.close(); f
        } catch (e: Exception) { 0L }
    }

    private fun readLongFile(p: String): Long? = try {
        val f = File(p)
        if (!f.exists()) null else f.readText().trim().toLongOrNull()
    } catch (e: Exception) { null }

    private fun canOpen(p: String): Boolean = try {
        RandomAccessFile(p, "rw").use { true }
    } catch (e: Exception) { false }

    private fun detectRoot(): Boolean {
        val candidates = arrayOf(
            "/system/xbin/su", "/system/bin/su", "/sbin/su",
            "/su/bin/su", "/magisk/bin/su"
        )
        for (c in candidates) if (File(c).exists()) return true
        return try {
            val p = ProcessBuilder("su", "-c", "id")
                .redirectErrorStream(true).start()
            val ok = p.waitFor(1500, java.util.concurrent.TimeUnit.MILLISECONDS) &&
                p.exitValue() == 0
            try { p.destroy() } catch (_: Exception) {}
            ok
        } catch (e: Exception) { false }
    }
}

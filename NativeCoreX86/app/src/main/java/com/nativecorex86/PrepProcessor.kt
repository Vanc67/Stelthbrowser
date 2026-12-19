package com.nativecorex86

import android.os.Handler
import android.os.Looper
import org.json.JSONObject
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Auto-Magic подготовка образа (раздел 3.3 ТЗ).
 *
 * Принимает решение, что делать с файлом, и гоняет нативный prepare
 * в worker-потоке, стреляя прогрессом в UI:
 *   ANALYZE → EXTRACT/DISK → DRIVERS → CONFIG → DONE
 */
object PrepProcessor {

    data class Decision(
        val kind: Int,
        val mode: Int,
        val human: String
    )

    interface Listener {
        fun onProgress(stage: Int, pct: Int, msg: String)
        fun onDone(resultJson: String, decision: Decision)
        fun onError(message: String)
    }

    private val executor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "ncx-prep").apply { priority = Thread.MAX_PRIORITY - 1 }
    }
    private val running = AtomicBoolean(false)
    private val mainHandler = Handler(Looper.getMainLooper())

    /** Прогресс-колбэк, который нативный код вызывает напрямую. */
    private val nativeHandler = object : NativeBridge.ProgressHandler {
        override fun onProgress(stage: Int, pct: Int, msg: String) {
            mainHandler.post { listener?.onProgress(stage, pct, msg) }
        }
    }

    @Volatile
    private var listener: Listener? = null

    fun isRunning(): Boolean = running.get()

    fun classify(path: String): ImageAnalyzer.Result {
        val kt = ImageAnalyzer.analyze(path)
        // Сверяем с нативным анализатором — двойной детектор (часть Auto-Magic)
        val nat = try { NativeBridge.nativeClassify(path) } catch (e: Throwable) { -1 }
        if (nat >= 0 && nat != kt.kind && kt.kind != ImageAnalyzer.KIND_UNKNOWN) {
            // приоритет — нативный (он видит глубже), но логируем расхождение
            return kt.copy(detail = kt.detail + " | native=$nat (divergence)")
        }
        if (kt.kind == ImageAnalyzer.KIND_UNKNOWN && nat > 0) {
            return kt.copy(kind = nat, label = "Определено нативным анализатором")
        }
        return kt
    }

    /** Человекочитаемое решение о конвейере. */
    fun decide(kind: Int, lowMem: Boolean, hw: HardwareScanner.DiagReport): Decision {
        return when (kind) {
            ImageAnalyzer.KIND_LINUX, ImageAnalyzer.KIND_SQUASH, ImageAnalyzer.KIND_EXT4 ->
                Decision(
                    kind, NativeBridge.MODE_CONTAINER,
                    "LiveCD/rootfs → готовим изолированный контейнер (proot/chroot) + " +
                        (if (hw.is64) "Box64" else "Box86") + ", вывод через X11/fb-канал"
                )
            ImageAnalyzer.KIND_WINDOWS_ISO ->
                Decision(
                    kind, if (hw.kvm && hw.abi.startsWith("x86")) NativeBridge.MODE_KVM else NativeBridge.MODE_TCG,
                    "Windows ISO → " + (if (hw.kvm && hw.abi.startsWith("x86"))
                        "путь А: KVM (аппаратно)" else
                        "путь Б: TCG multi-thread JIT + CPU-pinning" ) +
                        ", диск qcow2 (VirtIO, cache=unsafe)" + if (lowMem) ", RAM 384–512 МБ, RGB565" else ""
                )
            ImageAnalyzer.KIND_EXE ->
                Decision(
                    kind, NativeBridge.MODE_BOX_WINE,
                    ".exe → быстрый режим: " + (if (hw.is64) "Box64" else "Box86") +
                        " + Wine поверх нативного Linux-слоя (без ядра Windows)"
                )
            ImageAnalyzer.KIND_DISK ->
                Decision(
                    kind, if (hw.kvm && hw.abi.startsWith("x86")) NativeBridge.MODE_KVM else NativeBridge.MODE_TCG,
                    "Дисковый образ → " + (if (hw.kvm && hw.abi.startsWith("x86")) "KVM" else "Turbo TCG")
                )
            else -> Decision(kind, NativeBridge.MODE_AUTO, "Неизвестный формат — попробуем авто-разбор")
        }
    }

    fun start(
        ctx: android.content.Context,
        srcPath: String,
        kind: Int,
        decision: Decision,
        opts: JSONObject,
        listener: Listener
    ) {
        if (!running.compareAndSet(false, true)) {
            listener.onError("Подготовка уже выполняется")
            return
        }
        this.listener = listener
        NativeBridge.nativeSetProgressHandler(nativeHandler)

        val hw = (ctx as? android.app.Activity)?.let {
            try { HardwareScanner.scan(it) } catch (e: Exception) { null }
        } ?: HardwareScanner.scan(ctx)

        executor.execute {
            try {
                opts.put("lowmem", hw.lowMem)
                opts.put("mode", decision.mode)
                opts.put("ram_mb", hw.ramTotalMB)
                opts.put("big_cores", hw.bigCores)
                opts.put("is64", hw.is64)
                opts.put("abi", hw.abi)
                val res = NativeBridge.nativePrepare(kind, srcPath, opts.toString())
                mainHandler.post {
                    running.set(false)
                    NativeBridge.nativeSetProgressHandler(null)
                    val jo = try { JSONObject(res) } catch (e: Exception) { JSONObject() }
                    if (jo.optBoolean("ok", false)) listener.onDone(res, decision)
                    else listener.onError(jo.optString("error", "Неизвестная ошибка подготовки"))
                }
            } catch (t: Throwable) {
                mainHandler.post {
                    running.set(false)
                    NativeBridge.nativeSetProgressHandler(null)
                    listener.onError(t.message ?: t.javaClass.simpleName)
                }
            }
        }
    }

    fun stageName(stage: Int): String = when (stage) {
        NativeBridge.STAGE_ANALYZE -> "Анализ образа"
        NativeBridge.STAGE_EXTRACT -> "Распаковка файловой системы"
        NativeBridge.STAGE_DISK -> "Создание диска qcow2"
        NativeBridge.STAGE_DRIVERS -> "Внедрение драйверов (VirtIO/VBEMP)"
        NativeBridge.STAGE_CONFIG -> "Конфигурация движка"
        NativeBridge.STAGE_DONE -> "Готово"
        NativeBridge.STAGE_ERROR -> "Ошибка"
        NativeBridge.STAGE_AOT -> "AOT-рекомпиляция x86→ARM"
        else -> "Стадия $stage"
    }
}

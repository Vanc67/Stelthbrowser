package com.nativecorex86

import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.graphics.Color
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.provider.OpenableColumns
import android.view.View
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.ScrollView
import android.widget.TextView
import org.json.JSONObject
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.util.concurrent.Executors

/**
 * Главный экран NativeCoreX86:
 *  1) авто-диагностика при старте (вердикт по железу),
 *  2) выбор файла в один клик (SAF),
 *  3) экран Auto-Magic подготовки с прогрессом,
 *  4) запуск движка + экран гостя + свайп-панель управления,
 *  5) открытое «инженерное меню» для доработок.
 */
class MainActivity : Activity() {

    private lateinit var root: EngineRootLayout
    private lateinit var verdictText: TextView
    private lateinit var diagText: TextView
    private lateinit var statusText: TextView
    private lateinit var prepStage: TextView
    private lateinit var prepBar: ProgressBar
    private lateinit var prepCard: View
    private lateinit var screenCard: View
    private lateinit var screen: EngineScreenView
    private lateinit var engCard: View
    private lateinit var engText: TextView
    private lateinit var engineBtn: TextView
    private lateinit var decisionText: TextView

    private val ui = Handler(Looper.getMainLooper())
    private val io = Executors.newFixedThreadPool(2) { r -> Thread(r, "ncx-io").apply { priority = 7 } }

    private var hw: HardwareScanner.DiagReport? = null
    private var pickedPath: String? = null
    private var pickedName: String = ""
    private var pickedKind = NativeBridge.KIND_UNKNOWN
    private var decision: PrepProcessor.Decision? = null
    private var lastResultJson: String = ""
    private var launched = false
    private var serviceBound = false

    private val statusTick = object : Runnable {
        override fun run() {
            refreshStatus()
            ui.postDelayed(this, 1000)
        }
    }

    private val conn = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, binder: IBinder?) { serviceBound = true }
        override fun onServiceDisconnected(name: ComponentName?) { serviceBound = false }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        try { NativeBridge.nativeInit(applicationInfo.dataDir) } catch (t: Throwable) {}

        root = EngineRootLayout(this)
        root.content = buildContent()
        setContentView(root)

        refreshDiagAsync()
        ui.post { verdictText.text = "⏳ Диагностика устройства…" }

        // Уведомления (Android 13+): просим при первом запуске движка
        requestNotifPermissionIfNeeded()
    }

    /* ————————————————————— UI ————————————————————— */

    private fun buildContent(): View {
        val scroll = ScrollView(this)
        val ll = LinearLayout(this)
        ll.orientation = LinearLayout.VERTICAL
        val pad = UiKit.dp(this, 14)
        ll.setPadding(pad, pad + UiKit.dp(this, 10), pad, pad)
        scroll.addView(ll)

        ll.addView(UiKit.text(this, "NativeCoreX86", 24f, Color.parseColor("#4FC3F7"), bold = true))
        ll.addView(UiKit.text(this, "x86 Linux и Windows — на нативном ядре Android", 13f, Color.parseColor("#9AA0A6")))

        // ——— Диагностика ———
        verdictText = UiKit.text(this, "…", 14f, bold = true)
        diagText = UiKit.text(this, "", 12f, Color.parseColor("#9AA0A6"), mono = true)
        val diagCard = UiKit.cardMulti(this, listOf(
            UiKit.text(this, "Авто-диагностика", 15f, Color.parseColor("#4FC3F7"), bold = true),
            verdictText,
            diagText
        ))
        ll.addView(diagCard)

        // ——— Выбор образа ———
        ll.addView(UiKit.button(this, "Выбрать образ (.iso / .img / .qcow2 / .vmdk / .vhd / .exe)") {
            openFilePicker()
        })
        decisionText = UiKit.text(this, "Файл не выбран. Поддерживаются Linux LiveCD, Windows ISO, .exe и дисковые образы.", 13f, Color.parseColor("#9AA0A6"))
        ll.addView(UiKit.card(this, decisionText))

        // ——— Auto-Magic подготовка ———
        prepStage = UiKit.text(this, "", 13f)
        prepBar = UiKit.progress(this)
        val prepInner = LinearLayout(this)
        prepInner.orientation = LinearLayout.VERTICAL
        prepInner.addView(UiKit.text(this, "Auto-Magic подготовка", 15f, Color.parseColor("#4FC3F7"), bold = true))
        prepInner.addView(prepStage)
        prepInner.addView(prepBar)
        prepCard = UiKit.card(this, prepInner)
        prepCard.visibility = View.GONE
        ll.addView(prepCard)

        // ——— Экран гостя ———
        screen = EngineScreenView(this)
        screen.minimumHeight = UiKit.dp(this, 240)
        val screenInner = LinearLayout(this)
        screenInner.orientation = LinearLayout.VERTICAL
        screenInner.addView(UiKit.text(this, "Экран гостя", 15f, Color.parseColor("#4FC3F7"), bold = true))
        screenInner.addView(screen)
        statusText = UiKit.text(this, "движок: остановлен", 12f, Color.parseColor("#9AA0A6"), mono = true)
        screenInner.addView(statusText)
        engineBtn = UiKit.button(this, "▶ Запустить систему") { onStartEngine() }
        screenInner.addView(engineBtn)
        screenCard = UiKit.card(this, screenInner)
        screenCard.visibility = View.GONE
        ll.addView(screenCard)

        ll.addView(UiKit.text(this,
            "💬 Откройте панель свайпом от левого края: мышь, Ctrl/Alt/Del/Win/F1–F12, снапшот, переключение движка, флаги запуска.",
            12f, Color.parseColor("#6B7280")))

        // ——— Инженерное меню ———
        val engInner = LinearLayout(this)
        engInner.orientation = LinearLayout.VERTICAL
        engInner.addView(UiKit.text(this, "Инженерное меню", 15f, Color.parseColor("#4FC3F7"), bold = true))
        engText = UiKit.text(this, "", 12f, Color.parseColor("#9AA0A6"), mono = true)
        engInner.addView(engText)
        engInner.addView(UiKit.ghostButton(this, "Обновить диагностику") { refreshDiagAsync() })
        engInner.addView(UiKit.ghostButton(this, "Скопировать отчёт диагностики") { exportDiag() })
        engInner.addView(UiKit.ghostButton(this, "Скопировать статус движка") {
            try {
                copyToClipboard("ncx-status", NativeBridge.nativeStatus())
                UiKit.toast(this, "Статус скопирован")
            } catch (t: Throwable) { UiKit.toast(this, "Ошибка: ${t.message}") }
        })
        engInner.addView(UiKit.ghostButton(this, "Открыть/закрыть панель управления") {
            if (root.isPanelOpen()) root.closePanel() else root.openPanel()
        })
        engCard = UiKit.card(this, engInner)
        engCard.visibility = View.GONE
        ll.addView(engCard)

        ll.addView(UiKit.ghostButton(this, "☰ Инженерное меню") {
            engCard.visibility = if (engCard.visibility == View.GONE) View.VISIBLE else View.GONE
        })

        return scroll
    }

    /* ————————————————————— диагностика ————————————————————— */

    private fun refreshDiagAsync() {
        verdictText.text = "⏳ Диагностика устройства…"
        io.execute {
            val rep = try { HardwareScanner.scan(this@MainActivity) } catch (e: Exception) { null }
            val nativeDiag = try { NativeBridge.nativeDiag() } catch (t: Throwable) { "{}" }
            ui.post {
                if (rep != null) {
                    hw = rep
                    verdictText.text = rep.verdict
                    diagText.text = rep.details + "\nNative: " + nativeDiag
                } else {
                    verdictText.text = "⚠ Диагностика не удалась"
                }
                refreshEngineering()
            }
        }
    }

    private fun refreshEngineering() {
        val dataDir = applicationInfo.dataDir
        val bins = listOf("proot", "box64", "box86", "qemu-system-x86_64", "qemu-img", "wine", "unsquashfs", "Xwayland")
        val binDir = File(dataDir, "files/engine/bin")
        val table = bins.joinToString("\n") { b ->
            val f = File(binDir, b)
            (if (f.exists() && f.canExecute()) "  ✔ " else "  ✖ ") + b
        }
        val lines = buildString {
            appendLine("dataDir: $dataDir")
            appendLine("Бинарники движка в files/engine/bin:")
            appendLine(table)
            appendLine("Подсказка: положите box64/proot/qemu сюда же (см. assets/engine/README.txt)")
            val mode = when (root.panel.modeOverride) {
                NativeBridge.MODE_CONTAINER -> "контейнер (принудительно)"
                NativeBridge.MODE_TCG -> "полная эмуляция (принудительно)"
                else -> "авто"
            }
            appendLine("Режим движка: $mode")
        }
        engText.text = lines
    }

    private fun exportDiag() {
        val sb = StringBuilder()
        hw?.let { sb.append(it.details).append('\n').append(it.verdict).append('\n') }
        try { sb.append("nativeDiag: ").append(NativeBridge.nativeDiag()).append('\n') } catch (t: Throwable) {}
        try { sb.append("status: ").append(NativeBridge.nativeStatus()) } catch (t: Throwable) {}
        copyToClipboard("ncx-diag", sb.toString())
        UiKit.toast(this, "Отчёт диагностики в буфере обмена")
    }

    /* ————————————————————— выбор файла ————————————————————— */

    private fun openFilePicker() {
        val i = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
            putExtra(Intent.EXTRA_MIME_TYPES, arrayOf(
                "application/x-iso9660-image", "application/octet-stream",
                "application/x-qemu-disk", "application/x-vmdk", "application/x-vhd",
                "application/vnd.microsoft.portable-executable", "*/*"
            ))
        }
        try { startActivityForResult(i, REQ_PICK) } catch (e: Exception) {
            // старые устройства: обычный файловый менеджер
            val i2 = Intent(Intent.ACTION_GET_CONTENT).apply { addCategory(Intent.CATEGORY_OPENABLE); type = "*/*" }
            startActivityForResult(i2, REQ_PICK)
        }
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != REQ_PICK || resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        try {
            contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        } catch (e: Exception) { /* необязательно */ }

        io.execute {
            val name = queryDisplayName(uri) ?: uri.lastPathSegment ?: "образ"
            val path = materialize(uri)
            ui.post {
                if (path == null) {
                    UiKit.toast(this, "Не удалось открыть файл")
                    return@post
                }
                pickedPath = path
                pickedName = name
                onFilePicked(path, name)
            }
        }
    }

    /** Возвращает путь, по которому нативный движок читает файл (/proc/self/fd/N). */
    private fun materialize(uri: Uri): String? {
        return try {
            val pfd = contentResolver.openFileDescriptor(uri, "r") ?: return null
            val fd = pfd.detachFd()  // fd остаётся открытым в процессе — путь валиден для движка
            "/proc/self/fd/$fd"
        } catch (e: Exception) {
            // fallback: копия в каталог приложения
            try {
                val out = File(filesDir, "uploads/" + (uri.lastPathSegment ?: "image.bin"))
                out.parentFile?.mkdirs()
                contentResolver.openInputStream(uri)?.use { input ->
                    FileOutputStream(out).use { output -> input.copyTo(output) }
                } ?: return null
                out.absolutePath
            } catch (e2: Exception) { null }
        }
    }

    private fun queryDisplayName(uri: Uri): String? = try {
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) c.getString(0) else null
        }
    } catch (e: Exception) { null }

    /* ————————————————————— Auto-Magic ————————————————————— */

    private fun onFilePicked(path: String, name: String) {
        prepCard.visibility = View.VISIBLE
        prepBar.progress = 0
        prepStage.text = "Анализ файла: $name"

        io.execute {
            val res = PrepProcessor.classify(path)
            ui.post {
                pickedKind = res.kind
                val h = hw
                val dec = PrepProcessor.decide(
                    res.kind,
                    h?.lowMem ?: false,
                    h ?: syntheticDiag()
                )
                decision = dec
                decisionText.text = buildString {
                    appendLine("Файл: $name")
                    appendLine("Тип: ${res.kindName}")
                    appendLine("Архитектура: ${res.arch}, загрузка: ${res.boot}")
                    appendLine("Метки: ${res.detail}")
                    appendLine("Решение Auto-Magic: ${dec.human}")
                }
                prepStage.text = "Готов к подготовке → стадия «${PrepProcessor.stageName(NativeBridge.STAGE_ANALYZE)}»"
                prepBar.progress = 5
                // Сразу запускаем подготовку («показывает прогресс и сразу запускает систему»)
                startPreparation(path)
            }
        }
    }

    private fun syntheticDiag(): HardwareScanner.DiagReport {
        // если диагностика ещё идёт — консервативный профиль
        return HardwareScanner.DiagReport(
            Build_ABIS, Build_ABIS_LIST, true, 4, 2, 0, 0,
            2048, 1024, false, false, false, false, true, true, -1,
            "Ожидание диагностики…", ""
        )
    }

    private val Build_ABIS: String
        get() = android.os.Build.CPU_ABI
    private val Build_ABIS_LIST: List<String>
        get() = android.os.Build.SUPPORTED_ABIS.toList()

    private fun startPreparation(path: String) {
        val dec = decision ?: return
        prepCard.visibility = View.VISIBLE
        val h = hw
        val opts = JSONObject()
        // Размер диска под Windows: 384–512 МБ RAM ↔ лёгкий диск под 1 ГБ-устройства
        opts.put("disk_gb", if (h?.lowMem == true) 8 else 16)
        opts.put("name", pickedName)

        PrepProcessor.start(this, path, pickedKind, dec, opts, object : PrepProcessor.Listener {
            override fun onProgress(stage: Int, pct: Int, msg: String) {
                prepBar.progress = pct
                prepStage.text = "[$pct%] ${PrepProcessor.stageName(stage)}: $msg"
            }

            override fun onDone(resultJson: String, decision: PrepProcessor.Decision) {
                lastResultJson = resultJson
                prepBar.progress = 100
                prepStage.text = "✓ Подготовка завершена — запускаем движок"
                startEngineNow(decision)
            }

            override fun onError(message: String) {
                prepStage.text = "✗ Ошибка: $message"
                prepBar.progress = 0
                UiKit.toast(this@MainActivity, "Ошибка подготовки: $message")
            }
        })
    }

    /* ————————————————————— запуск движка ————————————————————— */

    private fun onStartEngine() {
        val dec = decision ?: run {
            UiKit.toast(this, "Сначала выберите образ")
            return
        }
        startEngineNow(dec)
    }

    private fun startEngineNow(dec: PrepProcessor.Decision) {
        val path = pickedPath ?: return
        requestNotifPermissionIfNeeded()
        EngineService.start(this)
        bindService(Intent(this, EngineService::class.java), conn, Context.BIND_AUTO_CREATE)

        io.execute {
            val mode = if (root.panel.modeOverride != NativeBridge.MODE_AUTO) root.panel.modeOverride else dec.mode
            val opts = try { JSONObject(lastResultJson) } catch (e: Exception) { JSONObject() }
            var pid = -1L
            try { pid = NativeBridge.nativeLaunch(mode, path, opts.toString()) } catch (t: Throwable) {
                ui.post { statusText.text = "✗ запуск: ${t.message}" }
            }
            ui.post {
                if (pid > 0) {
                    launched = true
                    screenCard.visibility = View.VISIBLE
                    screenCard.bringToFront()
                    statusText.text = "движок запущен, pid=$pid, режим=${modeName(mode)}"
                    engineBtn.text = "⏹ Остановить систему"
                    engineBtn.setOnClickListener { stopEngine() }
                    ui.post(statusTick)
                    UiKit.toast(this@MainActivity, "Движок запущен ✓ свайп слева — панель управления")
                } else if (pid == 0L) {
                    screenCard.visibility = View.VISIBLE
                    statusText.text = "✓ синхронная подготовка выполнена (без дочернего процесса)"
                } else {
                    statusText.text = "✗ ошибка запуска, см. nativeStatus"
                    io.execute {
                        val st = try { NativeBridge.nativeStatus() } catch (t: Throwable) { "{}" }
                        ui.post { statusText.text = "ошибка: $st" }
                    }
                }
            }
        }
    }

    private fun modeName(m: Int) = when (m) {
        NativeBridge.MODE_CONTAINER -> "контейнер L1"
        NativeBridge.MODE_KVM -> "KVM L2A"
        NativeBridge.MODE_TCG -> "TCG L2B"
        NativeBridge.MODE_BOX_WINE -> "Box+Wine L2C"
        else -> "авто"
    }

    private fun stopEngine() {
        io.execute {
            try { NativeBridge.nativeStop() } catch (t: Throwable) {}
            ui.post {
                launched = false
                ui.removeCallbacks(statusTick)
                engineBtn.text = "▶ Запустить систему"
                engineBtn.setOnClickListener { onStartEngine() }
                statusText.text = "движок: остановлен"
                EngineService.stop(this)
            }
        }
    }

    private fun refreshStatus() {
        io.execute {
            val st = try { NativeBridge.nativeStatus() } catch (t: Throwable) { """{"running":false}""" }
            ui.post {
                try {
                    val jo = JSONObject(st)
                    val rss = jo.optLong("rss_mb", 0)
                    val fps = jo.optInt("fps", 0)
                    val frame = jo.optInt("frame", 0)
                    val err = jo.optString("error", "")
                    statusText.text = buildString {
                        append(if (jo.optBoolean("running", false)) "▶" else "■")
                        append(" pid=").append(jo.optLong("pid", 0))
                        append(" | RSS=").append(rss).append("МБ")
                        append(" | кадр=").append(frame)
                        if (fps > 0) append(" (").append(fps).append(" fps)")
                        if (err.isNotEmpty()) append(" | ").append(err)
                    }
                    EngineService.instance?.updateNotification(
                        "NativeCoreX86 — " + (if (jo.optBoolean("running", false)) "движок активен" else "ожидание"),
                        statusText.text.toString()
                    )
                } catch (e: Exception) { /* ignore */ }
            }
        }
    }

    /* ————————————————————— misc ————————————————————— */

    private fun copyToClipboard(label: String, text: String) {
        val cm = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        cm.setPrimaryClip(ClipData.newPlainText(label, text))
    }

    private fun requestNotifPermissionIfNeeded() {
        if (android.os.Build.VERSION.SDK_INT >= 33) {
            try {
                if (checkSelfPermission("android.permission.POST_NOTIFICATIONS") !=
                    android.content.pm.PackageManager.PERMISSION_GRANTED
                ) {
                    requestPermissions(arrayOf("android.permission.POST_NOTIFICATIONS"), 101)
                }
            } catch (t: Throwable) { /* ignore */ }
        }
    }

    override fun onResume() {
        super.onResume()
        root.panel.restore()
        refreshEngineering()
    }

    override fun onDestroy() {
        ui.removeCallbacksAndMessages(null)
        if (serviceBound) { try { unbindService(conn) } catch (e: Exception) {} }
        super.onDestroy()
    }

    companion object {
        private const val REQ_PICK = 1001
    }
}

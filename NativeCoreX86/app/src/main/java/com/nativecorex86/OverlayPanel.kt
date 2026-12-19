package com.nativecorex86

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.RadioGroup
import android.widget.TextView
import org.json.JSONObject

/**
 * Боковая панель управления поверх экрана ОС (раздел 3.4 ТЗ).
 *
 * Открывается свайпом от левого края:
 *  - режим мыши (Тачпад / Прямой клик)
 *  - системная клавиатура: Ctrl, Alt, Del, Win, F1–F12, Esc, Tab, Enter, стрелки
 *  - снапшот «за 2 секунды» (замер времени на кнопке)
 *  - переключение движка (контейнер / полная эмуляция / авто)
 *  - редактор флагов запуска
 */
class OverlayPanel(context: Context) : LinearLayout(context) {

    private val mouseGroup: RadioGroup
    private val engineGroup: RadioGroup
    private val flagsEdit: EditText
    private val snapInfo: TextView
    private val latches = mutableSetOf<String>()

    /** true = прямой клик (абсолютные координаты), false = тачпад */
    @Volatile var directMouse: Boolean = false
        private set

    /** NativeBridge.MODE_AUTO / MODE_CONTAINER / MODE_TCG — перекрытие выбора */
    @Volatile var modeOverride: Int = NativeBridge.MODE_AUTO
        private set

    var onCloseRequest: (() -> Unit)? = null

    init {
        orientation = VERTICAL
        setBackgroundColor(Color.parseColor("#10141A"))
        setPadding(UiKit.dp(context, 16), UiKit.dp(context, 14), UiKit.dp(context, 16), UiKit.dp(context, 14))

        addView(UiKit.text(context, "Панель управления NCX", 17f, Color.parseColor("#4FC3F7"), bold = true))

        // ——— Режим мыши ———
        addView(sectionLabel("Режим мыши"))
        mouseGroup = RadioGroup(context)
        mouseGroup.orientation = RadioGroup.HORIZONTAL
        mouseGroup.addView(radioBtn("Тачпад", checked = true) { setMouse(false) })
        mouseGroup.addView(radioBtn("Прямой клик", checked = false) { setMouse(true) })
        addView(mouseGroup)

        // ——— Системная клавиатура ———
        addView(sectionLabel("Системные клавиши"))
        addView(keyRow(listOf("ctrl", "alt", "shift", "meta", "esc", "tab")))
        addView(keyRow(listOf("ctrl-alt-delete", "f1", "f2", "f3", "f4", "f5")))
        addView(keyRow(listOf("f6", "f7", "f8", "f9", "f10", "f11", "f12")))
        addView(keyRow(listOf("ret", "space", "up", "down", "left", "right")))
        val latchHint = UiKit.text(context, "Клавиши Ctrl/Alt/Shift/Win — защёлкиваются и комбинируются со следующей.", 11f, Color.parseColor("#6B7280"))
        addView(latchHint)

        // ——— Снапшот ———
        addView(sectionLabel("Снапшот состояния"))
        val snapRow = LinearLayout(context)
        snapRow.addView(UiKit.ghostButton(context, "💾 Сохранить") { doSnapshot(true) })
        snapRow.addView(UiKit.ghostButton(context, "↺ Восстановить") { doSnapshot(false) })
        addView(snapRow)
        snapInfo = UiKit.text(context, "не выполнялся", 11f, Color.parseColor("#9AA0A6"))
        addView(snapInfo)

        // ——— Переключение движка ———
        addView(sectionLabel("Движок"))
        engineGroup = RadioGroup(context)
        engineGroup.orientation = RadioGroup.VERTICAL
        engineGroup.addView(radioBtn("Авто (по образу и диагностике)", checked = true) {
            modeOverride = NativeBridge.MODE_AUTO
            persistMode()
        })
        engineGroup.addView(radioBtn("Нативный контейнер (L1: proot+Box86/64)", checked = false) {
            modeOverride = NativeBridge.MODE_CONTAINER
            persistMode()
        })
        engineGroup.addView(radioBtn("Полная эмуляция (L2: QEMU KVM/TCG)", checked = false) {
            modeOverride = NativeBridge.MODE_TCG
            persistMode()
        })
        addView(engineGroup)

        // ——— Флаги запуска ———
        addView(sectionLabel("Флаги запуска (JSON)"))
        flagsEdit = UiKit.input(
            context, "{}",
            """{"accel":"auto","smp":"auto","vga":"std","extra":""}"""
        )
        addView(flagsEdit)
        addView(UiKit.ghostButton(context, "Применить флаги") { applyFlags() })

        addView(UiKit.ghostButton(context, "Закрыть панель") { onCloseRequest?.invoke() })
    }

    /* ———————————————————— поведение ———————————————————— */

    private fun sectionLabel(s: String): TextView {
        val t = UiKit.text(context, s, 12f, Color.parseColor("#9AA0A6"), bold = true)
        val lp = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT)
        lp.topMargin = UiKit.dp(context, 12)
        t.layoutParams = lp
        return t
    }

    private fun radioBtn(label: String, checked: Boolean, onCheck: () -> Unit): RadioButton {
        val r = RadioButton(context)
        r.text = label
        r.setTextColor(Color.parseColor("#E8EAED"))
        r.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 13f)
        r.isChecked = checked
        r.setOnCheckedChangeListener { _, isChecked -> if (isChecked) onCheck() }
        return r
    }

    private fun keyRow(keys: List<String>): LinearLayout {
        val row = LinearLayout(context)
        row.orientation = LinearLayout.HORIZONTAL
        val lp = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT)
        lp.topMargin = UiKit.dp(context, 4)
        row.layoutParams = lp
        for (k in keys) {
            val b = Button(context)
            b.text = when (k) {
                "ctrl" -> "Ctrl"; "alt" -> "Alt"; "shift" -> "Shift"
                "meta" -> "Win"; "esc" -> "Esc"; "tab" -> "Tab"
                "ret" -> "Enter"; "space" -> "Space"
                "ctrl-alt-delete" -> "Ctrl+Alt+Del"
                "up" -> "↑"; "down" -> "↓"; "left" -> "←"; "right" -> "→"
                else -> k.uppercase()
            }
            b.textSize = 11f
            b.setPadding(0, 0, 0, 0)
            val one = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
            one.setMargins(2, 0, 2, 0)
            b.layoutParams = one
            b.setOnClickListener { pressKey(k) }
            row.addView(b)
        }
        return row
    }

    private fun setMouse(direct: Boolean) {
        directMouse = direct
        try { NativeBridge.nativeMouseMode(direct) } catch (t: Throwable) {}
        prefs().edit().putBoolean("mouse_direct", direct).apply()
    }

    private fun pressKey(key: String) {
        val isLatch = key in setOf("ctrl", "alt", "shift", "meta")
        if (isLatch) {
            if (key in latches) latches.remove(key) else latches.add(key)
            UiKit.toast(context, "Модификаторы: " + (if (latches.isEmpty()) "нет" else latches.joinToString("+")))
            return
        }
        // Результат: "ctrl+alt+del"-подобная строка; нативный слой нормализует
        // под конкретный бэкенд (QMP sendkey принимает дефисы, X — плюсы).
        val combo = buildCombo() + key
        try {
            NativeBridge.nativeSendKey(combo)
            UiKit.toast(context, "⌨ $combo")
        } catch (t: Throwable) {
            UiKit.toast(context, "Клавиши недоступны: движок не запущен")
        }
        // одиночные модификаторы не «залипают» после обычной клавиши
        latches.clear()
    }

    private fun buildCombo(): String {
        val parts = mutableListOf<String>()
        if ("ctrl" in latches) parts.add("ctrl")
        if ("alt" in latches) parts.add("alt")
        if ("shift" in latches) parts.add("shift")
        if ("meta" in latches) parts.add("meta")
        return if (parts.isEmpty()) "" else parts.joinToString("+") + "+"
    }

    private fun doSnapshot(save: Boolean) {
        val t0 = System.currentTimeMillis()
        try {
            val res = NativeBridge.nativeSnapshot(save, "ncx_" + t0)
            val ms = System.currentTimeMillis() - t0
            val ok = try { JSONObject(res).optBoolean("ok", false) } catch (e: Exception) { false }
            snapInfo.text = (if (ok) "✓ выполнено" else "✗ ошибка") + " за $ms мс  " +
                if (ms < 2000) "«< 2 c» ✓" else "(цель — 2 с)"
            snapInfo.setTextColor(if (ok) Color.parseColor("#81C784") else Color.parseColor("#E57373"))
        } catch (t: Throwable) {
            snapInfo.text = "✗ " + (t.message ?: "движок не запущен")
            snapInfo.setTextColor(Color.parseColor("#E57373"))
        }
    }

    private fun applyFlags() {
        try {
            JSONObject(flagsEdit.text.toString()) // валидация
            NativeBridge.nativeSetFlags(flagsEdit.text.toString())
            prefs().edit().putString("flags_json", flagsEdit.text.toString()).apply()
            UiKit.toast(context, "Флаги применены")
        } catch (e: Exception) {
            UiKit.toast(context, "Некорректный JSON: ${e.message}")
        }
    }

    private fun persistMode() {
        prefs().edit().putInt("mode_override", modeOverride).apply()
        try { NativeBridge.nativeSetFlags(JSONObject().put("mode_override", modeOverride).toString()) } catch (t: Throwable) {}
        UiKit.toast(context, "Режим движка: " + when (modeOverride) {
            NativeBridge.MODE_CONTAINER -> "нативный контейнер"
            NativeBridge.MODE_TCG -> "полная эмуляция"
            else -> "авто"
        })
    }

    private fun prefs() = context.getSharedPreferences("ncx", Context.MODE_PRIVATE)

    fun restore() {
        directMouse = prefs().getBoolean("mouse_direct", false)
        modeOverride = prefs().getInt("mode_override", NativeBridge.MODE_AUTO)
        flagsEdit.setText(prefs().getString("flags_json", flagsEdit.text.toString()))
        when (modeOverride) {
            NativeBridge.MODE_CONTAINER -> engineGroup.check(engineGroup.getChildAt(1).id)
            NativeBridge.MODE_TCG -> engineGroup.check(engineGroup.getChildAt(2).id)
            else -> engineGroup.check(engineGroup.getChildAt(0).id)
        }
        (mouseGroup.getChildAt(if (directMouse) 1 else 0) as RadioButton).isChecked = true
        try { NativeBridge.nativeMouseMode(directMouse) } catch (t: Throwable) {}
    }
}

/**
 * Корневой контейнер с жестом «свайп от левого края» и подложкой-экраном гостя.
 */
class EngineRootLayout(context: Context) : FrameLayout(context) {

    val panel = OverlayPanel(context)
    var content: View? = null
        set(v) {
            field?.let { removeView(it) }
            field = v
            if (v != null) addView(v, 0)
        }

    private var dragging = false
    private var startX = 0f
    private var startTx = 0f
    private val edge = UiKit.dp(context, 48)
    private val panelW = UiKit.dp(context, 300)
    private val settle = 0.4f

    init {
        val lp = LayoutParams(panelW, LayoutParams.MATCH_PARENT)
        lp.gravity = android.view.Gravity.START
        panel.layoutParams = lp
        panel.translationX = -panelW.toFloat()
        addView(panel)
        panel.onCloseRequest = { closePanel() }
    }

    fun openPanel() {
        panel.translationX = 0f
        panel.restore()
    }

    fun closePanel() { panel.translationX = -panelW.toFloat() }

    fun isPanelOpen(): Boolean = panel.translationX > -panelW / 2f

    override fun onInterceptTouchEvent(ev: MotionEvent): Boolean {
        when (ev.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                // Жест «свайп от левого края» открывает/закрывает панель;
                // касания самой панели не перехватываются (кнопки работают).
                startX = ev.x
                dragging = ev.x < edge
                if (dragging) { startTx = panel.translationX; return true }
            }
        }
        return super.onInterceptTouchEvent(ev)
    }

    override fun onTouchEvent(ev: MotionEvent): Boolean {
        if (!dragging) return super.onTouchEvent(ev)
        when (ev.actionMasked) {
            MotionEvent.ACTION_MOVE -> {
                val tx = (startTx + (ev.x - startX)).coerceIn(-panel.width.toFloat(), 0f)
                panel.translationX = tx
                return true
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                dragging = false
                val openPx = panel.width * settle
                if (-panel.translationX < panel.width - openPx) {
                    openPanel()
                } else closePanel()
                return true
            }
        }
        return super.onTouchEvent(ev)
    }
}

/**
 * Отображение кадров гостя из нативного shared-memory буфера (RGB565 → ARGB).
 * Прямой путь рендеринга без VNC (раздел 1, путь «SDL2 / Shared Memory»).
 */
class EngineScreenView(context: Context) : View(context) {
    private var pixels: IntArray = IntArray(0)
    private var bitmap: android.graphics.Bitmap? = null
    private var w = 0
    private var h = 0
    private val paint = Paint()
    private var running = true

    init { postInvalidateOnAnimation() }

    override fun onDraw(canvas: Canvas) {
        if (!running) return
        var frame = -1
        try {
            val info = NativeBridge.nativeFbInfo()
            if (info.isNotEmpty()) {
                val jo = JSONObject(info)
                val nw = jo.optInt("w", 0); val nh = jo.optInt("h", 0)
                if (nw in 1..4096 && nh in 1..4096) {
                    if (nw != w || nh != h) {
                        w = nw; h = nh; pixels = IntArray(w * h)
                        bitmap = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888)
                    }
                    frame = NativeBridge.nativeFbRender(pixels)
                    val bmp = bitmap
                    if (frame >= 0 && bmp != null) {
                        bmp.setPixels(pixels, 0, w, 0, 0, w, h)
                        canvas.drawBitmap(bmp, 0f, 0f, paint)
                    }
                }
            }
        } catch (t: Throwable) { /* движок остановлен */ }

        if (frame < 0) {
            canvas.drawColor(Color.parseColor("#0E1116"))
            val p = Paint().apply {
                color = Color.parseColor("#6B7280"); textSize = UiKit.dp(context, 14).toFloat()
                isAntiAlias = true
            }
            canvas.drawText("Экран гостя: ожидание кадров…", UiKit.dp(context, 16).toFloat(), UiKit.dp(context, 28).toFloat(), p)
        }
        postInvalidateOnAnimation()
    }

    override fun onDetachedFromWindow() { running = false; super.onDetachedFromWindow() }
}

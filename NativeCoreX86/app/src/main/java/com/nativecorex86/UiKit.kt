package com.nativecorex86

import android.app.AlertDialog
import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView

/**
 * Мини-UI-кит: программные вьюхи без ресурсных layout.
 * (В APK нет AndroidX — только framework-виджеты, чтобы движок ставился
 *  на любые устройства, включая старые 1 ГБ ARMv7.)
 */
object UiKit {

    fun dp(ctx: Context, v: Int): Int =
        TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP, v.toFloat(), ctx.resources.displayMetrics
        ).toInt()

    fun sp(ctx: Context, v: Float): Float =
        TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_SP, v, ctx.resources.displayMetrics
        )

    fun text(
        ctx: Context, s: String, sizeSp: Float = 14f, color: Int = Color.parseColor("#E8EAED"),
        bold: Boolean = false, mono: Boolean = false
    ): TextView {
        val t = TextView(ctx)
        t.text = s
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        t.setTextColor(color)
        if (bold) t.typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        if (mono) t.typeface = Typeface.MONOSPACE
        t.setLineSpacing(0f, 1.15f)
        return t
    }

    fun button(ctx: Context, label: String, onClick: (View) -> Unit): TextView {
        val b = TextView(ctx)
        b.text = label
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
        b.setTextColor(Color.parseColor("#0E1116"))
        b.setBackgroundColor(Color.parseColor("#4FC3F7"))
        b.gravity = Gravity.CENTER
        b.setPadding(dp(ctx, 14), dp(ctx, 10), dp(ctx, 14), dp(ctx, 10))
        b.setOnClickListener(onClick)
        val td = GradientDrawable().apply {
            cornerRadius = dp(ctx, 8).toFloat()
            setColor(Color.parseColor("#4FC3F7"))
        }
        b.background = td
        return b
    }

    fun ghostButton(ctx: Context, label: String, onClick: (View) -> Unit): TextView {
        val b = TextView(ctx)
        b.text = label
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
        b.setTextColor(Color.parseColor("#4FC3F7"))
        b.gravity = Gravity.CENTER
        b.setPadding(dp(ctx, 12), dp(ctx, 8), dp(ctx, 12), dp(ctx, 8))
        b.background = GradientDrawable().apply {
            cornerRadius = dp(ctx, 8).toFloat()
            setColor(Color.parseColor("#1B2028"))
            setStroke(dp(ctx, 1), Color.parseColor("#39404A"))
        }
        b.setOnClickListener(onClick)
        return b
    }

    fun card(ctx: Context, child: View): LinearLayout {
        val ll = LinearLayout(ctx)
        ll.orientation = LinearLayout.VERTICAL
        ll.setPadding(dp(ctx, 14), dp(ctx, 12), dp(ctx, 14), dp(ctx, 12))
        ll.background = GradientDrawable().apply {
            cornerRadius = dp(ctx, 12).toFloat()
            setColor(Color.parseColor("#151A21"))
            setStroke(dp(ctx, 1), Color.parseColor("#262D36"))
        }
        val lp = LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT
        )
        lp.bottomMargin = dp(ctx, 10)
        ll.layoutParams = lp
        ll.addView(child)
        return ll
    }

    fun cardMulti(ctx: Context, children: List<View>): LinearLayout {
        val c = card(ctx, children.first())
        for (i in 1 until children.size) c.addView(children[i])
        return c
    }

    fun input(ctx: Context, hint: String, text: String = ""): EditText {
        val e = EditText(ctx)
        e.hint = hint
        e.setText(text)
        e.setTextColor(Color.parseColor("#E8EAED"))
        e.setHintTextColor(Color.parseColor("#6B7280"))
        e.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
        e.background = GradientDrawable().apply {
            cornerRadius = dp(ctx, 8).toFloat()
            setColor(Color.parseColor("#0E1116"))
            setStroke(dp(ctx, 1), Color.parseColor("#39404A"))
        }
        e.setPadding(dp(ctx, 10), dp(ctx, 8), dp(ctx, 10), dp(ctx, 8))
        e.isSingleLine = false
        e.maxLines = 6
        return e
    }

    fun progress(ctx: Context): ProgressBar {
        val p = ProgressBar(ctx, null, android.R.attr.progressBarStyleHorizontal)
        p.max = 100
        p.progress = 0
        val lp = LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, dp(ctx, 18)
        )
        lp.topMargin = dp(ctx, 6)
        lp.bottomMargin = dp(ctx, 6)
        p.layoutParams = lp
        return p
    }

    fun toast(ctx: Context, s: String) {
        android.widget.Toast.makeText(ctx, s, android.widget.Toast.LENGTH_SHORT).show()
    }

    fun confirm(ctx: Context, title: String, msg: String, onOk: () -> Unit) {
        AlertDialog.Builder(ctx)
            .setTitle(title)
            .setMessage(msg)
            .setPositiveButton("Да") { _, _ -> onOk() }
            .setNegativeButton("Отмена", null)
            .show()
    }
}

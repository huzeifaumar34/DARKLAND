package dev.darkland

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import kotlin.math.abs

/** The panel that slides in from the left, over the terminal. Opened by ☰ or a swipe from the edge. */
@SuppressLint("ViewConstructor")
internal class Drawer(context: Context, content: View, private val fill: Drawer.() -> Unit) : FrameLayout(context) {
    private val density = resources.displayMetrics.density
    private fun dp(value: Int) = (value * density).toInt()
    private val items = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
    private val panel = ScrollView(context).apply {
        setBackgroundColor(Color.rgb(24, 27, 32))
        isClickable = true
        fitsSystemWindows = true
        addView(items)
    }
    private val scrim = View(context).apply {
        setBackgroundColor(Color.argb(150, 0, 0, 0))
        setOnClickListener { close() }
    }
    private val panelWidth = minOf(dp(300), resources.displayMetrics.widthPixels * 4 / 5)
    private var downX = 0f
    private var downY = 0f
    var isOpen = false
        private set
    /** How many sessions the panel currently lists. */
    var sessionCount = 0

    init {
        addView(content, LayoutParams(-1, -1))
        addView(scrim, LayoutParams(-1, -1))
        addView(panel, LayoutParams(panelWidth, -1, Gravity.START))
        scrim.visibility = GONE
        panel.visibility = GONE
    }

    fun open() {
        refresh()
        isOpen = true
        scrim.visibility = VISIBLE
        panel.visibility = VISIBLE
        panel.translationX = -panelWidth.toFloat()
        panel.animate().translationX(0f).setDuration(160).withEndAction(null).start()
    }

    fun close() {
        if (!isOpen) return
        isOpen = false
        scrim.visibility = GONE
        panel.animate().translationX(-panelWidth.toFloat()).setDuration(130)
            .withEndAction { if (!isOpen) panel.visibility = GONE }.start()
    }

    fun refresh() {
        items.removeAllViews()
        fill()
    }

    fun heading(text: String) = row(text, size = 12f, color = Color.rgb(140, 148, 160))

    fun row(text: String, selected: Boolean = false, size: Float = 16f, color: Int = Color.WHITE,
            onLongClick: (() -> Unit)? = null, onClick: (() -> Unit)? = null) {
        val view = TextView(context).apply {
            this.text = text
            textSize = size
            setTextColor(if (selected) Color.rgb(0, 229, 160) else color)
            if (selected) typeface = Typeface.DEFAULT_BOLD
            setPadding(dp(20), dp(if (onClick == null) 18 else 13), dp(16), dp(if (onClick == null) 4 else 13))
            if (onClick != null) {
                val ripple = android.util.TypedValue()
                context.theme.resolveAttribute(android.R.attr.selectableItemBackground, ripple, true)
                setBackgroundResource(ripple.resourceId)
                setOnClickListener { onClick() }
            }
            if (onLongClick != null) setOnLongClickListener { onLongClick(); true }
        }
        items.addView(view, LinearLayout.LayoutParams(-1, -2))
    }

    override fun onInterceptTouchEvent(event: MotionEvent): Boolean {
        if (isOpen) return false
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> { downX = event.x; downY = event.y }
            MotionEvent.ACTION_MOVE -> {
                val dx = event.x - downX
                if (downX < dp(24) && dx > 2 * ViewConfiguration.get(context).scaledTouchSlop &&
                    dx > 2 * abs(event.y - downY)) {
                    open()
                    return true // the terminal gets a cancel and the gesture ends here
                }
            }
        }
        return false
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent) = isOpen
}

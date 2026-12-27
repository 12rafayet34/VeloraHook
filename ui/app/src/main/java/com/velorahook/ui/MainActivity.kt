package com.velorahook.ui

import android.os.Bundle
import android.view.Gravity
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.Button
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity

/**
 * Velora Hook manager — works like Vector's ui.apk:
 *  - shows whether the hook is loaded
 *  - enables / disables the module and picks the scope (System Framework / GMS / Maps)
 *  - saves config.conf and offers a soft reboot
 */
class MainActivity : AppCompatActivity() {

    private lateinit var txtStatus: TextView
    private lateinit var swEnabled: Switch
    private val boxes = LinkedHashMap<String, CheckBox>()
    private var cfg = HookConfig.Model()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val pad = (resources.displayMetrics.density * 18).toInt()
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
        }

        root.addView(TextView(this).apply {
            text = "VELORA HOOK"
            textSize = 22f
            setTypeface(typeface, android.graphics.Typeface.BOLD)
        })

        txtStatus = TextView(this).apply {
            textSize = 14f
            setPadding(0, pad / 3, 0, pad)
        }
        root.addView(txtStatus)

        swEnabled = Switch(this).apply { text = "Enable module"; textSize = 16f }
        root.addView(swEnabled)

        root.addView(TextView(this).apply {
            text = "\nScope (targets)"
            textSize = 13f
        })

        HookConfig.KNOWN.forEach { (pkg, label) ->
            val cb = CheckBox(this).apply { text = label; textSize = 15f }
            boxes[pkg] = cb
            root.addView(cb)
        }

        root.addView(Button(this).apply {
            text = "SAVE"
            setOnClickListener { save() }
        })

        root.addView(Button(this).apply {
            text = "SOFT REBOOT"
            setOnClickListener { askReboot() }
        })

        root.addView(Button(this).apply {
            text = "REFRESH STATUS"
            setOnClickListener { loadConfig(); refreshStatus() }
        })

        setContentView(ScrollView(this).apply { addView(root) })

        loadConfig()
        refreshStatus()
    }

    override fun onResume() {
        super.onResume()
        refreshStatus()
    }

    private fun loadConfig() {
        cfg = HookConfig.load()
        swEnabled.isChecked = cfg.enabled
        boxes.forEach { (pkg, cb) -> cb.isChecked = cfg.targets.contains(pkg) }
    }

    private fun refreshStatus() {
        val active = HookConfig.hookActiveCount()
        txtStatus.text = when {
            !cfg.enabled -> "Status: DISABLED — module is switched off"
            active > 0 -> "Status: HOOK LOADED ✅ ($active process(es) active)"
            else -> "Status: NOT LOADED — save + soft reboot required"
        }
    }

    private fun save() {
        val m = HookConfig.Model()
        m.enabled = swEnabled.isChecked
        boxes.forEach { (pkg, cb) -> if (cb.isChecked) m.targets.add(pkg) }
        if (m.targets.isEmpty()) {
            Toast.makeText(this, "Select at least one target", Toast.LENGTH_LONG).show()
            return
        }
        val ok = HookConfig.save(m)
        if (!ok) {
            Toast.makeText(this, "Save failed — root (su) required", Toast.LENGTH_LONG).show()
            return
        }
        cfg = m
        refreshStatus()
        Notifier.update(this)
        AlertDialog.Builder(this)
            .setTitle("Saved")
            .setMessage("Config saved. Soft reboot now to apply?")
            .setPositiveButton("Soft reboot") { _, _ -> doReboot() }
            .setNegativeButton("Later", null)
            .show()
    }

    private fun askReboot() {
        AlertDialog.Builder(this)
            .setTitle("Soft reboot")
            .setMessage("Apply the saved config with a soft reboot?")
            .setPositiveButton("Reboot") { _, _ -> doReboot() }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun doReboot() {
        val out = HookConfig.softReboot()
        Toast.makeText(this, "Soft reboot: ${out.trim().ifEmpty { "sent" }}", Toast.LENGTH_SHORT).show()
    }
}

package app.karaokemic

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.widget.Button
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import com.google.android.material.textfield.TextInputEditText
import com.google.android.material.textfield.TextInputLayout

/** Schermata unica (spec android-mic-client): IP, porta, PIN, Connetti/Disconnetti e stato. */
class MainActivity : AppCompatActivity() {
    private lateinit var ipLayout: TextInputLayout
    private lateinit var portLayout: TextInputLayout
    private lateinit var pinLayout: TextInputLayout
    private lateinit var ipEdit: TextInputEditText
    private lateinit var portEdit: TextInputEditText
    private lateinit var pinEdit: TextInputEditText
    private lateinit var connectButton: Button
    private lateinit var statusText: TextView
    private var permissionMessage: String? = null

    private val statusListener: () -> Unit = { render() }

    private val permissionRequest =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
            if (result[Manifest.permission.RECORD_AUDIO] == true || hasMicPermission()) {
                permissionMessage = null
                connect()
            } else {
                permissionMessage = getString(R.string.error_permission)
                render()
            }
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        ipLayout = findViewById(R.id.ip_layout)
        portLayout = findViewById(R.id.port_layout)
        pinLayout = findViewById(R.id.pin_layout)
        ipEdit = findViewById(R.id.ip_edit)
        portEdit = findViewById(R.id.port_edit)
        pinEdit = findViewById(R.id.pin_edit)
        connectButton = findViewById(R.id.connect_button)
        statusText = findViewById(R.id.status_text)

        // Valori dell'ultima connessione riuscita (porta predefinita 47820).
        val prefs = Prefs(this)
        if (savedInstanceState == null) {
            ipEdit.setText(prefs.lastIp)
            portEdit.setText(prefs.lastPort.toString())
            pinEdit.setText(prefs.lastPin)
        }

        connectButton.setOnClickListener {
            if (ConnectionStatus.state.isActive) {
                MicService.disconnect(this)
            } else {
                onConnectPressed()
            }
        }
    }

    override fun onStart() {
        super.onStart()
        ConnectionStatus.addListener(statusListener)
        render()
    }

    override fun onStop() {
        ConnectionStatus.removeListener(statusListener)
        super.onStop()
    }

    private fun onConnectPressed() {
        if (!validate()) return
        val needed = mutableListOf<String>()
        if (!hasMicPermission()) needed += Manifest.permission.RECORD_AUDIO
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) !=
            PackageManager.PERMISSION_GRANTED
        ) {
            needed += Manifest.permission.POST_NOTIFICATIONS // facoltativo: la trasmissione va lo stesso
        }
        if (needed.isEmpty()) connect() else permissionRequest.launch(needed.toTypedArray())
    }

    private fun connect() {
        if (!validate()) return
        MicService.connect(this, ipText(), portEdit.text.toString().toInt(), pinEdit.text.toString())
    }

    private fun hasMicPermission() =
        ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) ==
            PackageManager.PERMISSION_GRANTED

    private fun ipText() = ipEdit.text.toString().trim()

    /** Segnala i campi da correggere senza tentare la connessione. */
    private fun validate(): Boolean {
        val ipOk = Validation.isValidIpv4(ipText())
        val portOk = Validation.isValidPort(portEdit.text.toString())
        val pinOk = Validation.isValidPin(pinEdit.text.toString())
        ipLayout.error = if (ipOk) null else getString(R.string.error_ip)
        portLayout.error = if (portOk) null else getString(R.string.error_port)
        pinLayout.error = if (pinOk) null else getString(R.string.error_pin)
        return ipOk && portOk && pinOk
    }

    private fun render() {
        val state = ConnectionStatus.state
        val active = state.isActive
        connectButton.setText(if (active) R.string.disconnect else R.string.connect)
        ipEdit.isEnabled = !active
        portEdit.isEnabled = !active
        pinEdit.isEnabled = !active
        statusText.text = permissionMessage?.takeIf { !active }
            ?: ConnectionStatus.errorText
            ?: getString(state.textRes)
        val color =
            when (state) {
                ConnectionState.CONNECTED -> R.color.status_ok
                ConnectionState.CONNECTING, ConnectionState.RECONNECTING -> R.color.status_wait
                ConnectionState.DISCONNECTED ->
                    if (ConnectionStatus.errorText == null && permissionMessage == null) {
                        R.color.status_idle
                    } else {
                        R.color.status_error
                    }
                else -> R.color.status_error
            }
        statusText.setTextColor(ContextCompat.getColor(this, color))
    }
}

package app.karaokemic

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.AudioManager
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat

/**
 * Cattura e trasmissione in un ForegroundService di tipo `microphone` (design D10): continua a
 * schermo spento e con l'app in background, con una notifica fissa finché resta connesso.
 */
class MicService : Service() {
    private val handler = Handler(Looper.getMainLooper())
    private var wifiLock: WifiManager.WifiLock? = null
    private var wakeLock: PowerManager.WakeLock? = null
    private var networkCallback: ConnectivityManager.NetworkCallback? = null
    private var currentNetwork: Long = 0
    private var running = false
    private var saved = false
    private var shownState: ConnectionState? = null
    private var ip = ""
    private var port = Prefs.DEFAULT_PORT
    private var pin = ""

    private val poll =
        object : Runnable {
            override fun run() {
                if (!running) return
                val state = ConnectionState.fromCode(NativeBridge.state())
                if (state == ConnectionState.CONNECTED && !saved) {
                    Prefs(this@MicService).saveSuccessful(ip, port, pin)
                    saved = true
                    Log.i(TAG, "Connesso, preset ${presetName(NativeBridge.preset())}")
                }
                if (!state.isActive) {
                    // Rifiuto o PC non raggiungibile: l'app mostra il motivo e non riprova.
                    stopConnection(state)
                    return
                }
                if (state != shownState) {
                    shownState = state
                    notify(state)
                }
                ConnectionStatus.update(state)
                handler.postDelayed(this, POLL_MS)
            }
        }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(
        intent: Intent?,
        flags: Int,
        startId: Int,
    ): Int {
        when (intent?.action) {
            ACTION_CONNECT -> {
                startConnection(
                    intent.getStringExtra(EXTRA_IP) ?: "",
                    intent.getIntExtra(EXTRA_PORT, Prefs.DEFAULT_PORT),
                    intent.getStringExtra(EXTRA_PIN) ?: "",
                )
            }
            ACTION_DISCONNECT -> stopConnection(ConnectionState.DISCONNECTED)
            else -> if (!running) stopSelf()
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        if (running) stopConnection(ConnectionState.DISCONNECTED)
        super.onDestroy()
    }

    private fun startConnection(
        ip: String,
        port: Int,
        pin: String,
    ) {
        if (running) stopNative()
        this.ip = ip
        this.port = port
        this.pin = pin
        saved = false
        shownState = ConnectionState.CONNECTING

        createChannel()
        ServiceCompat.startForeground(
            this,
            NOTIFICATION_ID,
            buildNotification(ConnectionState.CONNECTING),
            ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
        )
        acquireLocks()

        currentNetwork = wifiNetwork()?.networkHandle ?: 0
        val firstPreset = if (unprocessedSupported()) PRESET_UNPROCESSED else PRESET_VOICE
        val result =
            NativeBridge.start(ip, port, Prefs(this).uuid, pin, deviceName(), firstPreset, currentNetwork)
        if (result != 0) {
            val error =
                when (result) {
                    NativeBridge.ERROR_MICROPHONE -> getString(R.string.error_microphone)
                    NativeBridge.ERROR_ADDRESS -> getString(R.string.error_ip)
                    else -> getString(R.string.error_network)
                }
            stopConnection(ConnectionState.DISCONNECTED, error)
            return
        }
        running = true
        registerNetworkCallback()
        ConnectionStatus.update(ConnectionState.CONNECTING)
        handler.post(poll)
    }

    private fun stopNative() {
        handler.removeCallbacks(poll)
        running = false
        NativeBridge.stop() // BYE se c'era una sessione
    }

    private fun stopConnection(
        finalState: ConnectionState,
        error: String? = null,
    ) {
        stopNative()
        unregisterNetworkCallback()
        releaseLocks()
        ConnectionStatus.update(finalState, error)
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    // --- Wi-Fi a bassa latenza e CPU sveglia a schermo spento ---------------------------------

    private fun acquireLocks() {
        val wifi = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
        @Suppress("DEPRECATION") // WIFI_MODE_FULL_LOW_LATENCY è il modo giusto fino ad API 35
        wifiLock =
            wifi.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "KaraokeMic").apply {
                setReferenceCounted(false)
                acquire()
            }
        Log.i(TAG, "WifiLock a bassa latenza acquisito")
        val power = getSystemService(Context.POWER_SERVICE) as PowerManager
        wakeLock =
            power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "KaraokeMic:trasmissione").apply {
                setReferenceCounted(false)
                acquire(WAKE_LOCK_MAX_MS)
            }
    }

    private fun releaseLocks() {
        wifiLock?.let {
            if (it.isHeld) it.release()
            Log.i(TAG, "WifiLock a bassa latenza rilasciato")
        }
        wifiLock = null
        wakeLock?.let { if (it.isHeld) it.release() }
        wakeLock = null
    }

    // --- Rete: riconnessione quando il Wi-Fi torna ---------------------------------------------

    private fun connectivity() = getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager

    private fun wifiNetwork(): Network? {
        val cm = connectivity()
        val active = cm.activeNetwork
        if (active != null && cm.getNetworkCapabilities(active)?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true) {
            return active
        }
        @Suppress("DEPRECATION") // unico modo sincrono per trovare il Wi-Fi se non è la rete attiva
        return cm.allNetworks.firstOrNull {
            cm.getNetworkCapabilities(it)?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true
        }
    }

    private fun registerNetworkCallback() {
        val request = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build()
        val callback =
            object : ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: Network) {
                    handler.post {
                        if (!running || network.networkHandle == currentNetwork) return@post
                        Log.i(TAG, "Wi-Fi disponibile: riconnessione immediata")
                        currentNetwork = network.networkHandle
                        NativeBridge.networkChanged(currentNetwork)
                    }
                }

                override fun onLost(network: Network) {
                    handler.post {
                        if (network.networkHandle == currentNetwork) {
                            Log.i(TAG, "Wi-Fi perso")
                            currentNetwork = 0
                        }
                    }
                }
            }
        connectivity().registerNetworkCallback(request, callback)
        networkCallback = callback
    }

    private fun unregisterNetworkCallback() {
        networkCallback?.let { runCatching { connectivity().unregisterNetworkCallback(it) } }
        networkCallback = null
    }

    // --- Notifica fissa ------------------------------------------------------------------------

    private fun createChannel() {
        val channel =
            NotificationChannel(CHANNEL_ID, getString(R.string.channel_name), NotificationManager.IMPORTANCE_LOW)
        channel.setShowBadge(false)
        getSystemService(NotificationManager::class.java).createNotificationChannel(channel)
    }

    private fun buildNotification(state: ConnectionState): Notification {
        val open =
            PendingIntent.getActivity(
                this,
                0,
                Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                PendingIntent.FLAG_IMMUTABLE,
            )
        val disconnect =
            PendingIntent.getService(
                this,
                1,
                Intent(this, MicService::class.java).setAction(ACTION_DISCONNECT),
                PendingIntent.FLAG_IMMUTABLE,
            )
        return NotificationCompat
            .Builder(this, CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_mic)
            .setContentTitle(getString(R.string.notification_title))
            .setContentText(getString(state.textRes))
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setCategory(NotificationCompat.CATEGORY_SERVICE)
            .setForegroundServiceBehavior(NotificationCompat.FOREGROUND_SERVICE_IMMEDIATE)
            .addAction(0, getString(R.string.disconnect), disconnect)
            .build()
    }

    private fun notify(state: ConnectionState) {
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, buildNotification(state))
    }

    // --- Varie ---------------------------------------------------------------------------------

    private fun unprocessedSupported(): Boolean {
        val audio = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        return audio.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED) == "true"
    }

    companion object {
        private const val TAG = "KaraokeMic"
        private const val ACTION_CONNECT = "app.karaokemic.CONNECT"
        private const val ACTION_DISCONNECT = "app.karaokemic.DISCONNECT"
        private const val EXTRA_IP = "ip"
        private const val EXTRA_PORT = "port"
        private const val EXTRA_PIN = "pin"
        private const val CHANNEL_ID = "trasmissione"
        private const val NOTIFICATION_ID = 1
        private const val POLL_MS = 100L
        private const val WAKE_LOCK_MAX_MS = 6 * 60 * 60 * 1000L // rete di sicurezza: 6 ore
        private const val PRESET_UNPROCESSED = 1
        private const val PRESET_VOICE = 2

        fun connect(
            context: Context,
            ip: String,
            port: Int,
            pin: String,
        ) {
            val intent =
                Intent(context, MicService::class.java)
                    .setAction(ACTION_CONNECT)
                    .putExtra(EXTRA_IP, ip)
                    .putExtra(EXTRA_PORT, port)
                    .putExtra(EXTRA_PIN, pin)
            ContextCompat.startForegroundService(context, intent)
        }

        fun disconnect(context: Context) {
            context.startService(Intent(context, MicService::class.java).setAction(ACTION_DISCONNECT))
        }

        /** Nome del modello mandato al PC (nome predefinito della riga del telefono). */
        fun deviceName(): String {
            val model = Build.MODEL ?: "Telefono"
            val brand = Build.MANUFACTURER ?: ""
            return if (brand.isEmpty() || model.startsWith(brand, ignoreCase = true)) {
                model
            } else {
                "${brand.replaceFirstChar { it.uppercase() }} $model"
            }
        }

        fun presetName(preset: Int): String =
            when (preset) {
                1 -> "Unprocessed"
                2 -> "VoicePerformance"
                else -> "Generic"
            }
    }
}

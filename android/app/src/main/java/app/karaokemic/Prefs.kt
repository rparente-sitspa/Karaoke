package app.karaokemic

import android.content.Context
import java.nio.ByteBuffer
import java.util.UUID

/**
 * Preferenze dell'app (design D10, SharedPreferences): identificativo del telefono e dati
 * dell'ultima connessione riuscita. Con `allowBackup=false` una reinstallazione cancella tutto,
 * quindi il PC vede un telefono nuovo.
 */
class Prefs(
    context: Context,
) {
    private val prefs = context.getSharedPreferences("karaokemic", Context.MODE_PRIVATE)

    /** UUID del telefono, generato al primo avvio. */
    val uuid: ByteArray
        get() {
            val text =
                prefs.getString(KEY_UUID, null) ?: UUID.randomUUID().toString().also {
                    prefs.edit().putString(KEY_UUID, it).apply()
                }
            val u = UUID.fromString(text)
            return ByteBuffer
                .allocate(16)
                .putLong(u.mostSignificantBits)
                .putLong(u.leastSignificantBits)
                .array()
        }

    val lastIp: String get() = prefs.getString(KEY_IP, "") ?: ""
    val lastPort: Int get() = prefs.getInt(KEY_PORT, DEFAULT_PORT)
    val lastPin: String get() = prefs.getString(KEY_PIN, "") ?: ""

    /** Da chiamare solo dopo una connessione riuscita (spec "Memoria dell'ultima connessione"). */
    fun saveSuccessful(
        ip: String,
        port: Int,
        pin: String,
    ) {
        prefs
            .edit()
            .putString(KEY_IP, ip)
            .putInt(KEY_PORT, port)
            .putString(KEY_PIN, pin)
            .apply()
    }

    companion object {
        const val DEFAULT_PORT = 47820
        private const val KEY_UUID = "uuid"
        private const val KEY_IP = "last_ip"
        private const val KEY_PORT = "last_port"
        private const val KEY_PIN = "last_pin"
    }
}

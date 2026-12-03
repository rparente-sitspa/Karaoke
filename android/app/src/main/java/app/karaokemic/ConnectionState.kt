package app.karaokemic

import android.os.Handler
import android.os.Looper

/** Stati della connessione: stessi valori di `ClientState` in `client_session.hpp`. */
enum class ConnectionState(
    val code: Int,
    val textRes: Int,
) {
    DISCONNECTED(0, R.string.state_disconnected),
    CONNECTING(1, R.string.state_connecting),
    CONNECTED(2, R.string.state_connected),
    RECONNECTING(3, R.string.state_reconnecting),
    WRONG_PIN(4, R.string.state_wrong_pin),
    SERVER_FULL(5, R.string.state_server_full),
    BLOCKED(6, R.string.state_blocked),
    VERSION_MISMATCH(7, R.string.state_version_mismatch),
    UNREACHABLE(8, R.string.state_unreachable),
    ;

    /** true se la connessione è attiva o in corso (il pulsante mostra "Disconnetti"). */
    val isActive: Boolean get() = this == CONNECTING || this == CONNECTED || this == RECONNECTING

    companion object {
        fun fromCode(code: Int): ConnectionState = entries.firstOrNull { it.code == code } ?: DISCONNECTED
    }
}

/**
 * Stato corrente, condiviso tra il servizio (che lo aggiorna) e la schermata (che lo mostra).
 * Gli ascoltatori vengono chiamati sul thread principale.
 */
object ConnectionStatus {
    var state: ConnectionState = ConnectionState.DISCONNECTED
        private set

    /** Messaggio da mostrare al posto dello stato (es. microfono non disponibile). */
    var errorText: String? = null
        private set

    private val listeners = mutableSetOf<() -> Unit>()
    private val main = Handler(Looper.getMainLooper())

    fun update(
        newState: ConnectionState,
        error: String? = null,
    ) {
        main.post {
            if (state == newState && errorText == error) return@post
            state = newState
            errorText = error
            listeners.toList().forEach { it() }
        }
    }

    fun addListener(listener: () -> Unit) {
        listeners += listener
    }

    fun removeListener(listener: () -> Unit) {
        listeners -= listener
    }
}

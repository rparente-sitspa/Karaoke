package app.karaokemic

/** Funzioni del modulo nativo (cattura Oboe e trasmissione, `mic_engine.cpp`). */
object NativeBridge {
    init {
        System.loadLibrary("karaokemic")
    }

    const val ERROR_ADDRESS = -1
    const val ERROR_SOCKET = -2
    const val ERROR_MICROPHONE = -3

    @JvmStatic
    external fun protocolVersion(): Int

    /** Avvia microfono e connessione. 0 se avviato, altrimenti un codice ERROR_*. */
    @JvmStatic
    external fun start(
        host: String,
        port: Int,
        uuid: ByteArray,
        pin: String,
        name: String,
        firstPreset: Int,
        networkHandle: Long,
    ): Int

    /** "Disconnetti": manda BYE e chiude microfono e socket. */
    @JvmStatic
    external fun stop()

    /** Nuova rete Wi-Fi disponibile: socket riaperto su quella rete e HELLO subito. */
    @JvmStatic
    external fun networkChanged(networkHandle: Long)

    /** Stato della connessione, vedi [ConnectionState]. */
    @JvmStatic
    external fun state(): Int

    @JvmStatic
    external fun retryAfterSeconds(): Int

    /** Preset del microfono in uso: 1 senza filtri, 2 voce/esibizione, 3 generico. */
    @JvmStatic
    external fun preset(): Int
}

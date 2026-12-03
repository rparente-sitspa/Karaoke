package app.karaokemic

/** Controlli dei campi della schermata (spec android-mic-client, "Dati mancanti"). */
object Validation {
    /** IPv4 in forma 192.168.1.20: quattro numeri da 0 a 255. */
    fun isValidIpv4(text: String): Boolean {
        val parts = text.split('.')
        if (parts.size != 4) return false
        return parts.all { p ->
            p.isNotEmpty() && p.length <= 3 && p.all { it.isDigit() } && p.toInt() <= 255
        }
    }

    fun isValidPort(text: String): Boolean {
        val n = text.toIntOrNull() ?: return false
        return n in 1..65535
    }

    fun isValidPin(text: String): Boolean = text.length == 4 && text.all { it in '0'..'9' }
}

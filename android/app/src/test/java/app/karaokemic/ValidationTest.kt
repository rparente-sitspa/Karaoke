package app.karaokemic

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Task 9.1: IP non valido e PIN non di 4 cifre vengono segnalati prima di connettersi. */
class ValidationTest {
    @Test
    fun ipv4() {
        assertTrue(Validation.isValidIpv4("192.168.1.20"))
        assertTrue(Validation.isValidIpv4("10.0.0.1"))
        assertFalse(Validation.isValidIpv4(""))
        assertFalse(Validation.isValidIpv4("192.168.1"))
        assertFalse(Validation.isValidIpv4("192.168.1.256"))
        assertFalse(Validation.isValidIpv4("192.168..1"))
        assertFalse(Validation.isValidIpv4("192.168.1.20.5"))
        assertFalse(Validation.isValidIpv4("pc-di-casa"))
    }

    @Test
    fun porta() {
        assertTrue(Validation.isValidPort("47820"))
        assertTrue(Validation.isValidPort("1"))
        assertFalse(Validation.isValidPort("0"))
        assertFalse(Validation.isValidPort("65536"))
        assertFalse(Validation.isValidPort(""))
    }

    @Test
    fun pin() {
        assertTrue(Validation.isValidPin("0042"))
        assertFalse(Validation.isValidPin("123"))
        assertFalse(Validation.isValidPin("12345"))
        assertFalse(Validation.isValidPin("12a4"))
        assertFalse(Validation.isValidPin(""))
    }
}

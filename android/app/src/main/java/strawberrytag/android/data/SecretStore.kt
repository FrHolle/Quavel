package strawberrytag.android.data

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.security.keystore.StrongBoxUnavailableException
import android.util.Base64
import androidx.core.content.edit
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * Geheime Werte wie API-Schlüssel: AES-GCM mit einem Schlüssel im Android-Keystore, wenn möglich im
 * Sicherheitschip (StrongBox), sonst in der TEE. Der Keystore-Schlüssel lässt sich nicht auslesen und
 * nicht auf ein anderes Gerät mitnehmen; deshalb ist die Datei auch von Sicherung und Gerätewechsel
 * ausgenommen (data_extraction_rules.xml). Der Schlüssel verlangt keine Displaysperre, ändert sich diese, bleibt er gültig.
 * Lässt sich ein Wert trotzdem nicht entschlüsseln (Wiederherstellung, Keystore zurückgesetzt), gilt er als leer.
 */
class SecretStore(context: Context) {
    private val sp = context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
    private val cache = HashMap<String, String>()

    @Synchronized
    fun get(name: String): String = cache.getOrPut(name) {
        val stored = sp.getString(name, null) ?: return@getOrPut ""
        runCatching {
            val bytes = Base64.decode(stored, Base64.NO_WRAP)
            val cipher = Cipher.getInstance(TRANSFORMATION)
            cipher.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, bytes, 0, IV_LENGTH))
            String(cipher.doFinal(bytes, IV_LENGTH, bytes.size - IV_LENGTH), Charsets.UTF_8)
        }.getOrElse {
            sp.edit { remove(name) }
            ""
        }
    }

    @Synchronized
    fun set(name: String, value: String) {
        if (value.isEmpty()) {
            sp.edit { remove(name) }
            cache[name] = ""
            return
        }
        // Ist der Keystore-Schlüssel unbrauchbar geworden, einmal neu anlegen; klappt auch das nicht,
        // bleibt der Wert nur bis zum Beenden im Speicher. Nie den Wert selbst loggen oder melden.
        val encrypted = runCatching { encrypt(value) }.recoverCatching {
            KeyStore.getInstance(KEYSTORE).apply { load(null) }.deleteEntry(ALIAS)
            encrypt(value)
        }.getOrNull()
        sp.edit { if (encrypted != null) putString(name, encrypted) else remove(name) }
        cache[name] = value
    }

    private fun encrypt(value: String): String {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key())
        val data = cipher.iv + cipher.doFinal(value.toByteArray(Charsets.UTF_8))
        return Base64.encodeToString(data, Base64.NO_WRAP)
    }

    private fun key(): SecretKey {
        val ks = KeyStore.getInstance(KEYSTORE).apply { load(null) }
        (ks.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        fun generate(strongBox: Boolean): SecretKey {
            val spec = KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .setIsStrongBoxBacked(strongBox)
                .build()
            return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE).apply { init(spec) }.generateKey()
        }
        return try {
            generate(true)
        } catch (_: StrongBoxUnavailableException) {
            generate(false)
        }
    }

    private companion object {
        const val FILE = "geheim"
        const val KEYSTORE = "AndroidKeyStore"
        const val ALIAS = "strawberrytag_secrets"
        const val TRANSFORMATION = "AES/GCM/NoPadding"
        const val IV_LENGTH = 12
    }
}

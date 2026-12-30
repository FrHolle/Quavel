package strawberrytag.android.auto

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import androidx.core.content.ContextCompat
import androidx.core.net.toUri
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import strawberrytag.android.playback.ForeignControllers

/** Ob das Telefon gerade mit Android Auto verbunden ist, abgefragt bei der Android-Auto-App. */
class CarState(private val context: Context, private val scope: CoroutineScope) {
    @Volatile
    var connected = false
        private set

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) = query()
    }

    fun start() {
        // Kommt von der Android-Auto-App, deshalb exportiert; der Inhalt zählt nicht, der Stand wird danach abgefragt.
        ContextCompat.registerReceiver(context, receiver, IntentFilter(ACTION_UPDATED), ContextCompat.RECEIVER_EXPORTED)
        query()
    }

    fun stop() = context.unregisterReceiver(receiver)

    private fun query() {
        scope.launch(Dispatchers.IO) {
            connected = runCatching {
                // Nur die Android-Auto-App darf hier antworten.
                if (context.packageManager.resolveContentProvider(AUTHORITY, 0)?.packageName != ForeignControllers.ANDROID_AUTO) return@runCatching false
                context.contentResolver.query(PROVIDER, arrayOf(COLUMN), null, null, null)?.use { c ->
                    c.moveToFirst() && c.getInt(c.getColumnIndexOrThrow(COLUMN)) != NOT_CONNECTED
                }
            }.getOrNull() ?: false
        }
    }

    private companion object {
        const val AUTHORITY = "androidx.car.app.connection"
        val PROVIDER = "content://$AUTHORITY".toUri()
        const val ACTION_UPDATED = "androidx.car.app.connection.action.CAR_CONNECTION_UPDATED"
        const val COLUMN = "CarConnectionState"
        const val NOT_CONNECTED = 0
    }
}

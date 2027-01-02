package strawberrytag.android.radio

import java.util.UUID

/** Macht aus Name und Adresse, wie man sie eingibt, einen Sender. */
object OwnStation {
    /**
     * Liest bei `.m3u` und `.pls` die erste gültige Adresse aus der Datei. Direkte Adressen werden nicht geprüft,
     * das zeigt sich beim Abspielen. [fetch] liefert null, wenn unter der Adresse schon der Ton kommt.
     */
    suspend fun create(name: String, input: String, fetch: suspend (String) -> ByteArray? = RadioHttp::stationFile): RadioStation {
        val entered = StreamAddress.parse(input) ?: throw RadioException(RadioException.Reason.BAD_ADDRESS)
        val data = if (entered.isStationFile) load(entered, fetch) else null
        if (data == null) return station(name, entered, entered.isHls)
        if (StationFile.isHls(data)) return station(name, entered, hls = true)
        val entry = StationFile.read(data).firstOrNull() ?: throw RadioException(RadioException.Reason.NOT_FOUND)
        return station(name.ifBlank { entry.name }, entry.address, entry.address.isHls)
    }

    /** Jeder Abruf kann bis zum Abbruch dauern, mehr Senderdateien auf einmal wären ein Dauerlauf. */
    internal const val MAX_IMPORT_FETCHES = 100

    /** [failed]: Einträge, deren Senderdatei sich nicht lesen ließ. */
    data class Imported(val stations: List<RadioStation>, val failed: Int)

    /**
     * Ausgewählte Einträge einer Datei. Adressen im eigenen Netz sind erlaubt: Die Datei hat jemand selbst gewählt, Sender im
     * Heimnetz sind üblich, und Zugangsdaten gehen dabei nicht mit. Nur wer selbst auf eine Senderdatei zeigt, braucht einen Abruf.
     */
    suspend fun import(entries: List<StationFile.Entry>, fetch: suspend (String) -> ByteArray? = RadioHttp::stationFile): Imported {
        var fetches = 0
        val stations = entries.mapNotNull { entry ->
            if (!entry.address.isStationFile) return@mapNotNull station(entry.name, entry.address, entry.hls).copy(image = entry.image)
            if (++fetches > MAX_IMPORT_FETCHES) return@mapNotNull null
            try {
                create(entry.name, entry.address.url, fetch).let { it.copy(image = entry.image, upgraded = it.upgraded || entry.address.upgraded) }
            } catch (_: RadioException) {
                null
            }
        }
        return Imported(stations, entries.size - stations.size)
    }

    /** Server nennen manchmal eine Senderdatei statt des Datenstroms; gelesen wird sie erst beim Abspielen. */
    suspend fun playable(station: RadioStation, fetch: suspend (String) -> ByteArray? = RadioHttp::stationFile): RadioStation {
        if (StreamAddress.parse(station.url)?.isStationFile != true) return station
        val found = create(station.name, station.url, fetch)
        return station.copy(url = found.url, hls = found.hls, upgraded = station.upgraded || found.upgraded)
    }

    private suspend fun load(address: StreamAddress, fetch: suspend (String) -> ByteArray?): ByteArray? = try {
        fetch(address.url)
    } catch (e: RadioException) {
        // Bei einer http-Adresse liegt es am ehesten daran, dass der Server kein https kann.
        throw if (address.upgraded && e.reason == RadioException.Reason.UNREACHABLE) RadioException(RadioException.Reason.NO_HTTPS) else e
    }

    private fun station(name: String, address: StreamAddress, hls: Boolean) = RadioStation(
        id = "own-${UUID.randomUUID()}",
        name = RadioStation.cleanName(name).ifEmpty { address.host },
        url = address.url,
        source = RadioStation.Source.OWN,
        upgraded = address.upgraded,
        hls = hls,
    )
}

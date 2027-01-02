package strawberrytag.android.data

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Test
import strawberrytag.android.radio.RadioList
import strawberrytag.android.radio.RadioStation

class SettingsTransferTest {
    private val stored = mapOf(
        "strawberrytag" to mapOf("song_sort" to "Artist", "spinning_disc" to true, "recent_tag_to_tag" to "%artist%\n%title%", "acoustid_key" to "GEHEIM"),
        "hoerpositionen" to mapOf(
            "device_id" to "GEHEIM", "enabled" to false, "expiry_days_podcast" to 30, "genres" to "Hörbuch\nKrimi",
            "marks" to """{"albums":{"a":"music","b":"quatsch"},"folders":{}}""",
        ),
        "server" to mapOf("enabled" to true, "type" to "GEHEIM", "scrobble" to true, "quality_mobile" to 96),
    )

    private fun parse(json: String) = SettingsTransfer.parse(json.toByteArray())

    private fun file(settings: String, version: Int = 1) =
        """{"format":"quavel-android-settings","version":$version,"app_version":"1.0","settings":$settings}"""

    @Test fun settingsSurviveTheRoundTrip() {
        val content = parse(SettingsTransfer.build(stored, "1.0.0"))
        assertEquals("1.0.0", content.appVersion)
        assertEquals(mapOf("song_sort" to "Artist", "spinning_disc" to true, "recent_tag_to_tag" to "%artist%\n%title%"), content.values["strawberrytag"])
        assertEquals(mapOf("scrobble" to true, "quality_mobile" to 96), content.values["server"])
        val spoken = content.values.getValue("hoerpositionen")
        assertEquals(setOf("enabled", "expiry_days_podcast", "genres", "marks"), spoken.keys)
        assertEquals(30, spoken["expiry_days_podcast"])
        assertEquals("music", JSONObject(spoken["marks"] as String).getJSONObject("albums").getString("a"))
        assertFalse(JSONObject(spoken["marks"] as String).getJSONObject("albums").has("b"))
    }

    @Test fun secretsAndDeviceDataAreNotExported() = assertFalse(SettingsTransfer.build(stored, "1").contains("GEHEIM"))

    @Test fun aFileCannotChangeTheServerOrTheDevice() {
        val content = parse(file("""{"server":{"enabled":true,"server_url":"https://x"},"hoerpositionen":{"device_id":"0"},"geheim":{"server_url":"x"},"resume_sync":{"tree":"x"}}"""))
        assertEquals(setOf("strawberrytag", "hoerpositionen", "server"), content.values.keys)
        assertEquals(emptyList<String>(), content.values.values.flatMap { it.keys })
    }

    @Test fun replayGainIsTransferred() {
        val values = mapOf("replay_gain" to "album", "replay_gain_preamp" to -3)
        assertEquals(values, parse(SettingsTransfer.build(mapOf("strawberrytag" to values), "1")).values["strawberrytag"])
        assertEquals(emptyMap<String, Any>(), parse(file("""{"strawberrytag":{"replay_gain":"laut","replay_gain_preamp":40}}""")).values["strawberrytag"])
    }

    @Test fun theRadioSwitchIsTransferred() {
        val values = mapOf("radio_report_starts" to false)
        assertEquals(values, parse(SettingsTransfer.build(mapOf("strawberrytag" to values), "1")).values["strawberrytag"])
        assertEquals(emptyMap<String, Any>(), parse(file("""{"strawberrytag":{"radio_report_starts":"nein"}}""")).values["strawberrytag"])
    }

    @Test fun stationsAreOnlyIncludedOnRequest() {
        val station = RadioStation("own-1", "Eins", "https://radio.example/a?key=GEHEIM", RadioStation.Source.OWN)
        val list = RadioList(listOf(RadioList.Saved(station, true)))
        assertFalse(SettingsTransfer.build(stored, "1").contains("radio"))
        assertEquals(list, parse(SettingsTransfer.build(stored, "1", list)).stations)
        // Unlesbare Sender machen die übrigen Einstellungen nicht ungültig.
        assertEquals(RadioList(), parse("""{"format":"quavel-android-settings","version":1,"settings":{},"radio":{"version":9}}""").stations)
    }

    @Test fun invalidValuesAreLeftOut() {
        val content = parse(file("""{"server":{"quality_wifi":7,"quality_mobile":"128","scrobble":1},"strawberrytag":{"song_sort":"Zufall","action_groups":"kaputt","cover_colors":false},"hoerpositionen":{"expiry_days_podcast":-1}}"""))
        assertEquals(mapOf("cover_colors" to false), content.values["strawberrytag"])
        assertEquals(emptyMap<String, Any>(), content.values["server"])
        assertEquals(emptyMap<String, Any>(), content.values["hoerpositionen"])
    }

    @Test fun onlyTransferableSettingsAreReset() {
        val content = parse(file("""{"hoerpositionen":{"enabled":true}}"""))
        assertEquals(setOf("genres", "marks", "expiry_days_podcast"), SettingsTransfer.keysToReset("hoerpositionen", stored.getValue("hoerpositionen").keys, content))
        assertEquals(setOf("scrobble", "quality_mobile"), SettingsTransfer.keysToReset("server", stored.getValue("server").keys, content))
    }

    @Test fun otherFilesAreRefused() {
        for (bad in listOf("", "Text", "{}", "[]", """{"format":"anderes","version":1,"settings":{}}""", file("{}", version = 2), file("{}", version = 0)))
            assertThrows(SettingsTransfer.ImportError::class.java) { parse(bad) }
        assertThrows(SettingsTransfer.ImportError::class.java) { SettingsTransfer.parse(ByteArray(SettingsTransfer.MAX_BYTES + 1)) }
    }
}

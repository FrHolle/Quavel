package strawberrytag.android.server

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText

class SubsonicTest {

    @Test
    fun matchesAlbumOfSpokenWork() {
        fun album(id: String, name: String, artist: String) = ServerAlbum(id, name, artist, 0, "", 0)
        val albums = listOf(album("1", "Der Schwarm", "Andere"), album("2", "Der  Schwarm", "Frank Schätzing"), album("3", "Der Schwarm 2", "Frank Schätzing"))
        assertEquals("2", SubsonicClient.matchAlbum(albums, "der schwarm", "frank schätzing")?.id)
        // Ohne passenden Interpreten nur bei eindeutigem Titel.
        assertNull(SubsonicClient.matchAlbum(albums, "der schwarm", "x"))
        assertEquals("3", SubsonicClient.matchAlbum(albums, "der schwarm 2", "x")?.id)
        assertNull(SubsonicClient.matchAlbum(albums, "schwarm", "frank schätzing"))
    }

    @Test
    fun tokenMatchesSubsonicDocumentation() {
        // Beispiel aus der Subsonic-API-Dokumentation: Passwort "sesame", Salt "c19b2d".
        assertEquals("26719a1196d2a940705a59634eb18eab", SubsonicClient.token("sesame", "c19b2d"))
    }

    @Test
    fun urlCarriesTokenButNeverThePassword() {
        val credentials = ServerCredentials("https://musik.example.org", "anna maria", "geheim&pw")
        val url = SubsonicClient.buildUrl(credentials, "getAlbum", listOf("id" to "a/1"), "abc123")
        assertTrue(url.startsWith("https://musik.example.org/rest/getAlbum?"))
        assertFalse(url.contains("geheim"))
        assertFalse(url.contains("&p="))
        assertTrue(url.contains("u=anna+maria"))
        assertTrue(url.contains("&t=" + SubsonicClient.token("geheim&pw", "abc123")))
        assertTrue(url.contains("&s=abc123"))
        assertTrue(url.contains("&v=1.13.0"))
        assertTrue(url.contains("&id=a%2F1"))
    }

    @Test
    fun serversWithoutTokensGetTheEncodedPassword() {
        // Nextcloud Music lehnt jede Anfrage mit `t` ab und erwartet `p`, auch hexadezimal.
        val credentials = ServerCredentials("https://musik.example.org", "anna", "sesam ü", sendPassword = true)
        val url = SubsonicClient.buildUrl(credentials, "stream", listOf("id" to "1"), "abc123")
        assertTrue(url.contains("&p=enc:736573616d20c3bc&"))
        assertFalse(url.contains("&t="))
        assertFalse(url.contains("&s="))
    }

    private fun connect(url: String, answer: (ServerCredentials) -> String): Pair<Result<SubsonicClient.Companion.Connection>, List<Boolean>> {
        val tries = mutableListOf<Boolean>()
        val result = runCatching {
            kotlinx.coroutines.runBlocking { SubsonicClient.connect(ServerCredentials(url, "anna", "geheim")) { tries += it.sendPassword; answer(it) } }
        }
        return result to tries
    }

    @Test
    fun passwordIsOnlySentAfterTheServerRefusesTokens() {
        val https = "https://musik.example.org"
        for (code in listOf(41, 42)) {
            val (fallback, tries) = connect(https) { if (it.sendPassword) "music" else throw SubsonicException(R.string.server_no_token_login, code) }
            assertEquals(listOf(false, true), tries)
            assertTrue(fallback.getOrThrow().credentials.sendPassword)
            assertEquals("music", fallback.getOrThrow().type)
        }
        val (normal, normalTries) = connect(https) { "navidrome" }
        assertEquals(listOf(false), normalTries)
        assertFalse(normal.getOrThrow().credentials.sendPassword)
        for (code in listOf(40, 50, 401, 302, -1)) {
            val (failed, tries) = connect(https) { throw SubsonicException(R.string.server_wrong_login, code) }
            assertTrue(failed.isFailure)
            assertEquals(listOf(false), tries)
        }
        val (plain, plainTries) = connect("http://musik.example.org") { throw SubsonicException(R.string.server_no_token_login, 41) }
        assertTrue(plain.isFailure)
        assertEquals(listOf(false), plainTries)
    }

    @Test
    fun saltIsFreshForEveryRequest() {
        val salts = (1..50).map { SubsonicClient.randomSalt() }.toSet()
        assertEquals(50, salts.size)
        assertTrue(salts.all { it.length == 32 })
    }

    @Test
    fun credentialsDoNotLeakThroughToString() {
        val text = ServerCredentials("https://musik.example.org", "anna", "geheim").toString()
        assertFalse(text.contains("anna"))
        assertFalse(text.contains("geheim"))
    }

    @Test
    fun serverUrlIsNormalizedAndHttpsOnly() {
        assertEquals("https://musik.example.org", SubsonicClient.normalizeServerUrl("musik.example.org"))
        assertEquals("https://musik.example.org", SubsonicClient.normalizeServerUrl(" https://Musik.Example.org/ "))
        assertEquals("https://musik.example.org/funkwhale", SubsonicClient.normalizeServerUrl("https://musik.example.org/funkwhale/rest/"))
        assertEquals("https://musik.example.org:8443", SubsonicClient.normalizeServerUrl("https://musik.example.org:8443"))
        assertEquals("https://musik.example.org", SubsonicClient.normalizeServerUrl("https://musik.example.org:443"))
        assertNull(SubsonicClient.normalizeServerUrl("http://musik.example.org"))
        assertNull(SubsonicClient.normalizeServerUrl("https://anna:geheim@musik.example.org"))
        assertNull(SubsonicClient.normalizeServerUrl("https://musik.example.org/?u=anna"))
        assertNull(SubsonicClient.normalizeServerUrl("ftp://musik.example.org"))
        assertNull(SubsonicClient.normalizeServerUrl(""))
    }

    @Test
    fun errorsAreTranslated() {
        val body = """{"subsonic-response":{"status":"failed","version":"1.16.0","error":{"code":40,"message":"Wrong username or password."}}}"""
        try {
            SubsonicClient.parseResponse(body)
            fail()
        } catch (e: SubsonicException) {
            assertEquals(40, e.code)
            assertEquals(UiText.Res(R.string.server_wrong_login), e.text)
        }
        try {
            SubsonicClient.parseResponse("<html>Funkwhale</html>")
            fail()
        } catch (e: SubsonicException) {
            assertEquals(UiText.Res(R.string.server_bad_response), e.text)
        }
    }

    @Test
    fun parsesFunkwhaleAlbumAndSongs() {
        // Aufbau wie in Funkwhales Subsonic-Serializern (getAlbumList2, getAlbum).
        val list = SubsonicClient.parseResponse(
            """{"subsonic-response":{"status":"ok","version":"1.16.0","type":"funkwhale","albumList2":{"album":[
                {"id":12,"isDir":"true","name":"Abbey Road","artist":"The Beatles","artistId":3,"created":"2024-01-01T00:00:00Z","songCount":17,"duration":2827,"coverArt":"al-12","year":1969}
            ]}}}""",
        )
        val albums = SubsonicClient.parseAlbums(list.getJSONObject("albumList2").getJSONArray("album"))
        assertEquals(1, albums.size)
        assertEquals(ServerAlbum("12", "Abbey Road", "The Beatles", 1969, "al-12", 17), albums[0])

        val album = JSONObject(
            """{"song":[
                {"id":101,"isDir":"false","title":"Something","album":"Abbey Road","artist":"The Beatles","track":2,"discNumber":1,"year":1969,"genre":null,"coverArt":"al-12","contentType":"audio/flac","suffix":"flac","duration":182,"bitRate":900,"albumId":12,"artistId":3,"type":"music"},
                {"id":"","title":"ohne ID"},
                {"id":102,"title":"Video","isVideo":true}
            ]}""",
        )
        val tracks = SubsonicClient.parseTracks(album.getJSONArray("song"))
        assertEquals(1, tracks.size)
        val t = tracks[0]
        assertEquals("101", t.id)
        assertEquals("Something", t.title)
        assertEquals(2, t.track)
        assertEquals(1, t.disc)
        assertEquals("", t.genre)
        assertEquals(182_000L, t.durationMs)
        assertEquals("12", t.albumId)
        assertEquals("flac", t.suffix)
    }

    @Test
    fun parsesPlaylists() {
        val root = SubsonicClient.parseResponse(
            """{"subsonic-response":{"status":"ok","playlists":{"playlist":[
                {"id":7,"name":"Autofahrt","owner":"anna","public":false,"songCount":12,"duration":2700,"coverArt":"al-3"},
                {"name":"ohne ID"}
            ]}}}""",
        )
        val lists = SubsonicClient.parsePlaylists(root.getJSONObject("playlists").getJSONArray("playlist"))
        assertEquals(listOf(ServerPlaylist("7", "Autofahrt", 12, 2_700_000, "al-3", "anna")), lists)
    }

    @Test
    fun localIdsAreNegativeAndStable() {
        val a = ServerAccess.localId("101")
        assertTrue(a < 0)
        assertEquals(a, ServerAccess.localId("101"))
        assertTrue(ServerAccess.localId("102") != a)
        assertTrue(ServerAccess.localId("") < 0)
    }

    @Test
    fun spokenWordFromServerGetsTheSameKeysAsLocalFiles() {
        // Ein Hörbuch vom Server (ohne Ordner) und dieselbe Datei auf dem Gerät müssen dieselben Schlüssel haben,
        // sonst passen die Hörpositionen beim Abgleich nicht zusammen.
        val server = strawberrytag.android.resume.WorkInput(
            title = "Kapitel 1", album = "Der Process", albumArtist = "Franz Kafka", artist = "Sprecher", genre = "Hörbuch",
            track = 1, disc = 1, durationMs = 1_801_000, fileName = "Kapitel 1.mp3", folder = "",
        )
        val local = server.copy(fileName = "01 Kapitel 1.mp3", folder = "Music/Hörbücher/Kafka")
        val kind = strawberrytag.android.resume.WorkKey.detectKind(server)
        assertEquals(strawberrytag.android.resume.ResumeRecord.KIND_AUDIOBOOK, kind)
        assertEquals(strawberrytag.android.resume.WorkKey.forSong(local, kind), strawberrytag.android.resume.WorkKey.forSong(server, kind))
        assertEquals(strawberrytag.android.resume.WorkKey.songKey(local), strawberrytag.android.resume.WorkKey.songKey(server))
        assertEquals("", strawberrytag.android.resume.WorkKey.detectKind(server.copy(genre = "Rock")))
    }
}

class ScrobbleRuleTest {
    @Test
    fun halfOrFourMinutesOfSongsFromThirtySeconds() {
        val rule = strawberrytag.android.playback.ServerScrobbler.Companion
        assertFalse(rule.shouldSubmit(29_000, 29_000))
        assertFalse(rule.shouldSubmit(180_000, 89_000))
        assertTrue(rule.shouldSubmit(180_000, 90_000))
        assertFalse(rule.shouldSubmit(3_600_000, 239_000))
        assertTrue(rule.shouldSubmit(3_600_000, 240_000))
        assertFalse(rule.shouldSubmit(0, 500_000))
    }
}

package strawberrytag.android.analyzer

/** Eigene kleine Figuren vor dem Regenbogen, als Zeichen gemalt: ein Zeichen ist ein Pixel, `.` ist durchsichtig. */
class PixelFigure private constructor(frames: List<List<String>>) {
    val width = frames[0][0].length
    val height = frames[0].size

    /** Je Bild die Farben zeilenweise als ARGB, 0 ist durchsichtig. */
    val frames: List<IntArray> = frames.map { rows ->
        require(rows.size == height && rows.all { it.length == width }) { "Größe" }
        IntArray(width * height) { COLORS.getValue(rows[it / width][it % width]) }
    }

    companion object {
        private val COLORS = mapOf(
            '.' to 0, 'k' to 0xFF3A2A24.toInt(), 'o' to 0xFFF0943A.toInt(), 'd' to 0xFFC96A1E.toInt(), 'w' to 0xFFFFF3E0.toInt(),
            'p' to 0xFFF08CA0.toInt(), 'y' to 0xFFFFD54A.toInt(),
        )

        private val CAT_BODY = listOf(
            "............k...k.",
            "k..........kokkkok",
            "ok.........koooook",
            "ko..kkkkkkkokookok",
            ".kokoodoodooooopok",
            "..kooodoodoookkkk.",
            "..kooooooooooook..",
            "..kwwooooowwook...",
        )

        /** Eine laufende Katze. */
        val Cat = PixelFigure(
            listOf(
                CAT_BODY + listOf("..kokok..kokok....", "...k.k....k.k....."),
                CAT_BODY + listOf(".kok..kok.kok.kok.", "..k....k...k...k.."),
            ),
        )

        private val STAR = listOf(
            "......k......",
            ".....kyk.....",
            ".....kyk.....",
            "....kywyk....",
            "kkkkkywykkkkk",
            "kyyyywwwyyyyk",
            ".kyywwwwwyyk.",
            "..kyywwwyyk..",
            "..kyywwwyyk..",
            ".kyyyykyyyyk.",
            ".kyykk.kkyyk.",
            ".kkk.....kkk.",
        )

        /** Ein funkelnder Stern als Komet. */
        val Comet = PixelFigure(listOf(STAR, STAR.map { it.replace("wwwww", "yywyy").replace("www", "ywy") }))
    }
}

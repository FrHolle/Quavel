# Namen behalten: Der Code ist offen, und Fehlermeldungen bleiben so lesbar.
-dontobfuscate

# Sucht die Klassen für Tag-Felder über ihren Namen und legt sie über ihre Konstruktoren an.
-keep class org.jaudiotagger.** { *; }
# Diese Teile braucht nur der Desktop.
-dontwarn java.awt.**
-dontwarn javax.imageio.**
-dontwarn javax.swing.**

# MIDI: Media3 sucht den Player über seinen Namen, der Synthesizer seine Klänge und die Tonausgabe.
-keep class androidx.media3.decoder.midi.** { *; }
-keep class com.jsyn.** { *; }
-keep class com.softsynth.** { *; }
-dontwarn javax.sound.**

# Bilddecoder: Der native Teil ruft in den Java-Teil zurück.
-keep class org.aomedia.avif.** { *; }
-keep class com.awxkee.jxlcoder.** { *; }

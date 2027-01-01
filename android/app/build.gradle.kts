plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "strawberrytag.android"
    compileSdk = 37

    defaultConfig {
        // Seit 0.11.3, vorher strawberrytag.android. Die Pakete im Code (namespace) behalten den alten Namen.
        applicationId = "quavel.android"
        // Android 11: Schreibzugriff auf fremde Musikdateien über MediaStore.createWriteRequest.
        minSdk = 30
        targetSdk = 37
        versionCode = 23
        versionName = "1.0.0"
    }

    // Handy und Fernseher aus demselben Code; `phone` bleibt unverändert.
    flavorDimensions += "device"
    productFlavors {
        create("phone") {
            dimension = "device"
            isDefault = true
        }
        create("tv") {
            dimension = "device"
            applicationIdSuffix = ".tv"
            // Fire OS 7 ist Android 9. Tags schreiben (braucht Android 11) gibt es am Fernseher nicht.
            minSdk = 28
        }
    }

    buildTypes {
        release {
            // Lässt nicht benutzten Code und Ressourcen weg, vor allem aus der Symbolsammlung.
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            // Zunächst der Debug-Schlüssel, die fertige APK wird danach mit dem eigenen Schlüssel neu signiert.
            // Herausgegeben wird der Release-Build: Im Debug-Build dauert die Schlüsselableitung (scrypt) für den Sync-Ordner Minuten statt Sekunden,
            // und die App-Daten wären über adb auslesbar.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        // Für BuildConfig.VERSION_NAME, z. B. im User-Agent für MusicBrainz.
        buildConfig = true
    }

    androidResources {
        // Nur die Sprachen der App, damit Texte aus Bibliotheken nicht in einer weiteren Sprache erscheinen.
        localeFilters += listOf("en", "de")
    }

    packaging {
        resources.excludes += setOf("META-INF/LICENSE*", "META-INF/NOTICE*")
        // Die Bilddecoder gepackt ablegen, das halbiert ihren Anteil am Download.
        jniLibs.useLegacyPackaging = true
    }

    // Keine Angaben zu den Abhängigkeiten in das Paket schreiben.
    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2026.09.00")
    implementation(composeBom)
    implementation("androidx.compose.material3:material3:1.5.0")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.animation:animation")
    implementation("androidx.compose.material:material-icons-extended:1.7.8")
    debugImplementation("androidx.compose.ui:ui-tooling")

    implementation("androidx.core:core-ktx:1.19.1")
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.11.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    implementation("androidx.datastore:datastore-preferences:1.3.0")
    implementation("androidx.palette:palette-ktx:1.1.0")

    implementation("androidx.media3:media3-exoplayer:1.11.1")
    implementation("androidx.media3:media3-session:1.11.1")
    // MIDI-Dateien: Media3 (Apache-2.0) mit den Klängen von Sonivox und dem Synthesizer JSyn (Apache-2.0). Dieselbe Version wie oben.
    implementation("androidx.media3:media3-exoplayer-midi:1.11.1")

    // Media3 verlangt eine ältere Fassung. Der Eintrag kann weg, sobald Media3 mindestens diese mitbringt.
    constraints { implementation("com.google.guava:guava:33.7.2-android") }

    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.11.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-guava:1.11.0")

    // Tags lesen und schreiben (ID3v1/v2, Vorbis Comments, FLAC, MP4, WMA, WAV, AIFF, DSF); Opus schreibt die App selbst.
    implementation("net.jthink:jaudiotagger:3.0.1")

    // Cover in Formaten, die Android nicht selbst liest. AVIF: offizielle Anbindung von libavif (BSD-2-Clause).
    implementation("org.aomedia.avif.android:avif:1.3.0.841110fd")
    // JPEG XL: jxl-coder (Apache-2.0) mit dem Decoder jxl-rs von libjxl (BSD-3-Clause),
    // den es ab 3.0.0 gibt. AppCompat und Material benutzt die App davon nicht.
    implementation("io.github.awxkee:jxl-coder:3.0.0-alpha12") {
        exclude(group = "androidx.appcompat")
        exclude(group = "com.google.android.material")
    }

    testImplementation("junit:junit:4.13.2")
    // org.json steckt in android.jar nur als Attrappe; für die Unit-Tests der LRCLIB-Antworten die echte Bibliothek.
    testImplementation("org.json:json:20261213")
}

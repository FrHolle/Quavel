pluginManagement {
    repositories {
        google()
        mavenCentral()
    }
    // Das Kotlin-Plugin kommt direkt aus Maven Central, ohne Gradle-Plugin-Portal.
    resolutionStrategy {
        eachPlugin {
            if (requested.id.id == "org.jetbrains.kotlin.android") {
                useModule("org.jetbrains.kotlin:kotlin-gradle-plugin:${requested.version}")
            }
        }
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
        // JitPack liefert nur den Synthesizer JSyn, den das MIDI-Modul von Media3 braucht und den es sonst nirgends gibt.
        // Seine Prüfsummen stehen in gradle/verification-metadata.xml.
        exclusiveContent {
            forRepository { maven("https://jitpack.io") }
            filter { includeVersion("com.github.philburk", "jsyn", "3f6b44b853bccc0d2e3027104d575fcc5ccb6d4e") }
        }
    }
}

rootProject.name = "strawberrytag-android"
include(":app")

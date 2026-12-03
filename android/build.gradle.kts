import java.util.Properties

plugins {
    alias(libs.plugins.android.application) apply false
    alias(libs.plugins.kotlin.android) apply false
    alias(libs.plugins.ktlint) apply false
}

// Opzionale, per macchina: `karaoke.buildRoot` in local.properties sposta le cartelle di build
// fuori dal repository. Serve quando il repository sta in OneDrive, che blocca i file di build
// durante la sincronizzazione (vedi CONTRIBUTING.md).
val localProperties =
    Properties().apply {
        val file = rootProject.file("local.properties")
        if (file.exists()) file.inputStream().use { load(it) }
    }
localProperties.getProperty("karaoke.buildRoot")?.let { root ->
    allprojects {
        layout.buildDirectory.set(file("$root/${project.name}"))
    }
}

// Where kompozc is: set in Settings, Tools, Kompoz; else KOMPOZC from the environment; else one
// built in the project, the newest (BuiltKompozc); else kompozc on PATH, the user's shell's (the IDE
// started from the desktop has a PATH of its own); else none.
package com.plyg.kompoz

import com.intellij.openapi.components.PersistentStateComponent
import com.intellij.openapi.components.Service
import com.intellij.openapi.components.State
import com.intellij.openapi.components.Storage
import com.intellij.openapi.components.service
import com.intellij.openapi.options.BoundConfigurable
import com.intellij.openapi.project.Project
import com.intellij.openapi.util.SystemInfo
import com.intellij.util.EnvironmentUtil
import com.intellij.ui.dsl.builder.bindText
import com.intellij.ui.dsl.builder.columns
import com.intellij.ui.dsl.builder.COLUMNS_LARGE
import com.intellij.ui.dsl.builder.panel
import java.io.File

@Service(Service.Level.APP)
@State(name = "KompozSettings", storages = [Storage("kompoz.xml")])
class KompozSettings : PersistentStateComponent<KompozSettings.Values> {
    class Values {
        var kompozcPath: String = ""
    }

    private var values = Values()

    override fun getState(): Values = values

    override fun loadState(state: Values) {
        values = state
    }

    var kompozcPath: String
        get() = values.kompozcPath
        set(value) {
            values.kompozcPath = value.trim()
        }

    companion object {
        // (a set one that isn't there is none: the one asked for, not another)
        fun kompozc(project: Project): String? {
            service<KompozSettings>().kompozcPath.takeIf { it.isNotEmpty() }?.let { return executable(it) }
            System.getenv("KOMPOZC")?.takeIf { it.isNotEmpty() }?.let { return executable(it) }
            val name = if (SystemInfo.isWindows) "kompozc.exe" else "kompozc"
            project.basePath?.let { BuiltKompozc.newest(File(it), name) }?.let { return it.path }
            return executable(name)
        }

        // A path as it is, where it is a program; a name on PATH, the user's shell's.
        private fun executable(command: String): String? =
            if (command.contains('/') || command.contains('\\')) File(command).takeIf { it.isFile && it.canExecute() }?.path
            else EnvironmentUtil.getValue("PATH").orEmpty().split(File.pathSeparatorChar).filter { it.isNotEmpty() }
                .map { File(it, command) }.firstOrNull { it.isFile && it.canExecute() }?.path
    }
}

class KompozConfigurable : BoundConfigurable("Kompoz") {
    override fun createPanel() = panel {
        row("kompozc:") {
            textField()
                .bindText(service<KompozSettings>()::kompozcPath)
                .columns(COLUMNS_LARGE)
                .comment("Empty: KOMPOZC from the environment, else the newest kompozc built in the project (in build*/, cmake-build-*/ or out/), else kompozc on PATH.")
        }
    }
}

/**
 * kompozc built in a project: in a build directory at its root (build, build-*, cmake-build-* as CLion names its
 * profiles', out), or one or two directories down in it (CMake presets' build/<preset>, out/build/<preset>); the
 * Kompoz repository's own (compiler/kompozc) or, in a project that takes Kompoz with FetchContent, Kompoz's
 * (_deps/kompoz-build/compiler/kompozc). The newest of them.
 */
object BuiltKompozc {
    private fun isBuildDirectory(name: String) = name == "build" || name.startsWith("build-") || name.startsWith("cmake-build-") || name == "out"

    fun newest(root: File, name: String): File? {
        val roots = root.listFiles { f -> f.isDirectory && isBuildDirectory(f.name) }.orEmpty().toList()
        val levels = generateSequence(roots) { level -> level.flatMap { it.listFiles(File::isDirectory).orEmpty().toList() } }.take(3)
        return levels.flatten()
            .flatMap { sequenceOf(File(it, "compiler/$name"), File(it, "_deps/kompoz-build/compiler/$name")) }
            .filter { it.isFile && it.canExecute() }
            .maxByOrNull { it.lastModified() }
    }
}

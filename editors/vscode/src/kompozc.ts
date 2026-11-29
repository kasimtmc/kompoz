// Where kompozc is, as the CLion plugin finds it (KompozSettings.kt): the setting; else KOMPOZC from
// the environment; else the newest built in a workspace folder (builtKompozc); else kompozc on PATH;
// else none. A set one that isn't there is none: the one asked for, not another.

import * as fs from "fs";
import * as path from "path";

export interface Where {
    setting: string;
    env: NodeJS.ProcessEnv;
    folders: string[];  // the workspace folders' paths
    windows: boolean;
}

export function findKompozc(where: Where): string | undefined {
    const name = where.windows ? "kompozc.exe" : "kompozc";
    const set = where.setting.trim() || where.env.KOMPOZC;
    if (set) return executable(set, where);
    let newest: { file: string; time: number } | undefined;
    for (const folder of where.folders) {
        const found = builtKompozc(folder, name);
        if (found && (!newest || found.time > newest.time)) newest = found;
    }
    return newest?.file ?? executable(name, where);
}

const isBuildDirectory = (name: string) => name === "build" || name.startsWith("build-") || name.startsWith("cmake-build-") || name === "out";

function subdirectories(dir: string): string[] {
    try {
        return fs.readdirSync(dir, { withFileTypes: true }).filter((e) => e.isDirectory()).map((e) => path.join(dir, e.name));
    } catch {
        return [];
    }
}

function program(file: string): number | undefined {
    try {
        fs.accessSync(file, fs.constants.X_OK);
        const stat = fs.statSync(file);
        return stat.isFile() ? stat.mtimeMs : undefined;
    } catch {
        return undefined;  // (not there)
    }
}

// kompozc built in a folder: in a build directory at its root (build, build-*, cmake-build-* as CLion names its
// profiles', out), or one or two directories down in it (CMake presets' build/<preset>, out/build/<preset>); the
// Kompoz repository's own (compiler/kompozc) or, in a project that takes Kompoz with FetchContent, Kompoz's
// (_deps/kompoz-build/compiler/kompozc). The newest of them.
export function builtKompozc(folder: string, name: string): { file: string; time: number } | undefined {
    let level = subdirectories(folder).filter((d) => isBuildDirectory(path.basename(d)));
    let newest: { file: string; time: number } | undefined;
    for (let depth = 0; depth < 3; depth++) {
        for (const dir of level) {
            for (const file of [path.join(dir, "compiler", name), path.join(dir, "_deps", "kompoz-build", "compiler", name)]) {
                const time = program(file);
                if (time !== undefined && (!newest || time > newest.time)) newest = { file, time };
            }
        }
        level = level.flatMap(subdirectories);
    }
    return newest;
}

// A path as it is, where it is a program; a name on PATH.
function executable(command: string, where: Where): string | undefined {
    if (command.includes("/") || command.includes("\\")) return program(command) !== undefined ? command : undefined;
    const dirs = (where.env.PATH ?? where.env.Path ?? "").split(where.windows ? ";" : ":").filter((d) => d);
    return dirs.map((d) => path.join(d, command)).find((f) => program(f) !== undefined);
}

/** kompozc's arguments as a language server: --lsp, the clangd to start, clangd's own. */
export function serverArguments(clangdPath: string, clangdArguments: string[]): string[] {
    const args = ["--lsp"];
    if (clangdPath.trim()) args.push("--clangd", clangdPath.trim());
    return args.concat(clangdArguments);
}

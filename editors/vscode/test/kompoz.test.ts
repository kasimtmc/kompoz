import { test } from "node:test";
import * as assert from "node:assert/strict";
import * as fs from "fs";
import * as os from "os";
import * as path from "path";
import { hasKotlin, mayBeKompozable } from "../src/kompozable";
import { findKompozc, serverArguments } from "../src/kompozc";

test("C++ sources with Kotlin declarations are told from plain C++", () => {
    assert.ok(mayBeKompozable("/p/screen.cpp") && mayBeKompozable("a.CC") && mayBeKompozable("b.cxx"));
    assert.ok(!mayBeKompozable("/p/screen.hpp") && !mayBeKompozable("main.kt") && !mayBeKompozable("Makefile"));
    assert.ok(hasKotlin('#include "x.hpp"\n\n@Kompozable\nfun Screen() {\n    Text("a")\n}\n'));
    assert.ok(hasKotlin("val InkBlue = Color(0xFF1E88E5)\n"));
    assert.ok(hasKotlin("private fun helper() = 1\n") && hasKotlin("object Routes\n") && hasKotlin("data class P(val x: Int)\n"));
    assert.ok(hasKotlin("@Serializable\ndata class Item(val id: Int)\n"));
    // C++ that looks a little like it: none at a line's start.
    assert.ok(!hasKotlin("int main() {\n    auto fun = 1;  // fun at no line's start\n}\n"));
    assert.ok(!hasKotlin("class Value { int v; };\nstruct object_ref {};\n// @Kompozable in a comment\n"));
});

test("kompozc is the setting's, else KOMPOZC's, else the newest built in the workspace, else on PATH, else none", () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), "kompoz-vscode-"));
    try {
        const program = (file: string, seconds = 1000) => {
            fs.mkdirSync(path.dirname(file), { recursive: true });
            fs.writeFileSync(file, "#!/bin/sh\n", { mode: 0o755 });
            fs.utimesSync(file, seconds, seconds);
            return file;
        };
        const project = path.join(root, "project");
        fs.mkdirSync(project);
        const bin = path.join(root, "bin");
        const where = { setting: "", env: { PATH: bin }, folders: [project], windows: false };
        assert.equal(findKompozc(where), undefined);  // (none: nothing to start)
        const onPath = program(path.join(bin, "kompozc"));
        assert.equal(findKompozc(where), onPath);
        assert.equal(findKompozc({ ...where, windows: true }), undefined);  // (kompozc.exe there)
        program(path.join(project, "build", "compiler", "kompozc"), 1000);
        const newer = program(path.join(project, "cmake-build-debug", "compiler", "kompozc"), 2000);
        program(path.join(project, "other", "compiler", "kompozc"), 9000);  // (not a build directory)
        assert.equal(findKompozc(where), newer);
        // A preset's build directory, two down, and Kompoz's own in a project that takes it with FetchContent.
        const preset = program(path.join(project, "out", "build", "linux-debug", "compiler", "kompozc"), 3000);
        assert.equal(findKompozc(where), preset);
        const fetched = program(path.join(project, "build-release", "_deps", "kompoz-build", "compiler", "kompozc"), 4000);
        assert.equal(findKompozc(where), fetched);
        // One set is that one, where it is there; else none, not another.
        const set = program(path.join(root, "opt", "kompozc"));
        assert.equal(findKompozc({ ...where, env: { ...where.env, KOMPOZC: set } }), set);
        assert.equal(findKompozc({ ...where, setting: ` ${set} `, env: { KOMPOZC: "/nowhere/kompozc" } }), set);
        assert.equal(findKompozc({ ...where, env: { KOMPOZC: "/nowhere/kompozc" } }), undefined);
        assert.equal(findKompozc({ ...where, setting: "kompozc" }), onPath);  // (a name: on PATH)
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
    }
});

test("the server is started with --lsp, the clangd it is given, then clangd's arguments", () => {
    assert.deepEqual(serverArguments("", []), ["--lsp"]);
    assert.deepEqual(serverArguments("/usr/bin/clangd-19", ["--header-insertion=never"]), ["--lsp", "--clangd", "/usr/bin/clangd-19", "--header-insertion=never"]);
});

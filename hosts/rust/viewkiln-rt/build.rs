//! Build script for `viewkiln-rt` (zero external build-dependencies).
//! Reads `core/runtime/sources.json` as the single source of truth and compiles
//! the frozen C99 engine into a static library `libviewkiln.a`.

use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

fn parse_module_files(manifest: &str, module: &str) -> Vec<String> {
    let needle = format!("\"{module}\"");
    let Some(pos) = manifest.find(&needle) else { return Vec::new() };
    let rest = &manifest[pos + needle.len()..];
    let Some(open) = rest.find('[') else { return Vec::new() };
    let Some(close) = rest[open..].find(']') else { return Vec::new() };
    let body = &rest[open + 1..open + close];
    let mut out = Vec::new();
    let mut i = 0;
    let bytes = body.as_bytes();
    while i < bytes.len() {
        if bytes[i] == b'"' {
            let start = i + 1;
            let mut end = start;
            while end < bytes.len() && bytes[end] != b'"' {
                end += 1;
            }
            if end > start {
                out.push(body[start..end].to_string());
            }
            i = end + 1;
        } else {
            i += 1;
        }
    }
    out
}

fn find_cc() -> (String, Vec<String>) {
    if let Ok(cc) = env::var("CC") {
        if !cc.trim().is_empty() {
            return (cc, Vec::new());
        }
    }
    for cand in ["clang", "gcc", "cc"] {
        if Command::new(cand).arg("--version").output().is_ok() {
            return (cand.to_string(), Vec::new());
        }
    }
    ("cc".to_string(), Vec::new())
}

fn find_ar() -> String {
    if let Ok(ar) = env::var("AR") {
        if !ar.trim().is_empty() {
            return ar;
        }
    }
    for cand in ["llvm-ar", "ar"] {
        if Command::new(cand).arg("--version").output().is_ok() {
            return cand.to_string();
        }
    }
    "ar".to_string()
}

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let runtime_root = manifest_dir
        .parent()
        .and_then(Path::parent)
        .and_then(Path::parent)
        .expect("runtime root");
    let sources_json = runtime_root.join("sources.json");
    println!("cargo:rerun-if-changed={}", sources_json.display());

    let manifest = fs::read_to_string(&sources_json)
        .unwrap_or_else(|e| panic!("read {}: {e}", sources_json.display()));

    let enable_hmr = env::var("CARGO_FEATURE_HMR").is_ok();
    let mut modules = vec![
        "asset", "core", "scene", "render", "motion", "interaction", "vm", "workspace",
    ];
    if enable_hmr {
        modules.push("transport");
    }

    let mut c_files: Vec<PathBuf> = Vec::new();
    for m in &modules {
        for rel in parse_module_files(&manifest, m) {
            c_files.push(runtime_root.join(rel));
        }
    }
    c_files.push(runtime_root.join("backends/software/vk_backend_fb.c"));
    c_files.push(runtime_root.join("backends/software/vk_backend_effects.c"));

    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let obj_dir = out_dir.join("vk_objs");
    fs::create_dir_all(&obj_dir).unwrap();

    let (cc, extra) = find_cc();
    let inc_pub = runtime_root.join("include");
    let mut objs = Vec::with_capacity(c_files.len());

    for src in &c_files {
        println!("cargo:rerun-if-changed={}", src.display());
        let stem = src.file_stem().unwrap().to_string_lossy();
        let obj = obj_dir.join(format!("{stem}.o"));
        let mut cmd = Command::new(&cc);
        for a in &extra {
            cmd.arg(a);
        }
        cmd.arg("-std=c99")
            .arg("-O2")
            .arg("-c")
            .arg(format!("-I{}", inc_pub.display()))
            .arg(format!("-I{}", runtime_root.display()))
            .arg(src)
            .arg("-o")
            .arg(&obj);
        let status = cmd
            .status()
            .unwrap_or_else(|e| panic!("failed to run {cc} on {}: {e}", src.display()));
        assert!(status.success(), "{cc} failed on {}", src.display());
        objs.push(obj);
    }

    let is_msvc = env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc");
    let lib_name = if is_msvc { "viewkiln.lib" } else { "libviewkiln.a" };
    let lib_path = out_dir.join(lib_name);
    let _ = fs::remove_file(&lib_path);

    let ar = find_ar();
    let mut ar_cmd = Command::new(&ar);
    ar_cmd.arg("rcs").arg(&lib_path);
    for o in &objs {
        ar_cmd.arg(o);
    }
    let status = ar_cmd
        .status()
        .unwrap_or_else(|e| panic!("failed to run {ar}: {e}"));
    assert!(status.success(), "{ar} failed");

    println!("cargo:rustc-link-search=native={}", out_dir.display());
    println!("cargo:rustc-link-lib=static=viewkiln");
}

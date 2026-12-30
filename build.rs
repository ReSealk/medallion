use std::{env, path::Path, process::Command};

fn main() {
    if env::var_os("CARGO_FEATURE_DESKTOP").is_none() {
        return;
    }
    println!("cargo:rerun-if-changed=ui");
    println!("cargo:rerun-if-changed=assets");
    println!("cargo:rerun-if-env-changed=MEDALLION_NO_KDE");
    let query = Command::new("qmake6")
        .args(["-query", "QT_INSTALL_LIBEXECS"])
        .output()
        .expect("Install Qt 6 (qmake6 / qt6-base)");
    let rcc = Path::new(std::str::from_utf8(&query.stdout).unwrap().trim()).join("rcc");
    let resource = Path::new(&env::var_os("OUT_DIR").unwrap()).join("resources.cpp");
    assert!(
        Command::new(rcc)
            .args(["--name", "resources"])
            .arg("ui/resources.qrc")
            .arg("-o")
            .arg(&resource)
            .status()
            .expect("Qt rcc")
            .success()
    );

    let mut ui = cc::Build::new();
    ui.cpp(true)
        .std("c++20")
        .flag("-fPIC")
        .flag_if_supported("-Wno-unused-parameter")
        .file("ui/app.cpp")
        .file("ui/widgets.cpp")
        .file("ui/editor.cpp")
        .file(&resource);
    let mut libs = Vec::new();
    for name in ["Qt6MultimediaWidgets", "Qt6Svg", "Qt6DBus", "Qt6Network"] {
        let lib = pkg_config::Config::new()
            .cargo_metadata(false)
            .atleast_version("6.6")
            .probe(name)
            .unwrap_or_else(|_| panic!("Missing {name} >= 6.6"));
        ui.includes(lib.include_paths);
        libs.extend(lib.libs);
        for dir in lib.link_paths {
            println!("cargo:rustc-link-search=native={}", dir.display());
        }
    }
    if Path::new("/usr/include/KF6/KGlobalAccel/KGlobalAccel").exists()
        && env::var_os("MEDALLION_NO_KDE").is_none()
    {
        ui.include("/usr/include/KF6/KGlobalAccel")
            .define("HAS_KDE", None);
        libs.push("KF6GlobalAccel".to_string());
    }
    ui.compile("medallion_ui");
    for lib in libs {
        println!("cargo:rustc-link-lib={lib}");
    }
}

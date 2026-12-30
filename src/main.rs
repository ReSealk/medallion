mod capture;
mod media;
mod render;

use std::{env, ffi::c_int, io, os::unix::process::CommandExt, path::Path, process::Command};
#[cfg(feature = "desktop")]
use std::{
    ffi::{CString, c_char},
    os::unix::ffi::OsStrExt,
};

type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

#[cfg(feature = "desktop")]
unsafe extern "C" {
    fn medallion_ui(argc: c_int, argv: *mut *mut c_char) -> c_int;
}

// Don't keep recording or encoding if the corresponding owner disappears.
fn owned_child(name: &str, signal: c_int) -> Command {
    let mut cmd = Command::new(name);
    let owner = std::process::id() as i32;
    // SAFETY: only async-signal-safe operations between fork and exec.
    unsafe {
        cmd.pre_exec(move || {
            if libc::prctl(libc::PR_SET_PDEATHSIG, signal) == -1 {
                return Err(io::Error::last_os_error());
            }
            if libc::getppid() != owner {
                return Err(io::Error::from_raw_os_error(libc::EPIPE));
            }
            Ok(())
        });
    }
    cmd
}

fn run() -> Result<i32> {
    let args: Vec<_> = env::args_os().collect();
    let option = args.get(1).and_then(|arg| arg.to_str()).unwrap_or_default();
    let input = || {
        args.get(2)
            .and_then(|arg| arg.to_str())
            .ok_or("Нет параметров задания")
    };
    match option {
        "--capture" => capture::run(serde_json::from_str(input()?)?)?,
        "--inspect" => media::inspect(Path::new(input()?), args.get(3).map(Path::new))?,
        "--strip" => media::strip(
            Path::new(input()?),
            args.get(3)
                .ok_or("Нет длительности")?
                .to_str()
                .ok_or("Время")?
                .parse()?,
        )?,
        "--render" => render::run(serde_json::from_str(input()?)?)?,
        "--discord" => {
            let output = args.get(3).ok_or("Укажите имя нового файла MP4")?;
            render::run(render::Job::discord(input()?.into(), output.into()))?;
        }
        "--help" | "-h" => println!(
            "Medallion — запись и монтаж клипов\n  medallion [видео] | --editor | --background\n  medallion --status | --save | --screenshot | --record | --stop | --quit\n  medallion --discord ВХОД ВЫХОД.mp4"
        ),
        "--version" => println!("Medallion {}", env!("CARGO_PKG_VERSION")),
        #[cfg(not(feature = "desktop"))]
        _ => return Err("Соберите с функцией desktop".into()),
        #[cfg(feature = "desktop")]
        _ => {
            let strings: Vec<_> = args
                .iter()
                .map(|s| CString::new(s.as_bytes()).unwrap())
                .collect();
            let mut argv: Vec<_> = strings.into_iter().map(CString::into_raw).collect();
            let allocated = argv.clone();
            argv.push(std::ptr::null_mut());
            // QApplication may reorder the argv pointers. Keep the originals for freeing.
            unsafe {
                let code = medallion_ui(allocated.len() as c_int, argv.as_mut_ptr());
                for arg in allocated {
                    drop(CString::from_raw(arg));
                }
                return Ok(code);
            }
        }
    }
    Ok(0)
}

fn main() {
    match run() {
        Ok(code) => std::process::exit(code),
        Err(e) => {
            eprintln!("{e}");
            std::process::exit(1);
        }
    }
}

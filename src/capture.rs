use crate::{Result, owned_child};
use serde::Deserialize;
use serde_json::{Value, json};
use std::{
    fs,
    io::{self, BufRead, BufReader, Write},
    os::unix::net::UnixStream,
    path::{Path, PathBuf},
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};

#[derive(Deserialize)]
pub struct Config {
    folder: PathBuf,
    runtime: PathBuf,
    monitor: String,
    seconds: u32,
    fps: u32,
    mbps: u32,
    size: String,
    desktop: bool,
    mic: bool,
    cursor: bool,
}

impl Config {
    fn recorder(&self, socket: &Path) -> Result<Command> {
        if !(2..=600).contains(&self.seconds)
            || !(2..=50).contains(&self.mbps)
            || ![24, 30, 60, 90, 120].contains(&self.fps)
            || !["0x0", "1280x720", "1920x1080", "2560x1440"].contains(&self.size.as_str())
            || self.monitor.is_empty()
            || self.monitor.contains([';', '|', '/'])
        {
            return Err("Проверьте параметры записи".into());
        }
        let mut cmd = owned_child("gpu-screen-recorder", libc::SIGINT);
        cmd.stdin(Stdio::null()).stdout(Stdio::null()).args([
            "-w",
            &self.monitor,
            "-s",
            &self.size,
            "-f",
            &self.fps.to_string(),
            "-fm",
            "vfr",
            "-c",
            "mp4",
            "-k",
            "h264",
            "-encoder",
            "gpu",
            "-fallback-cpu-encoding",
            "no",
            "-bm",
            "cbr",
            "-q",
            &(self.mbps * 1000).to_string(),
            "-keyint",
            "1",
            "-r",
            &self.seconds.to_string(),
            "-replay-storage",
            "ram",
            "-restart-replay-on-save",
            "no",
            "-cursor",
            if self.cursor { "yes" } else { "no" },
            "-exclude-metadata",
            "yes",
            "-v",
            "no",
        ]);
        let audio = match (self.desktop, self.mic) {
            (true, true) => "default_output|default_input",
            (true, false) => "default_output",
            (false, true) => "default_input",
            (false, false) => "",
        };
        if !audio.is_empty() {
            cmd.args(["-a", audio, "-ac", "aac", "-ab", "160"]);
        }
        cmd.arg("-o")
            .arg(&self.folder)
            .arg("-ro")
            .arg(&self.folder)
            .arg("-ipc")
            .arg(socket);
        Ok(cmd)
    }
}

// Open a fresh connection for each request. GSR replies to save/stop only
// after closing the file; the UI never indexes a partially written replay.
fn request(path: &Path, name: &str) -> Result<String> {
    let mut stream = UnixStream::connect(path)?;
    stream.set_read_timeout(Some(Duration::from_secs(30)))?;
    writeln!(stream, "{}", json!({"id":1,"name":name}))?;
    let mut line = String::new();
    BufReader::new(stream).read_line(&mut line)?;
    let reply: Value = serde_json::from_str(&line)?;
    let data = reply["data"].as_str().unwrap_or_default().to_owned();
    if reply["result"] != "ok" {
        return Err(format!("GPU Screen Recorder: {data}").into());
    }
    Ok(data)
}

fn report(event: &str, value: &str) {
    let _ = writeln!(
        io::stdout().lock(),
        "{}",
        json!({"event":event,"value":value})
    );
}

fn control(socket: &Path, pid: i32) {
    let started = Instant::now();
    while UnixStream::connect(socket).is_err() {
        if started.elapsed() > Duration::from_secs(90) {
            eprintln!("Нет ответа от GPU Screen Recorder");
            unsafe {
                libc::kill(pid, libc::SIGINT);
            }
            return;
        }
        thread::sleep(Duration::from_millis(60));
    }
    report("ready", "");
    let mut recording = false;
    for line in io::stdin().lock().lines().map_while(io::Result::ok) {
        let (cmd, event) = match line.as_str() {
            "save" => ("save-replay", "saved"),
            "record" if recording => ("stop-replay-recording", "ended"),
            "record" => ("start-replay-recording", "recording"),
            "stop" => break,
            _ => continue,
        };
        match request(socket, cmd) {
            Ok(value) => {
                if line == "record" {
                    recording = !recording;
                }
                report(event, &value);
            }
            Err(e) => report("problem", &e.to_string()),
        }
    }
    if recording {
        match request(socket, "stop-replay-recording") {
            Ok(path) => report("ended", &path),
            Err(e) => report("problem", &e.to_string()),
        }
    }
    if request(socket, "stop").is_err() {
        // Only signal this exact child, never another user's recording session.
        unsafe {
            libc::kill(pid, libc::SIGINT);
        }
    }
}

pub fn run(config: Config) -> Result<()> {
    fs::create_dir_all(&config.folder)?;
    let socket = config
        .runtime
        .join(format!("medallion-{}.sock", std::process::id()));
    let mut recorder = config
        .recorder(&socket)?
        .spawn()
        .map_err(|e| format!("Не удалось запустить gpu-screen-recorder: {e}"))?;
    let pid = recorder.id() as i32;
    let path = socket.clone();
    // The main thread blocks in wait; the command thread blocks on stdin.
    // No periodic IPC, directory scans or timers while a game is running.
    thread::spawn(move || control(&path, pid));
    let status = recorder.wait()?;
    let _ = fs::remove_file(socket);
    if !status.success() {
        return Err(format!("GPU Screen Recorder: {status}").into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn selected_sources_and_bounded_buffer() {
        let mut config = Config {
            monitor: "DP-2".into(),
            seconds: 45,
            mbps: 8,
            fps: 30,
            size: "1280x720".into(),
            cursor: false,
            mic: false,
            desktop: true,
            runtime: "/run".into(),
            folder: "/clips".into(),
        };
        let cmd = config.recorder(Path::new("capture.sock")).unwrap();
        let args = cmd
            .get_args()
            .map(|s| s.to_str().unwrap())
            .collect::<Vec<_>>()
            .join(" ");
        for s in [
            "-w DP-2",
            "-r 45 ",
            "-q 8000",
            "-a default_output ",
            "-encoder gpu",
            "-replay-storage ram",
            "-cursor no",
        ] {
            assert!(args.contains(s), "{args}");
        }
        assert!(!args.contains("default_input"));
        config.seconds = 0;
        assert!(config.recorder(Path::new("capture.sock")).is_err());
    }
}

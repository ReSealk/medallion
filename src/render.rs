use crate::{
    Result,
    media::{self, Info},
};
use serde::Deserialize;
use serde_json::json;
use std::{
    fs,
    io::{BufRead, BufReader, Read},
    os::unix::fs::OpenOptionsExt,
    path::{Path, PathBuf},
    process::Stdio,
    sync::atomic::{AtomicBool, Ordering},
    thread,
};

pub const DISCORD_BYTES: u64 = 19_000_000;
static CANCEL: AtomicBool = AtomicBool::new(false);
extern "C" fn cancel(_: libc::c_int) {
    CANCEL.store(true, Ordering::Relaxed);
}

#[derive(Deserialize)]
#[serde(default)]
pub struct Job {
    input: PathBuf,
    output: PathBuf,
    start: f64,
    end: Option<f64>,
    speed: f64,
    volume: f64,
    limit: Option<u64>,
    height: u32,
    cpu: bool,
}

impl Default for Job {
    fn default() -> Self {
        Self {
            input: PathBuf::new(),
            output: PathBuf::new(),
            start: 0.,
            end: None,
            speed: 1.,
            volume: 1.,
            limit: None,
            height: 0,
            cpu: false,
        }
    }
}

impl Job {
    pub fn discord(input: PathBuf, output: PathBuf) -> Self {
        Self {
            input,
            output,
            limit: Some(DISCORD_BYTES),
            ..Self::default()
        }
    }
}

struct Plan {
    span: f64,
    duration: f64,
    audio_k: u64,
    video_k: u64,
    remux: bool,
}

impl Plan {
    fn new(job: &Job, info: &Info) -> Result<Self> {
        let end = job.end.unwrap_or(info.duration).min(info.duration);
        let span = end - job.start;
        if !(0.5..=2.).contains(&job.speed)
            || !(0.0..=1.0).contains(&job.volume)
            || job.start < 0.
            || span < 0.04
        {
            return Err("Неверные границы, скорость или громкость".into());
        }
        let duration = span / job.speed;
        let audio = job.volume > 0. && info.audio.is_some();
        let (audio_k, video_k) = if let Some(limit) = job.limit {
            if !(1_000_000..=DISCORD_BYTES).contains(&limit) {
                return Err("Недопустимый лимит файла".into());
            }
            // Decimal MB. Leave room for AAC, MP4 tables and rate-control variance.
            let total = (limit as f64 * 8. * 0.91 / (duration * 1000.)) as u64;
            let audio_k = if !audio {
                0
            } else if total >= 1600 {
                128
            } else if total >= 650 {
                96
            } else {
                64
            };
            let video_k = total.saturating_sub(audio_k).min(35_000);
            if video_k < 100 {
                return Err("Клип слишком длинный для этого лимита. Сократите выделение.".into());
            }
            (audio_k, video_k)
        } else {
            (if audio { 192 } else { 0 }, 0)
        };
        let remux = job.start == 0.
            && (end - info.duration).abs() < 0.002
            && job.speed == 1.
            && (!audio || (job.volume == 1. && info.audio.as_deref() == Some("aac")))
            && info.codec == "h264"
            && info.pixel == "yuv420p"
            && job.height == 0
            && job.limit.is_none_or(|cap| info.bytes <= cap);
        Ok(Self {
            span,
            duration,
            audio_k,
            video_k,
            remux,
        })
    }

    fn geometry(&self, job: &Job, info: &Info) -> (u32, u32, f64) {
        let short = match self.video_k {
            0 => job.height,
            1..=350 => 240,
            351..=750 => 360,
            751..=1350 => 480,
            1351..=2300 => 540,
            2301..=4000 => 720,
            4001..=6200 => 900,
            _ => 1080,
        };
        let (w, h) = (info.width as f64, info.height as f64);
        let scale = if short == 0 {
            1.
        } else {
            let edge = short as f64;
            (edge / w.min(h)).min((edge * 16. / 9.) / w.max(h)).min(1.)
        };
        let even = |d: f64| ((d * scale / 2.).round() as u32).max(1) * 2;
        let fps_limit = if self.video_k == 0 {
            120.
        } else if self.video_k < 600 {
            24.
        } else if self.video_k < 6200 {
            30.
        } else {
            60.
        };
        (
            even(w),
            even(h),
            (info.fps * job.speed).clamp(1., fps_limit),
        )
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Encoder {
    Remux,
    Cuda,
    Nvenc,
    Cpu,
}

impl Encoder {
    fn name(self) -> &'static str {
        match self {
            Self::Remux => "MP4",
            Self::Cuda => "CUDA + NVENC",
            Self::Nvenc => "NVENC",
            Self::Cpu => "x264",
        }
    }
}

// A private sibling file is published only after checking the actual byte count.
// Hard-linking atomically refuses to overwrite any existing file, including the input.
struct Pending(PathBuf);
impl Drop for Pending {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.0);
    }
}

fn encode(
    job: &Job,
    info: &Info,
    plan: &Plan,
    encoder: Encoder,
    temp: &Path,
    attempt: usize,
) -> Result<()> {
    let mut cmd = media::ffmpeg();
    cmd.args([
        "-y",
        "-progress",
        "pipe:1",
        "-nostats",
        "-stats_period",
        "0.25",
    ]);
    if encoder == Encoder::Cuda {
        cmd.args(["-hwaccel", "cuda", "-hwaccel_output_format", "cuda"]);
    }
    if encoder != Encoder::Remux {
        cmd.args([
            "-ss",
            &format!("{:.6}", job.start),
            "-t",
            &format!("{:.6}", plan.span),
        ]);
    }
    cmd.arg("-i").arg(&job.input).args([
        "-map",
        "0:V:0",
        "-map_metadata",
        "-1",
        "-map_chapters",
        "-1",
        "-sn",
        "-dn",
    ]);
    if plan.audio_k > 0 {
        cmd.args(["-map", "0:a:0"]);
    } else {
        cmd.arg("-an");
    }
    if encoder == Encoder::Remux {
        cmd.args(["-c", "copy"]);
    } else {
        let (w, h, fps) = plan.geometry(job, info);
        let resize = if encoder == Encoder::Cuda {
            format!("scale_cuda={w}:{h}:format=nv12")
        } else {
            format!("scale={w}:{h}:flags=bicubic,format=yuv420p")
        };
        let vf = format!(
            "setpts=(PTS-STARTPTS)/{},fps={fps:.6},{resize},setsar=1",
            job.speed
        );
        cmd.args(["-vf", &vf]);
        if encoder == Encoder::Cpu {
            cmd.args(["-c:v", "libx264", "-preset", "veryfast", "-threads:v", "2"]);
            if job.limit.is_none() {
                cmd.args(["-crf", "18"]);
            }
        } else {
            cmd.args(["-c:v", "h264_nvenc", "-preset", "p4", "-rc", "vbr"]);
            if job.limit.is_none() {
                cmd.args(["-cq", "18", "-b:v", "0"]);
            }
        }
        if job.limit.is_some() {
            let k = plan.video_k;
            cmd.args([
                "-b:v",
                &format!("{k}k"),
                "-maxrate",
                &format!("{}k", k * 11 / 10),
                "-bufsize",
                &format!("{k}k"),
            ]);
        }
        if plan.audio_k > 0 {
            cmd.args([
                "-af",
                &format!("atempo={},volume={}", job.speed, job.volume),
                "-c:a",
                "aac",
                "-ac",
                "2",
                "-ar",
                "48000",
                "-b:a",
                &format!("{}k", plan.audio_k),
            ]);
        }
    }
    cmd.args(["-movflags", "+faststart", "-f", "mp4"]).arg(temp);
    println!(
        "{}",
        json!({"encoder":encoder.name(),"attempt":attempt,"progress":0})
    );
    let mut child = cmd
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("Не удалось запустить FFmpeg: {e}"))?;
    let mut err = child.stderr.take().unwrap();
    let errors = thread::spawn(move || {
        let mut log = Vec::new();
        let mut buf = [0; 4096];
        while let Ok(n) = err.read(&mut buf) {
            if n == 0 {
                break;
            }
            log.extend_from_slice(&buf[..n]);
            if log.len() > 8192 {
                log.drain(..log.len() - 8192);
            }
        }
        String::from_utf8_lossy(&log).into_owned()
    });
    for line in BufReader::new(child.stdout.take().unwrap())
        .lines()
        .map_while(std::result::Result::ok)
    {
        if CANCEL.load(Ordering::Relaxed) {
            let _ = child.kill();
            break;
        }
        if let Some(us) = line
            .strip_prefix("out_time_us=")
            .and_then(|s| s.parse::<f64>().ok())
        {
            let percent = (us / 10_000. / plan.duration).clamp(0., 99.) as u32;
            println!("{}", json!({"progress":percent}));
        }
    }
    let status = child.wait()?;
    let log = errors.join().unwrap_or_default();
    if !status.success() {
        return Err(format!("FFmpeg: {}", log.trim()).into());
    }
    Ok(())
}

pub fn run(mut job: Job) -> Result<()> {
    unsafe {
        libc::nice(8);
        libc::signal(libc::SIGTERM, cancel as *const () as libc::sighandler_t);
        libc::signal(libc::SIGINT, cancel as *const () as libc::sighandler_t);
    }
    job.input = fs::canonicalize(&job.input)?;
    if job.output.exists() {
        return Err("Такой файл уже есть. Выберите новое имя.".into());
    }
    let info = media::probe(&job.input)?;
    let mut plan = Plan::new(&job, &info)?;
    let folder = job.output.parent().ok_or("Укажите папку вывода")?;
    fs::create_dir_all(folder)?;
    let tmp = folder.join(format!(".medallion-{}.part", std::process::id()));
    fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(&tmp)?;
    let temp = Pending(tmp);
    let hw = !job.cpu && Path::new("/dev/nvidia0").exists();
    let best = if hw { Encoder::Cuda } else { Encoder::Cpu };
    let mut encoder = if plan.remux { Encoder::Remux } else { best };
    let mut attempt = 1;
    loop {
        let result = encode(&job, &info, &plan, encoder, &temp.0, attempt);
        if CANCEL.load(Ordering::Relaxed) {
            return Err("Экспорт отменён".into());
        }
        if let Err(e) = result {
            encoder = match encoder {
                Encoder::Remux => best,
                Encoder::Cuda => Encoder::Nvenc,
                Encoder::Nvenc => Encoder::Cpu,
                Encoder::Cpu => return Err(e),
            };
            continue;
        }
        let bytes = fs::metadata(&temp.0)?.len();
        if let Some(cap) = job.limit.filter(|cap| bytes > *cap) {
            if attempt >= 4 {
                return Err("Не удалось уложиться в лимит. Сократите выделение.".into());
            }
            if encoder == Encoder::Remux {
                encoder = best;
            }
            plan.video_k = (plan.video_k * cap / bytes * 90 / 100).max(60);
            attempt += 1;
            continue;
        }
        let check = media::probe(&temp.0)?;
        if check.codec != "h264" || check.duration < plan.duration * 0.97 - 0.10 {
            return Err("Не удалось сохранить весь выбранный фрагмент".into());
        }
        fs::hard_link(&temp.0, &job.output)?;
        println!(
            "{}",
            json!({"progress":100,"bytes":bytes,"duration":check.duration,"output":job.output})
        );
        return Ok(());
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn source() -> Info {
        Info {
            duration: 60.,
            width: 1920,
            height: 1080,
            fps: 60.,
            codec: "h264".into(),
            pixel: "yuv420p".into(),
            audio: Some("aac".into()),
            bytes: 70_000_000,
        }
    }
    #[test]
    fn budget_includes_audio_and_speed() {
        let info = source();
        let mut job = Job::discord("a".into(), "b".into());
        for speed in [0.5, 1., 2.] {
            job.speed = speed;
            let p = Plan::new(&job, &info).unwrap();
            assert_eq!(p.duration, 60. / speed);
            assert!((p.video_k + p.audio_k) as f64 * 125. * p.duration < DISCORD_BYTES as f64);
            assert!(!p.remux);
        }
    }
    #[test]
    fn fast_path_requires_compatible_unchanged_clip() {
        let mut info = source();
        info.bytes = 10_000_000;
        let mut job = Job::discord("a".into(), "b".into());
        assert!(Plan::new(&job, &info).unwrap().remux);
        job.volume = 0.5;
        assert!(!Plan::new(&job, &info).unwrap().remux);
        job.volume = 0.;
        assert_eq!(Plan::new(&job, &info).unwrap().audio_k, 0);
        job.start = 61.;
        assert!(Plan::new(&job, &info).is_err());
    }
    #[test]
    fn no_upscaling_portrait_even_pixels() {
        let mut info = source();
        info.width = 359;
        info.height = 641;
        let job = Job::discord("a".into(), "b".into());
        let (w, h, fps) = Plan::new(&job, &info).unwrap().geometry(&job, &info);
        assert_eq!((w, h, fps), (360, 642, 30.));
    }
}

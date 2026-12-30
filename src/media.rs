use crate::{Result, owned_child};
use serde::Serialize;
use serde_json::Value;
use std::{
    fs,
    io::{self, Write},
    path::Path,
    process::{Command, Stdio},
};

#[derive(Serialize, Debug)]
pub struct Info {
    pub duration: f64,
    pub width: u32,
    pub height: u32,
    pub fps: f64,
    pub codec: String,
    pub pixel: String,
    pub audio: Option<String>,
    pub bytes: u64,
}

fn rate(s: &str) -> Option<f64> {
    let (num, den) = s.split_once('/').unwrap_or((s, "1"));
    let value = num.parse::<f64>().ok()? / den.parse::<f64>().ok()?;
    (value.is_finite() && value > 0.).then_some(value)
}

pub fn probe(path: &Path) -> Result<Info> {
    let path = fs::canonicalize(path)?;
    let meta = path.metadata()?;
    if !meta.is_file() {
        return Err("Выберите видеофайл".into());
    }
    let out = owned_child("ffprobe",libc::SIGTERM)
        .args(["-v","error","-protocol_whitelist","file,pipe","-of","json","-show_entries",
            "stream=codec_type,codec_name,pix_fmt,width,height,avg_frame_rate,r_frame_rate,duration:stream_disposition=attached_pic:stream_side_data=rotation:format=duration"])
        .arg(path).output().map_err(|e| format!("Не удалось запустить ffprobe: {e}"))?;
    if !out.status.success() {
        return Err(format!(
            "Не удалось прочесть видео: {}",
            String::from_utf8_lossy(&out.stderr).trim()
        )
        .into());
    }
    let json: Value = serde_json::from_slice(&out.stdout)?;
    let streams = json["streams"].as_array().ok_or("Нет видеодорожек")?;
    let video = streams
        .iter()
        .find(|s| s["codec_type"] == "video" && s["disposition"]["attached_pic"] != 1)
        .ok_or("В файле нет видеодорожки")?;
    let audio = streams
        .iter()
        .find(|s| s["codec_type"] == "audio")
        .map(|s| s["codec_name"].as_str().unwrap_or_default().to_string());
    let duration = [&video["duration"], &json["format"]["duration"]]
        .into_iter()
        .find_map(|s| rate(s.as_str()?))
        .ok_or("Неизвестная длительность видео")?;
    let fps = ["avg_frame_rate", "r_frame_rate"]
        .into_iter()
        .find_map(|key| rate(video[key].as_str()?))
        .unwrap_or(30.);
    let mut width = video["width"].as_u64().unwrap_or(0) as u32;
    let mut height = video["height"].as_u64().unwrap_or(0) as u32;
    if width < 2 || height < 2 {
        return Err("Некорректный размер кадра".into());
    }
    if let Some(list) = video["side_data_list"].as_array() {
        if list
            .iter()
            .any(|d| d["rotation"].as_i64().unwrap_or(0).abs() % 180 == 90)
        {
            std::mem::swap(&mut width, &mut height);
        }
    }
    Ok(Info {
        duration,
        width,
        height,
        fps,
        codec: video["codec_name"].as_str().unwrap_or_default().into(),
        pixel: video["pix_fmt"].as_str().unwrap_or_default().into(),
        audio,
        bytes: meta.len(),
    })
}

pub fn ffmpeg() -> Command {
    let mut cmd = owned_child("ffmpeg", libc::SIGTERM);
    cmd.stdin(Stdio::null()).args([
        "-nostdin",
        "-loglevel",
        "error",
        "-hide_banner",
        "-protocol_whitelist",
        "file,pipe",
        "-threads",
        "2",
        "-filter_threads",
        "2",
    ]);
    cmd
}

pub fn inspect(path: &Path, thumb: Option<&Path>) -> Result<()> {
    let info = probe(path)?;
    if let Some(thumb) = thumb {
        let seek = (info.duration * 0.2).min(3.0);
        let _ = ffmpeg().args(["-ss", &seek.to_string(), "-i"]).arg(fs::canonicalize(path)?)
            .args(["-map","0:V:0","-an","-vf","scale=256:144:force_original_aspect_ratio=decrease,pad=256:144:(ow-iw)/2:(oh-ih)/2",
                "-frames:v","1","-c:v","mjpeg","-q:v","4","-threads","1","-y"]).arg(thumb).status();
    }
    println!("{}", serde_json::to_string(&info)?);
    Ok(())
}

pub fn strip(path: &Path, seconds: f64) -> Result<()> {
    if !(0.05..=600.).contains(&seconds) {
        return Err("Слишком длинный ролик для ленты кадров".into());
    }
    let filter = format!(
        "scale=128:72:force_original_aspect_ratio=increase,crop=128:72,tpad=stop_mode=clone:stop_duration={seconds:.4},fps=12/{seconds:.6}:round=up,tile=12x1"
    );
    let mut cmd = ffmpeg();
    if seconds > 8. {
        cmd.args(["-skip_frame", "nokey"]);
    }
    let out = cmd
        .arg("-i")
        .arg(fs::canonicalize(path)?)
        .args([
            "-map",
            "0:V:0",
            "-an",
            "-vf",
            &filter,
            "-frames:v",
            "1",
            "-threads",
            "1",
            "-c:v",
            "mjpeg",
            "-q:v",
            "5",
            "-f",
            "image2pipe",
            "pipe:1",
        ])
        .output()?;
    io::stdout().write_all(&out.stdout)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rational_frame_rate() {
        assert!(rate("0/0").is_none());
        assert!(rate("1/0").is_none());
        assert!((rate("60000/1001").unwrap() - 59.94).abs() < 0.001);
    }
}

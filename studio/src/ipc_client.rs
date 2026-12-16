use serde::Deserialize;
use std::env;
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::{UnixDatagram, UnixStream};
use std::path::PathBuf;
use std::sync::mpsc::{self, Receiver, Sender};
use std::thread;
use std::time::Duration;

#[derive(Clone, Debug, Default, Deserialize)]
pub struct HelloMsg {
    #[serde(default)]
    pub version: String,
    #[serde(default)]
    pub mode: String,
    #[serde(default)]
    pub audio: String,
    #[serde(default)]
    pub bright: String,
    #[serde(default)]
    pub bright_ext: String,
    #[serde(default)]
    pub kbd_bright: String,
    #[serde(default)]
    pub osd: String,
    #[serde(default)]
    pub touchpads: i32,
    #[serde(default)]
    pub uinput: i32,
    #[serde(default)]
    pub peers: i32,
}

#[derive(Clone, Debug, Default, Deserialize)]
#[allow(dead_code)]
pub struct FocusInfo {
    #[serde(default)]
    pub app: String,
    #[serde(default)]
    pub pid: i32,
}

#[derive(Clone, Debug, Default, Deserialize)]
pub struct StreamEntry {
    #[serde(default)]
    pub id: u32,
    #[serde(default)]
    pub pid: i32,
    #[serde(default)]
    pub pct: i32,
    #[serde(default)]
    pub app: String,
}

#[derive(Clone, Debug, Default, Deserialize)]
pub struct MonitorEntry {
    #[serde(default)]
    pub id: String,
    #[serde(default)]
    pub label: String,
    #[serde(default)]
    pub pct: i32,
    #[serde(default)]
    pub ext: bool,
}

#[derive(Clone, Debug, Default, Deserialize)]
pub struct TouchpadInfo {
    #[serde(default)]
    pub path: String,
    #[serde(default)]
    pub name: String,
    #[serde(default)]
    pub w_mm: f32,
    #[serde(default)]
    pub h_mm: f32,
    #[serde(default)]
    pub bt: i32,
}

#[derive(Clone, Debug, Default, Deserialize)]
#[allow(dead_code)]
pub struct TargetsMsg {
    #[serde(default)]
    pub focus: FocusInfo,
    #[serde(default)]
    pub audio_backend: String,
    #[serde(default)]
    pub streams: Vec<StreamEntry>,
    #[serde(default)]
    pub monitors: Vec<MonitorEntry>,
    #[serde(default)]
    pub kbd_backlight: String,
    #[serde(default)]
    pub mpris: String,
    #[serde(default)]
    pub touchpads: Vec<TouchpadInfo>,
}

#[derive(Clone, Debug, Default, Deserialize)]
#[allow(dead_code)]
pub struct TelemetryFrame {
    #[serde(default)]
    pub dev: i32,
    #[serde(default)]
    pub fingers: i32,
    #[serde(default)]
    pub slots: i32,
    #[serde(default)]
    pub cx: f32,
    #[serde(default)]
    pub cy: f32,
    #[serde(default)]
    pub w: f32,
    #[serde(default)]
    pub h: f32,
    #[serde(default)]
    pub vel: f32,
    #[serde(default)]
    pub pct: i32,
    #[serde(default)]
    pub target: String,
    #[serde(default)]
    pub rule: String,
    #[serde(default)]
    pub active: i32,
    #[serde(default)]
    pub pts: Vec<[f32; 2]>,
}

#[derive(Clone, Debug)]
pub enum DaemonEvent {
    Connected(bool),
    Hello(HelloMsg),
    Targets(TargetsMsg),
    Frame(TelemetryFrame),
    Reloaded,
}

#[derive(Clone, Debug)]
pub enum StudioCmd {
    SetDryRun(bool),
    ProbeTargets,
    Reload,
}

pub fn stream_socket_path() -> PathBuf {
    if let Ok(rt) = env::var("XDG_RUNTIME_DIR") {
        if !rt.is_empty() {
            return PathBuf::from(rt).join("precislide-ctl.sock");
        }
    }
    PathBuf::from("/tmp/precislide-1000-ctl.sock")
}

pub fn dgram_socket_path() -> PathBuf {
    if let Ok(rt) = env::var("XDG_RUNTIME_DIR") {
        if !rt.is_empty() {
            return PathBuf::from(rt).join("precislide.sock");
        }
    }
    PathBuf::from("/tmp/precislide-1000.sock")
}

pub fn send_dgram(msg: &str) {
    if let Ok(sock) = UnixDatagram::unbound() {
        let _ = sock.send_to(msg.as_bytes(), dgram_socket_path());
    }
}

pub fn spawn_ipc_worker() -> (Sender<StudioCmd>, Receiver<DaemonEvent>) {
    let (cmd_tx, cmd_rx) = mpsc::channel::<StudioCmd>();
    let (ev_tx, ev_rx) = mpsc::channel::<DaemonEvent>();

    thread::spawn(move || {
        let mut dry_run = false;
        loop {
            let path = stream_socket_path();
            match UnixStream::connect(&path) {
                Ok(mut stream) => {
                    let _ = ev_tx.send(DaemonEvent::Connected(true));
                    let _ = stream.set_read_timeout(Some(Duration::from_millis(60)));
                    let _ = writeln!(stream, "{{\"op\":\"hello\"}}");
                    let _ = writeln!(stream, "{{\"op\":\"probe_targets\"}}");
                    let _ = writeln!(
                        stream,
                        "{{\"op\":\"subscribe\",\"telemetry\":true,\"dry_run\":{}}}",
                        if dry_run { "true" } else { "false" }
                    );

                    let Ok(reader_stream) = stream.try_clone() else {
                        let _ = ev_tx.send(DaemonEvent::Connected(false));
                        thread::sleep(Duration::from_millis(800));
                        continue;
                    };
                    let mut reader = BufReader::new(reader_stream);
                    let mut line = String::new();

                    loop {
                        while let Ok(cmd) = cmd_rx.try_recv() {
                            match cmd {
                                StudioCmd::SetDryRun(d) => {
                                    dry_run = d;
                                    let _ = writeln!(
                                        stream,
                                        "{{\"op\":\"subscribe\",\"telemetry\":true,\"dry_run\":{}}}",
                                        if dry_run { "true" } else { "false" }
                                    );
                                }
                                StudioCmd::ProbeTargets => {
                                    let _ = writeln!(stream, "{{\"op\":\"probe_targets\"}}");
                                }
                                StudioCmd::Reload => {
                                    let _ = writeln!(stream, "{{\"op\":\"reload\"}}");
                                }
                            }
                        }

                        line.clear();
                        match reader.read_line(&mut line) {
                            Ok(0) => break, // EOF
                            Ok(_) => {
                                let trimmed = line.trim();
                                if trimmed.contains("\"op\":\"frame\"") {
                                    if let Ok(fr) = serde_json::from_str::<TelemetryFrame>(trimmed) {
                                        let _ = ev_tx.send(DaemonEvent::Frame(fr));
                                    }
                                } else if trimmed.contains("\"op\":\"hello\"") {
                                    if let Ok(h) = serde_json::from_str::<HelloMsg>(trimmed) {
                                        let _ = ev_tx.send(DaemonEvent::Hello(h));
                                    }
                                } else if trimmed.contains("\"op\":\"targets\"") {
                                    if let Ok(t) = serde_json::from_str::<TargetsMsg>(trimmed) {
                                        let _ = ev_tx.send(DaemonEvent::Targets(t));
                                    }
                                } else if trimmed.contains("\"op\":\"reloading\"") {
                                    let _ = ev_tx.send(DaemonEvent::Reloaded);
                                }
                            }
                            Err(e) if e.kind() == std::io::ErrorKind::WouldBlock
                                || e.kind() == std::io::ErrorKind::TimedOut =>
                            {
                                continue;
                            }
                            Err(_) => break,
                        }
                    }
                    let _ = ev_tx.send(DaemonEvent::Connected(false));
                }
                Err(_) => {
                    let _ = ev_tx.send(DaemonEvent::Connected(false));
                    while let Ok(cmd) = cmd_rx.try_recv() {
                        if let StudioCmd::SetDryRun(d) = cmd {
                            dry_run = d;
                        }
                    }
                    thread::sleep(Duration::from_millis(800));
                }
            }
        }
    });

    (cmd_tx, ev_rx)
}

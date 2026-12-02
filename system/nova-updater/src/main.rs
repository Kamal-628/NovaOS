use std::env;
use std::io::{self, BufRead, Read, Write};

use nova_updater::{assessment_to_json, collect_updater_assessment, dnf5, rpm_sig_to_json};

fn read_bounded_command<R: BufRead>(reader: &mut R) -> Option<String> {
    let mut buf = Vec::with_capacity(128);
    let n = reader.take(512).read_until(b'\n', &mut buf).ok()?;
    if n == 0 {
        return None;
    }
    if !buf.ends_with(b"\n") {
        let mut sink = [0u8; 64];
        while let Ok(read) = reader.read(&mut sink) {
            if read == 0 || sink[..read].contains(&b'\n') {
                break;
            }
        }
    }
    Some(String::from_utf8_lossy(&buf).trim().to_string())
}

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() >= 2 && args[1] == "--interactive" {
        let stdin = io::stdin();
        let mut locked = stdin.lock();
        let mut stdout = io::stdout();
        while let Some(trimmed) = read_bounded_command(&mut locked) {
            if trimmed == "QUIT" {
                break;
            }
            if trimmed == "ASSESS" {
                let snap = collect_updater_assessment();
                let _ = writeln!(stdout, "{}", assessment_to_json(&snap));
                let _ = stdout.flush();
            } else if let Some(path) = trimmed.strip_prefix("VERIFY_RPM ") {
                let res = dnf5::verify_rpm_file(path.trim());
                let _ = writeln!(stdout, "{}", rpm_sig_to_json(&res));
                let _ = stdout.flush();
            }
        }
        return;
    }

    let snap = collect_updater_assessment();
    println!("{}", assessment_to_json(&snap));
}

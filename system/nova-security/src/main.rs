use std::env;
use std::io::{self, BufRead, Read, Write};

use nova_security::{assessment_to_json, collect_assessment};

fn read_bounded_command<R: BufRead>(reader: &mut R) -> Option<String> {
    let mut buf = Vec::with_capacity(64);
    let n = reader.take(256).read_until(b'\n', &mut buf).ok()?;
    if n == 0 {
        return None;
    }
    // Discard remainder if caller exceeded the 256-byte line bound without '\n'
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
                let snap = collect_assessment();
                let _ = writeln!(stdout, "{}", assessment_to_json(&snap));
                let _ = stdout.flush();
            }
        }
        return;
    }

    let snap = collect_assessment();
    println!("{}", assessment_to_json(&snap));
}

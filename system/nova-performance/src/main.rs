use std::env;
use std::io::{self, BufRead, Write};
use std::process;
use std::thread;
use std::time::{Duration, Instant};

use nova_performance::{collect_snapshot, profiles, snapshot_to_json};

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() >= 2 && args[1] == "--set-profile" {
        let target = args.get(2).map(String::as_str).unwrap_or("");
        match profiles::apply_profile(target) {
            Ok(msg) => {
                println!("{msg}");
                process::exit(0);
            }
            Err(err) => {
                eprintln!("{err}");
                process::exit(2);
            }
        }
    }

    if args.len() >= 2 && args[1] == "--interactive" {
        let stdin = io::stdin();
        let mut stdout = io::stdout();
        let mut last_t = Instant::now();
        let (_, mut prev_cpu, mut prev_disk, mut prev_energy) =
            collect_snapshot(None, None, None, 0.0);

        for line in stdin.lock().lines() {
            let Ok(cmd) = line else { break };
            let trimmed = cmd.trim();
            if trimmed == "QUIT" {
                break;
            }
            if trimmed == "SNAPSHOT" {
                let elapsed = last_t.elapsed().as_secs_f64().max(0.05);
                let now = Instant::now();
                let (snap, next_cpu, next_disk, next_energy) =
                    collect_snapshot(Some(&prev_cpu), Some(&prev_disk), prev_energy, elapsed);
                prev_cpu = next_cpu;
                prev_disk = next_disk;
                prev_energy = next_energy;
                last_t = now;
                let _ = writeln!(stdout, "{}", snapshot_to_json(&snap));
                let _ = stdout.flush();
            }
        }
        return;
    }

    // Two-pass 150ms sample ensures single-shot --snapshot reports real CPU/disk delta %.
    let t0 = Instant::now();
    let (_, prev_cpu, prev_disk, prev_energy) = collect_snapshot(None, None, None, 0.0);
    thread::sleep(Duration::from_millis(150));
    let elapsed = t0.elapsed().as_secs_f64();
    let (snap, _, _, _) = collect_snapshot(Some(&prev_cpu), Some(&prev_disk), prev_energy, elapsed);
    println!("{}", snapshot_to_json(&snap));
}

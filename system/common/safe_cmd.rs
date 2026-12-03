//! Hardened external command resolution and execution helpers.
//!
//! Resolves binaries exclusively from fixed trusted system directories instead of
//! trusting an arbitrary inherited `PATH`, sanitizes child `PATH`, and rejects
//! shell-injection characters, option-like paths, and world-writable executables.

use std::fs;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::Command;

pub const TRUSTED_BIN_DIRS: &[&str] = &["/usr/bin", "/usr/sbin", "/bin", "/sbin"];
pub const SAFE_PATH_ENV: &str = "/usr/sbin:/usr/bin:/sbin:/bin";

pub fn is_valid_program_name(program: &str) -> bool {
    !program.is_empty()
        && program != "."
        && program != ".."
        && !program.starts_with('-')
        && !program.contains('/')
        && !program.contains('\\')
        && !program.contains('\0')
        && !program
            .chars()
            .any(|c| c.is_whitespace() || "|&;$><`!(){}*?~'\"".contains(c))
}

pub fn is_safe_path_argument(arg: &str) -> bool {
    if arg.is_empty() || arg.contains('\0') || arg.contains('\n') || arg.contains('\r') {
        return false;
    }
    !arg.split('/').any(|seg| seg == "..")
}

pub fn is_safe_non_option_argument(arg: &str) -> bool {
    is_safe_path_argument(arg) && !arg.starts_with('-')
}

pub fn resolve_trusted_in_dirs(program: &str, dirs: &[&str]) -> Option<PathBuf> {
    if !is_valid_program_name(program) {
        return None;
    }
    for dir in dirs {
        if dir.is_empty() || !dir.starts_with('/') {
            continue;
        }
        let candidate = Path::new(dir).join(program);
        let Ok(meta) = fs::metadata(&candidate) else {
            continue;
        };
        let mode = meta.permissions().mode();
        if meta.is_file() && (mode & 0o111) != 0 && (mode & 0o002) == 0 {
            return Some(candidate);
        }
    }
    None
}

pub fn resolve_trusted_binary(program: &str) -> Option<PathBuf> {
    resolve_trusted_in_dirs(program, TRUSTED_BIN_DIRS)
}

pub fn trusted_command_in_dirs(program: &str, dirs: &[&str]) -> Result<Command, String> {
    let bin_path = resolve_trusted_in_dirs(program, dirs).ok_or_else(|| {
        format!("Executable '{program}' unavailable or unsafe in trusted system directories")
    })?;
    let mut cmd = Command::new(&bin_path);
    cmd.env("PATH", SAFE_PATH_ENV);
    Ok(cmd)
}

pub fn trusted_command(program: &str) -> Result<Command, String> {
    trusted_command_in_dirs(program, TRUSTED_BIN_DIRS)
}

#[cfg(test)]
mod safe_cmd_tests {
    use super::*;
    use std::time::{SystemTime, UNIX_EPOCH};

    #[test]
    fn validates_program_names_and_arguments() {
        assert!(is_valid_program_name("dnf5"));
        assert!(is_valid_program_name("tuned-adm"));
        assert!(!is_valid_program_name(""));
        assert!(!is_valid_program_name("/usr/bin/dnf5"));
        assert!(!is_valid_program_name("../evil"));
        assert!(!is_valid_program_name("foo;rm"));
        assert!(!is_valid_program_name("-v"));

        assert!(is_safe_path_argument("/tmp/test.rpm"));
        assert!(is_safe_path_argument(
            "/tmp/O'Brien (v1) [x86_64] & café.rpm"
        ));
        assert!(is_safe_path_argument("-leading-dash.rpm"));
        assert!(!is_safe_non_option_argument("-rf"));
        assert!(!is_safe_path_argument("/tmp/../etc/passwd"));
        assert!(!is_safe_path_argument("/tmp/bad\nline"));
    }

    #[test]
    fn resolves_only_trusted_non_world_writable_executables() {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or(0);
        let root =
            std::env::temp_dir().join(format!("nova-safecmd-{}-{}", std::process::id(), nanos));
        let _ = fs::remove_dir_all(&root);
        fs::create_dir_all(&root).unwrap();

        let good_bin = root.join("good-tool");
        fs::write(&good_bin, b"#!/bin/sh\nexit 0\n").unwrap();
        fs::set_permissions(&good_bin, fs::Permissions::from_mode(0o755)).unwrap();

        let world_writable = root.join("bad-tool");
        fs::write(&world_writable, b"#!/bin/sh\nexit 0\n").unwrap();
        fs::set_permissions(&world_writable, fs::Permissions::from_mode(0o777)).unwrap();

        let non_exec = root.join("data-file");
        fs::write(&non_exec, b"hello").unwrap();
        fs::set_permissions(&non_exec, fs::Permissions::from_mode(0o644)).unwrap();

        let root_str = root.to_string_lossy().to_string();
        let dirs = [root_str.as_str()];

        assert_eq!(resolve_trusted_in_dirs("good-tool", &dirs), Some(good_bin));
        assert!(trusted_command_in_dirs("good-tool", &dirs).is_ok());
        assert_eq!(resolve_trusted_in_dirs("bad-tool", &dirs), None);
        assert_eq!(resolve_trusted_in_dirs("data-file", &dirs), None);
        assert!(trusted_command_in_dirs("../evil", &dirs).is_err());

        let _ = fs::remove_dir_all(&root);
    }
}

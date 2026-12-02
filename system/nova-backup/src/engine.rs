//! Core incremental & full backup engine with content-addressed storage, streaming
//! SHA-256 + AES-256-GCM AEAD encryption, symlink containment, and crash/interrupted recovery.

use std::collections::{BTreeMap, HashMap};
use std::ffi::c_int;
use std::fs::{self, File, OpenOptions};
use std::io::{self, Write};
use std::os::unix::fs::{OpenOptionsExt, PermissionsExt};
use std::os::unix::io::AsRawFd;
use std::path::{Component, Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use crate::crypto::{
    decrypt_and_verify_handle, decrypt_bytes_authenticated, derive_key_pbkdf2,
    encrypt_bytes_authenticated, encrypt_file_handle_into_dir, hex_decode, hex_encode,
    random_bytes, sha256_bytes, sha256_file_handle, ZeroizingKey, LINUX_O_NOFOLLOW, PBKDF2_ITERS,
    SALT_LEN,
};
use crate::destinations::probe_destination_connectivity;
use crate::fd_safe::{open_beneath_path_nofollow, DirFd, LinkOutcome};
use crate::json_min::{escape_json, parse_json, push_json_str_array, JsonValue};

const LOCK_SH: c_int = 1;
const LOCK_EX: c_int = 2;
const LOCK_UN: c_int = 8;

extern "C" {
    fn flock(fd: c_int, operation: c_int) -> c_int;
}

/// Lock ordering & concurrency policy:
/// - Single lock file `<dest_dir>/nova-backups/.nova-backup.lock` per repository (no lock nesting).
/// - Mutating operations (`run_backup`, `discard_interrupted_staging`, `prune_old_backups`) hold `LOCK_EX`.
/// - Read/verify/restore operations (`list_backups`, `load_manifest`, `verify_backup`, `preview_restore`,
///   `execute_restore`) hold `LOCK_SH` for their entire duration via `*_unlocked` inner helpers so a lock
///   is never re-acquired or upgraded within the same call stack.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RepoLockMode {
    Shared,
    Exclusive,
}

pub struct RepoLockGuard {
    file: File,
}

impl RepoLockGuard {
    pub fn acquire(dest_dir: &Path) -> Result<Self, String> {
        let root = store_root(dest_dir);
        fs::create_dir_all(&root).map_err(|e| format!("create repo root failed: {e}"))?;
        let _root_dir = DirFd::open_root(&root)?;
        let lock_path = root.join(".nova-backup.lock");
        let file = OpenOptions::new()
            .create(true)
            .read(true)
            .write(true)
            .truncate(false)
            .custom_flags(LINUX_O_NOFOLLOW)
            .open(&lock_path)
            .map_err(|e| format!("open repo lock {} failed: {e}", lock_path.display()))?;
        Self::flock_file(file, LOCK_EX)
    }

    pub fn acquire_shared_if_exists(dest_dir: &Path) -> Result<Option<Self>, String> {
        let root = store_root(dest_dir);
        if !root.exists() {
            return Ok(None);
        }
        let _root_dir = DirFd::open_root(&root)?;
        let lock_path = root.join(".nova-backup.lock");
        let file = match OpenOptions::new()
            .read(true)
            .custom_flags(LINUX_O_NOFOLLOW)
            .open(&lock_path)
        {
            Ok(f) => f,
            Err(e) if e.kind() == io::ErrorKind::NotFound => {
                match OpenOptions::new()
                    .create(true)
                    .read(true)
                    .write(true)
                    .truncate(false)
                    .custom_flags(LINUX_O_NOFOLLOW)
                    .open(&lock_path)
                {
                    Ok(f) => f,
                    Err(ce)
                        if matches!(
                            ce.kind(),
                            io::ErrorKind::PermissionDenied | io::ErrorKind::ReadOnlyFilesystem
                        ) =>
                    {
                        return Ok(None);
                    }
                    Err(ce) => {
                        return Err(format!(
                            "create shared repo lock {} failed: {ce}",
                            lock_path.display()
                        ));
                    }
                }
            }
            Err(e) => return Err(format!("open shared repo lock failed: {e}")),
        };
        Ok(Some(Self::flock_file(file, LOCK_SH)?))
    }

    fn flock_file(file: File, op: c_int) -> Result<Self, String> {
        loop {
            let rc = unsafe { flock(file.as_raw_fd(), op) };
            if rc == 0 {
                break;
            }
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::Interrupted {
                continue;
            }
            return Err(format!("acquire repository flock failed: {err}"));
        }
        Ok(Self { file })
    }
}

impl Drop for RepoLockGuard {
    fn drop(&mut self) {
        unsafe {
            let _ = flock(self.file.as_raw_fd(), LOCK_UN);
        }
    }
}

pub const STORE_DIR_NAME: &str = "nova-backups";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BackupMode {
    Full,
    Incremental,
}

impl BackupMode {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Full => "Full",
            Self::Incremental => "Incremental",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum EntryKind {
    File,
    Directory,
    Symlink,
}

impl EntryKind {
    pub fn as_str(&self) -> &'static str {
        match self {
            Self::File => "file",
            Self::Directory => "dir",
            Self::Symlink => "symlink",
        }
    }

    pub fn from_str_val(s: &str) -> Option<Self> {
        match s {
            "file" => Some(Self::File),
            "dir" => Some(Self::Directory),
            "symlink" => Some(Self::Symlink),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ManifestEntry {
    pub rel_path: String,
    pub original_path: String,
    pub kind: EntryKind,
    pub size: u64,
    pub mode: u32,
    pub mtime_secs: u64,
    pub sha256: String,
    pub blob_rel: String,
    pub link_target: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BackupMeta {
    pub id: String,
    pub timestamp: u64,
    pub mode: String,
    pub status: String,
    pub integrity_state: String,
    pub encrypted: bool,
    pub salt_hex: String,
    pub file_count: u64,
    pub total_bytes: u64,
    pub stored_new_bytes: u64,
    pub reused_bytes: u64,
    pub parent_id: String,
    pub source_roots: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BackupManifest {
    pub meta: BackupMeta,
    pub entries: Vec<ManifestEntry>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BackupRunResult {
    pub meta: BackupMeta,
    pub reused_files: u64,
    pub copied_files: u64,
    pub skipped_symlinks: u64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct VerifyResult {
    pub backup_id: String,
    pub valid: bool,
    pub state: String,
    pub checked_files: u64,
    pub failed_files: Vec<String>,
    pub detail: String,
}

pub fn store_root(dest_dir: &Path) -> PathBuf {
    dest_dir.join(STORE_DIR_NAME)
}

pub fn snapshots_dir(dest_dir: &Path) -> PathBuf {
    store_root(dest_dir).join("snapshots")
}

pub fn blobs_dir(dest_dir: &Path) -> PathBuf {
    store_root(dest_dir).join("blobs")
}

pub fn is_valid_backup_id(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 64
        && !id.starts_with('.')
        && id
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, '-' | '_'))
}

pub fn is_safe_manifest_rel_path(rel: &str) -> bool {
    if rel.is_empty() || rel.contains('\0') || rel.starts_with('/') {
        return false;
    }
    let p = Path::new(rel);
    p.components().all(|c| matches!(c, Component::Normal(_)))
}

fn sanitize_root_tag(root: &Path) -> String {
    let base = root
        .file_name()
        .map(|s| s.to_string_lossy().to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "root".to_string());
    let clean: String = base
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.') {
                c
            } else {
                '_'
            }
        })
        .collect();
    clean
}

use std::sync::atomic::{AtomicU64, Ordering};

static BACKUP_ID_SEQ: AtomicU64 = AtomicU64::new(0);

fn current_epoch_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn current_epoch_millis() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

fn generate_backup_id() -> String {
    let mut rand = [0u8; 4];
    let _ = random_bytes(&mut rand);
    let seq = BACKUP_ID_SEQ.fetch_add(1, Ordering::Relaxed) % 10_000;
    format!(
        "bk-{:013}-{:04}-{}",
        current_epoch_millis(),
        seq,
        hex_encode(&rand)
    )
}

fn write_and_sync_file(path: &Path, data: &[u8]) -> Result<(), String> {
    let mut file = OpenOptions::new()
        .write(true)
        .create(true)
        .truncate(true)
        .custom_flags(LINUX_O_NOFOLLOW)
        .open(path)
        .map_err(|e| format!("open {} failed: {e}", path.display()))?;
    file.write_all(data)
        .map_err(|e| format!("write {} failed: {e}", path.display()))?;
    file.sync_all()
        .map_err(|e| format!("sync {} failed: {e}", path.display()))
}

pub fn split_blob_rel(blob_rel: &str) -> Result<(&str, &str), String> {
    let mut parts = blob_rel.split('/');
    let prefix = parts.next().unwrap_or("");
    let fname = parts.next().unwrap_or("");
    if parts.next().is_some()
        || prefix.is_empty()
        || fname.is_empty()
        || prefix == "."
        || prefix == ".."
        || fname == "."
        || fname == ".."
    {
        return Err(format!("Unsafe blob relative path '{blob_rel}'"));
    }
    Ok((prefix, fname))
}

pub fn open_blob_read_checked(blobs_root: &DirFd, blob_rel: &str) -> Result<File, String> {
    let (prefix, fname) = split_blob_rel(blob_rel)?;
    open_beneath_path_nofollow(blobs_root, &[prefix, fname])
}

fn copy_plain_verified_into_dir(
    reader: &mut File,
    label: &Path,
    blob_dir_fd: &DirFd,
    blob_filename: &str,
    expected_hash: &str,
) -> Result<(String, u64), String> {
    let mut rnd = [0u8; 4];
    random_bytes(&mut rnd)?;
    let tmp_name = format!(".tmp-{}-{}", std::process::id(), hex_encode(&rnd));
    let mut writer = blob_dir_fd.open_file_create_excl(&tmp_name, 0o600)?;
    let copy_res = io::copy(reader, &mut writer)
        .map_err(|e| format!("copy {} failed: {e}", label.display()))
        .and_then(|_| {
            writer
                .sync_all()
                .map_err(|e| format!("sync temp blob failed: {e}"))
        });
    drop(writer);
    if let Err(e) = copy_res {
        let _ = blob_dir_fd.unlink_file(&tmp_name);
        return Err(e);
    }

    let mut verify_tmp = match blob_dir_fd.open_file_read_nofollow(&tmp_name) {
        Ok(f) => f,
        Err(e) => {
            let _ = blob_dir_fd.unlink_file(&tmp_name);
            return Err(e);
        }
    };
    let (hash, bytes) = match sha256_file_handle(&mut verify_tmp, label) {
        Ok(v) => v,
        Err(e) => {
            drop(verify_tmp);
            let _ = blob_dir_fd.unlink_file(&tmp_name);
            return Err(e);
        }
    };
    drop(verify_tmp);
    if hash != expected_hash {
        let _ = blob_dir_fd.unlink_file(&tmp_name);
        return Err("Source file changed during backup copy (SHA-256 mismatch)".to_string());
    }

    match blob_dir_fd.link_file_here(&tmp_name, blob_filename) {
        Ok(LinkOutcome::Created) => {
            let _ = blob_dir_fd.unlink_file(&tmp_name);
            blob_dir_fd.sync_dir()?;
            Ok((hash, bytes))
        }
        Ok(LinkOutcome::AlreadyExists) => {
            let _ = blob_dir_fd.unlink_file(&tmp_name);
            let mut existing = blob_dir_fd.open_file_read_nofollow(blob_filename)?;
            let (existing_hash, existing_len) = sha256_file_handle(&mut existing, label)?;
            if existing_hash != expected_hash || existing_len != bytes {
                return Err(
                    "Repository blob collision or existing corrupted blob detected; refusing overwrite"
                        .to_string(),
                );
            }
            Ok((existing_hash, existing_len))
        }
        Err(e) => {
            let _ = blob_dir_fd.unlink_file(&tmp_name);
            Err(e)
        }
    }
}

fn manifest_to_json_str(m: &BackupManifest) -> String {
    let mut s = String::with_capacity(4096);
    s.push('{');
    s.push_str("\"meta\":");
    s.push_str(&meta_to_json_str(&m.meta));
    s.push_str(",\"entries\":[");
    for (idx, e) in m.entries.iter().enumerate() {
        if idx > 0 {
            s.push(',');
        }
        use std::fmt::Write as _;
        let _ = write!(
            s,
            "{{\"relPath\":\"{}\",\"originalPath\":\"{}\",\"kind\":\"{}\",\"size\":{},\"mode\":{},\"mtimeSecs\":{},\"sha256\":\"{}\",\"blobRel\":\"{}\",\"linkTarget\":\"{}\"}}",
            escape_json(&e.rel_path),
            escape_json(&e.original_path),
            escape_json(e.kind.as_str()),
            e.size,
            e.mode,
            e.mtime_secs,
            escape_json(&e.sha256),
            escape_json(&e.blob_rel),
            escape_json(&e.link_target),
        );
    }
    s.push_str("]}");
    s
}

pub fn meta_to_json_str(meta: &BackupMeta) -> String {
    use std::fmt::Write as _;
    let mut s = String::with_capacity(512);
    let _ = write!(
        s,
        "{{\"id\":\"{}\",\"timestamp\":{},\"mode\":\"{}\",\"status\":\"{}\",\"integrityState\":\"{}\",\"encrypted\":{},\"saltHex\":\"{}\",\"fileCount\":{},\"totalBytes\":{},\"storedNewBytes\":{},\"reusedBytes\":{},\"parentId\":\"{}\",\"sourceRoots\":",
        escape_json(&meta.id),
        meta.timestamp,
        escape_json(&meta.mode),
        escape_json(&meta.status),
        escape_json(&meta.integrity_state),
        meta.encrypted,
        escape_json(&meta.salt_hex),
        meta.file_count,
        meta.total_bytes,
        meta.stored_new_bytes,
        meta.reused_bytes,
        escape_json(&meta.parent_id),
    );
    push_json_str_array(&mut s, &meta.source_roots);
    s.push('}');
    s
}

pub fn parse_meta_json(raw: &str) -> Result<BackupMeta, String> {
    let val = parse_json(raw.trim()).ok_or_else(|| "Corrupt backup.meta.json JSON".to_string())?;
    let id = val
        .get("id")
        .and_then(JsonValue::as_str)
        .filter(|s| is_valid_backup_id(s))
        .ok_or_else(|| "Invalid backup ID in metadata".to_string())?
        .to_string();
    let timestamp = val
        .get("timestamp")
        .and_then(JsonValue::as_u64)
        .unwrap_or(0);
    let mode = val
        .get("mode")
        .and_then(JsonValue::as_str)
        .unwrap_or("Full")
        .to_string();
    let status = val
        .get("status")
        .and_then(JsonValue::as_str)
        .unwrap_or("Unknown")
        .to_string();
    let integrity_state = val
        .get("integrity_state")
        .or_else(|| val.get("integrityState"))
        .and_then(JsonValue::as_str)
        .unwrap_or("Unverified")
        .to_string();
    let encrypted = val
        .get("encrypted")
        .and_then(JsonValue::as_bool)
        .unwrap_or(false);
    let salt_hex = val
        .get("saltHex")
        .and_then(JsonValue::as_str)
        .unwrap_or("")
        .to_string();
    let file_count = val
        .get("fileCount")
        .and_then(JsonValue::as_u64)
        .unwrap_or(0);
    let total_bytes = val
        .get("totalBytes")
        .and_then(JsonValue::as_u64)
        .unwrap_or(0);
    let stored_new_bytes = val
        .get("storedNewBytes")
        .and_then(JsonValue::as_u64)
        .unwrap_or(0);
    let reused_bytes = val
        .get("reusedBytes")
        .and_then(JsonValue::as_u64)
        .unwrap_or(0);
    let parent_id = val
        .get("parentId")
        .and_then(JsonValue::as_str)
        .unwrap_or("")
        .to_string();
    let source_roots = val
        .get("sourceRoots")
        .and_then(JsonValue::as_array)
        .map(|arr| {
            arr.iter()
                .filter_map(JsonValue::as_str)
                .map(str::to_string)
                .collect()
        })
        .unwrap_or_default();

    Ok(BackupMeta {
        id,
        timestamp,
        mode,
        status,
        integrity_state,
        encrypted,
        salt_hex,
        file_count,
        total_bytes,
        stored_new_bytes,
        reused_bytes,
        parent_id,
        source_roots,
    })
}

pub fn parse_manifest_json(raw: &str) -> Result<BackupManifest, String> {
    let root = parse_json(raw.trim()).ok_or_else(|| "Corrupt backup manifest JSON".to_string())?;
    let meta_val = root
        .get("meta")
        .ok_or_else(|| "Manifest missing meta object".to_string())?;
    let meta = parse_meta_json_val(meta_val)?;
    let arr = root
        .get("entries")
        .and_then(JsonValue::as_array)
        .ok_or_else(|| "Manifest missing entries array".to_string())?;

    let mut entries = Vec::with_capacity(arr.len());
    for item in arr {
        let rel_path = item
            .get("relPath")
            .and_then(JsonValue::as_str)
            .ok_or_else(|| "Manifest entry missing relPath".to_string())?
            .to_string();
        if !is_safe_manifest_rel_path(&rel_path) {
            return Err(format!(
                "Security violation: unsafe relative path '{rel_path}' in backup manifest"
            ));
        }
        let original_path = item
            .get("originalPath")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string();
        let kind_str = item
            .get("kind")
            .and_then(JsonValue::as_str)
            .ok_or_else(|| "Manifest entry missing kind".to_string())?;
        let kind = EntryKind::from_str_val(kind_str)
            .ok_or_else(|| format!("Invalid manifest entry kind '{kind_str}'"))?;
        let size = item.get("size").and_then(JsonValue::as_u64).unwrap_or(0);
        let mode = item
            .get("mode")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0o644) as u32;
        let mtime_secs = item
            .get("mtimeSecs")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0);
        let sha256 = item
            .get("sha256")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string();
        let blob_rel = item
            .get("blobRel")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string();
        if !blob_rel.is_empty() && !is_safe_manifest_rel_path(&blob_rel) {
            return Err(format!(
                "Security violation: unsafe blob path '{blob_rel}' in manifest"
            ));
        }
        let link_target = item
            .get("linkTarget")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string();

        entries.push(ManifestEntry {
            rel_path,
            original_path,
            kind,
            size,
            mode,
            mtime_secs,
            sha256,
            blob_rel,
            link_target,
        });
    }
    Ok(BackupManifest { meta, entries })
}

fn parse_meta_json_val(val: &JsonValue) -> Result<BackupMeta, String> {
    let raw_id = val
        .get("id")
        .and_then(JsonValue::as_str)
        .filter(|s| is_valid_backup_id(s))
        .ok_or_else(|| "Invalid backup ID in manifest".to_string())?;
    Ok(BackupMeta {
        id: raw_id.to_string(),
        timestamp: val
            .get("timestamp")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0),
        mode: val
            .get("mode")
            .and_then(JsonValue::as_str)
            .unwrap_or("Full")
            .to_string(),
        status: val
            .get("status")
            .and_then(JsonValue::as_str)
            .unwrap_or("Completed")
            .to_string(),
        integrity_state: val
            .get("integrityState")
            .and_then(JsonValue::as_str)
            .unwrap_or("Verified")
            .to_string(),
        encrypted: val
            .get("encrypted")
            .and_then(JsonValue::as_bool)
            .unwrap_or(false),
        salt_hex: val
            .get("saltHex")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string(),
        file_count: val
            .get("fileCount")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0),
        total_bytes: val
            .get("totalBytes")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0),
        stored_new_bytes: val
            .get("storedNewBytes")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0),
        reused_bytes: val
            .get("reusedBytes")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0),
        parent_id: val
            .get("parentId")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string(),
        source_roots: val
            .get("sourceRoots")
            .and_then(JsonValue::as_array)
            .map(|a| {
                a.iter()
                    .filter_map(JsonValue::as_str)
                    .map(str::to_string)
                    .collect()
            })
            .unwrap_or_default(),
    })
}

pub fn load_manifest(
    dest_dir: &Path,
    backup_id: &str,
    passphrase: Option<&str>,
) -> Result<BackupManifest, String> {
    let _shared_lock = RepoLockGuard::acquire_shared_if_exists(dest_dir)?;
    load_manifest_unlocked(dest_dir, backup_id, passphrase)
}

pub fn load_manifest_unlocked(
    dest_dir: &Path,
    backup_id: &str,
    passphrase: Option<&str>,
) -> Result<BackupManifest, String> {
    if !is_valid_backup_id(backup_id) {
        return Err(format!("Invalid backup ID '{backup_id}'"));
    }
    let snap_dir = snapshots_dir(dest_dir).join(backup_id);
    if !snap_dir.is_dir() {
        return Err(format!("Backup snapshot '{backup_id}' does not exist"));
    }

    let meta_path = snap_dir.join("backup.meta.json");
    let meta_raw = fs::read_to_string(&meta_path)
        .map_err(|_| format!("Missing backup.meta.json in snapshot '{backup_id}'"))?;
    let meta = parse_meta_json(&meta_raw)?;
    let has_enc = snap_dir.join("manifest.enc").is_file();
    let has_plain = snap_dir.join("manifest.json").is_file();

    if meta.encrypted {
        if has_plain {
            return Err("Manifest confusion/downgrade detected alongside manifest.enc".to_string());
        }
        let pass = passphrase
            .filter(|p| !p.is_empty())
            .ok_or_else(|| "Passphrase required to unlock encrypted backup manifest".to_string())?;
        let salt_vec = hex_decode(&meta.salt_hex)
            .filter(|v| v.len() == SALT_LEN)
            .ok_or_else(|| "Corrupt encryption salt in backup metadata".to_string())?;
        let mut salt = [0u8; SALT_LEN];
        salt.copy_from_slice(&salt_vec);
        let key = derive_key_pbkdf2(pass, &salt, PBKDF2_ITERS)?;
        let enc_bytes = fs::read(snap_dir.join("manifest.enc"))
            .map_err(|_| "Corrupt encrypted backup: missing manifest.enc".to_string())?;
        let aad_ctx = format!("NVBK-MANIFEST:{}", meta.id);
        let pt_bytes = decrypt_bytes_authenticated(&enc_bytes, &key, &salt, aad_ctx.as_bytes())?;
        let manifest_str = String::from_utf8(pt_bytes)
            .map_err(|_| "Corrupt decrypted manifest UTF-8".to_string())?;
        let parsed = parse_manifest_json(&manifest_str)?;
        if parsed.meta.id != meta.id
            || !parsed.meta.encrypted
            || parsed.meta.salt_hex != meta.salt_hex
            || parsed.meta.mode != meta.mode
        {
            return Err("Manifest metadata tampering detected".to_string());
        }
        Ok(parsed)
    } else {
        if has_enc {
            return Err(
                "Encrypted manifest present while metadata claims unencrypted (downgrade tampering)"
                    .to_string(),
            );
        }
        let manifest_bytes = fs::read(snap_dir.join("manifest.json"))
            .map_err(|_| format!("Missing manifest.json in snapshot '{backup_id}'"))?;
        let expected_sha = fs::read_to_string(snap_dir.join("manifest.sha256"))
            .map_err(|_| format!("Missing manifest.sha256 in snapshot '{backup_id}'"))?
            .trim()
            .to_string();
        let actual_sha = sha256_bytes(&manifest_bytes)?;
        if actual_sha != expected_sha {
            return Err(
                "Manifest tampering/corruption detected: manifest.sha256 digest mismatch"
                    .to_string(),
            );
        }
        let manifest_str = String::from_utf8(manifest_bytes)
            .map_err(|_| "Corrupt manifest.json UTF-8".to_string())?;
        let parsed = parse_manifest_json(&manifest_str)?;
        if parsed.meta.id != meta.id || parsed.meta.encrypted || parsed.meta.mode != meta.mode {
            return Err("Manifest metadata mismatch against backup.meta.json".to_string());
        }
        Ok(parsed)
    }
}

pub fn list_backups(dest_dir: &Path) -> Vec<BackupMeta> {
    let Ok(_shared_lock) = RepoLockGuard::acquire_shared_if_exists(dest_dir) else {
        return Vec::new();
    };
    list_backups_unlocked(dest_dir)
}

pub fn list_backups_unlocked(dest_dir: &Path) -> Vec<BackupMeta> {
    let mut out = Vec::new();
    let snaps = snapshots_dir(dest_dir);
    if !snaps.is_dir() {
        return out;
    }

    if let Ok(rd) = fs::read_dir(&snaps) {
        for entry in rd.filter_map(Result::ok) {
            let fname = entry.file_name().to_string_lossy().to_string();
            let path = entry.path();
            if !path.is_dir() {
                continue;
            }
            if let Some(id_rest) = fname.strip_prefix(".staging-") {
                out.push(BackupMeta {
                    id: id_rest.to_string(),
                    timestamp: 0,
                    mode: "Staging".to_string(),
                    status: "Interrupted".to_string(),
                    integrity_state: "Incomplete".to_string(),
                    encrypted: false,
                    salt_hex: String::new(),
                    file_count: 0,
                    total_bytes: 0,
                    stored_new_bytes: 0,
                    reused_bytes: 0,
                    parent_id: String::new(),
                    source_roots: Vec::new(),
                });
                continue;
            }
            let meta_path = path.join("backup.meta.json");
            if let Ok(raw) = fs::read_to_string(&meta_path) {
                match parse_meta_json(&raw) {
                    Ok(mut meta) => {
                        if !meta.encrypted {
                            if path.join("manifest.enc").is_file() {
                                meta.integrity_state = "Corrupted".to_string();
                            } else if let (Ok(mbytes), Ok(exp)) = (
                                fs::read(path.join("manifest.json")),
                                fs::read_to_string(path.join("manifest.sha256")),
                            ) {
                                if sha256_bytes(&mbytes).ok().as_deref() != Some(exp.trim()) {
                                    meta.integrity_state = "Corrupted".to_string();
                                }
                            } else {
                                meta.integrity_state = "Corrupted".to_string();
                            }
                        } else if !path.join("manifest.enc").is_file()
                            || path.join("manifest.json").is_file()
                        {
                            meta.integrity_state = "Corrupted".to_string();
                        }
                        out.push(meta);
                    }
                    Err(_) => {
                        out.push(BackupMeta {
                            id: fname,
                            timestamp: 0,
                            mode: "Unknown".to_string(),
                            status: "Corrupted".to_string(),
                            integrity_state: "Corrupted".to_string(),
                            encrypted: false,
                            salt_hex: String::new(),
                            file_count: 0,
                            total_bytes: 0,
                            stored_new_bytes: 0,
                            reused_bytes: 0,
                            parent_id: String::new(),
                            source_roots: Vec::new(),
                        });
                    }
                }
            }
        }
    }

    out.sort_by(|a, b| b.timestamp.cmp(&a.timestamp).then_with(|| b.id.cmp(&a.id)));
    out
}

fn validate_symlink_within_scope(link_path: &Path, scope_canon_root: &Path) -> Option<String> {
    let raw_target = fs::read_link(link_path).ok()?;
    let resolved = if raw_target.is_absolute() {
        raw_target.clone()
    } else {
        link_path.parent()?.join(&raw_target)
    };
    let canon_target = fs::canonicalize(&resolved).ok()?;
    if canon_target.starts_with(scope_canon_root) {
        Some(raw_target.to_string_lossy().to_string())
    } else {
        None
    }
}

struct ScannedItem {
    root_idx: usize,
    rel_within_root: Vec<String>,
    src_path: PathBuf,
    rel_path: String,
    original_path: String,
    kind: EntryKind,
    size: u64,
    mode: u32,
    mtime: u64,
    link_target: String,
}

fn collect_source_entries(
    root_idx: usize,
    rel_within_root: Vec<String>,
    src_item: &Path,
    scope_canon: &Path,
    rel_prefix: &str,
    entries: &mut Vec<ScannedItem>,
    skipped_symlinks: &mut u64,
) -> Result<(), String> {
    let meta = fs::symlink_metadata(src_item)
        .map_err(|e| format!("stat {} failed: {e}", src_item.display()))?;
    let ftype = meta.file_type();
    let mode = meta.permissions().mode() & 0o7777;
    let mtime_secs = meta
        .modified()
        .ok()
        .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
        .map(|d| d.as_secs())
        .unwrap_or(0);

    if ftype.is_symlink() {
        if let Some(target_str) = validate_symlink_within_scope(src_item, scope_canon) {
            entries.push(ScannedItem {
                root_idx,
                rel_within_root,
                src_path: src_item.to_path_buf(),
                rel_path: rel_prefix.to_string(),
                original_path: src_item.to_string_lossy().to_string(),
                kind: EntryKind::Symlink,
                size: 0,
                mode,
                mtime: mtime_secs,
                link_target: target_str,
            });
        } else {
            // Never follow or archive symlinks escaping the selected backup scope.
            *skipped_symlinks += 1;
        }
        return Ok(());
    }

    if ftype.is_file() {
        entries.push(ScannedItem {
            root_idx,
            rel_within_root,
            src_path: src_item.to_path_buf(),
            rel_path: rel_prefix.to_string(),
            original_path: src_item.to_string_lossy().to_string(),
            kind: EntryKind::File,
            size: meta.len(),
            mode,
            mtime: mtime_secs,
            link_target: String::new(),
        });
        return Ok(());
    }

    if ftype.is_dir() {
        entries.push(ScannedItem {
            root_idx,
            rel_within_root: rel_within_root.clone(),
            src_path: src_item.to_path_buf(),
            rel_path: rel_prefix.to_string(),
            original_path: src_item.to_string_lossy().to_string(),
            kind: EntryKind::Directory,
            size: 0,
            mode,
            mtime: mtime_secs,
            link_target: String::new(),
        });
        let mut children: Vec<PathBuf> = fs::read_dir(src_item)
            .map_err(|e| format!("read_dir {} failed: {e}", src_item.display()))?
            .filter_map(Result::ok)
            .map(|e| e.path())
            .collect();
        children.sort();
        for child in children {
            let cname = child
                .file_name()
                .map(|s| s.to_string_lossy().to_string())
                .unwrap_or_default();
            if cname.is_empty() {
                continue;
            }
            let next_rel = if rel_prefix.is_empty() {
                cname.clone()
            } else {
                format!("{rel_prefix}/{cname}")
            };
            let mut next_comps = rel_within_root.clone();
            next_comps.push(cname);
            collect_source_entries(
                root_idx,
                next_comps,
                &child,
                scope_canon,
                &next_rel,
                entries,
                skipped_symlinks,
            )?;
        }
        return Ok(());
    }

    // Explicitly skip special/dangerous files (FIFOs, Unix sockets, device nodes) without opening.
    Ok(())
}

/// Runs a real Full or Incremental backup into `<dest_dir>/nova-backups/`.
/// Builds inside `.staging-<id>/` and commits atomically under an exclusive repository lock.
pub fn run_backup(
    sources: &[String],
    dest_dir: &Path,
    mode: BackupMode,
    passphrase: Option<&str>,
    simulate_interrupt_after_files: Option<usize>,
) -> Result<BackupRunResult, String> {
    run_backup_with_hook(
        sources,
        dest_dir,
        mode,
        passphrase,
        simulate_interrupt_after_files,
        None,
    )
}

pub fn run_backup_with_hook(
    sources: &[String],
    dest_dir: &Path,
    mode: BackupMode,
    passphrase: Option<&str>,
    simulate_interrupt_after_files: Option<usize>,
    pre_copy_hook: Option<&dyn Fn(&Path)>,
) -> Result<BackupRunResult, String> {
    if sources.is_empty() {
        return Err("No backup source paths selected".to_string());
    }

    let dest_str = dest_dir.to_string_lossy().to_string();
    let (connected, writable, _, _, detail) = probe_destination_connectivity(&dest_str);
    if !connected || !writable {
        return Err(detail);
    }

    let _repo_lock = RepoLockGuard::acquire(dest_dir)?;

    let encrypted = passphrase.map(|p| !p.is_empty()).unwrap_or(false);

    fs::create_dir_all(snapshots_dir(dest_dir))
        .and_then(|_| fs::create_dir_all(blobs_dir(dest_dir)))
        .map_err(|e| format!("Failed creating backup repository directories: {e}"))?;
    let blobs_root_fd = DirFd::open_root(&blobs_dir(dest_dir))?;

    // Check prior completed backup for incremental deduplication (lock already held exclusively).
    // When encrypted, reuse the compatible parent snapshot's PBKDF2 salt so deduplicated encrypted
    // blobs from the parent remain decryptable and verifiable under this snapshot's metadata.
    let mut prior_map: HashMap<String, ManifestEntry> = HashMap::new();
    let mut parent_id = String::new();
    let mut parent_salt: Option<[u8; SALT_LEN]> = None;
    if mode == BackupMode::Incremental {
        let existing = list_backups_unlocked(dest_dir);
        if let Some(prev_meta) = existing
            .iter()
            .find(|m| m.status == "Completed" && m.integrity_state != "Corrupted")
        {
            if prev_meta.encrypted == encrypted {
                if let Ok(prev_manifest) =
                    load_manifest_unlocked(dest_dir, &prev_meta.id, passphrase)
                {
                    if encrypted {
                        if let Some(sv) =
                            hex_decode(&prev_meta.salt_hex).filter(|v| v.len() == SALT_LEN)
                        {
                            let mut s = [0u8; SALT_LEN];
                            s.copy_from_slice(&sv);
                            parent_salt = Some(s);
                            parent_id = prev_meta.id.clone();
                            for entry in prev_manifest.entries {
                                prior_map.insert(entry.rel_path.clone(), entry);
                            }
                        }
                    } else {
                        parent_id = prev_meta.id.clone();
                        for entry in prev_manifest.entries {
                            prior_map.insert(entry.rel_path.clone(), entry);
                        }
                    }
                }
            }
        }
    }

    let mut salt = [0u8; SALT_LEN];
    let key: Option<ZeroizingKey> = if encrypted {
        if let Some(ps) = parent_salt {
            salt = ps;
        } else {
            random_bytes(&mut salt)?;
        }
        let pass = passphrase.unwrap_or("");
        Some(derive_key_pbkdf2(pass, &salt, PBKDF2_ITERS)?)
    } else {
        None
    };

    let mut scanned = Vec::new();
    let mut skipped_symlinks = 0u64;
    let mut canon_roots = Vec::new();
    let mut root_fds: Vec<DirFd> = Vec::new();
    let mut root_tags: BTreeMap<String, usize> = BTreeMap::new();

    for src in sources {
        let p = Path::new(src);
        let meta =
            fs::symlink_metadata(p).map_err(|e| format!("Source '{}' unavailable: {e}", src))?;
        if meta.file_type().is_symlink() {
            return Err(format!(
                "Refusing top-level symbolic link source '{}' (safety policy)",
                src
            ));
        }
        let canon = fs::canonicalize(p)
            .map_err(|e| format!("Cannot canonicalize source '{}': {e}", src))?;
        canon_roots.push(canon.to_string_lossy().to_string());

        let (root_fd, init_comps) = if canon.is_dir() {
            (DirFd::open_root(&canon)?, Vec::new())
        } else {
            let parent = canon
                .parent()
                .ok_or_else(|| format!("Source '{}' has no parent directory", src))?;
            let fname = canon
                .file_name()
                .map(|s| s.to_string_lossy().to_string())
                .ok_or_else(|| format!("Invalid source filename '{}'", src))?;
            (DirFd::open_root(parent)?, vec![fname])
        };
        let root_idx = root_fds.len();
        root_fds.push(root_fd);

        let base_tag = sanitize_root_tag(&canon);
        let count = root_tags.entry(base_tag.clone()).or_insert(0);
        let rel_root = if *count == 0 {
            base_tag
        } else {
            format!("{base_tag}_{}", *count)
        };
        *count += 1;

        collect_source_entries(
            root_idx,
            init_comps,
            &canon,
            &canon,
            &rel_root,
            &mut scanned,
            &mut skipped_symlinks,
        )?;
    }

    let backup_id = generate_backup_id();
    let staging_dir = snapshots_dir(dest_dir).join(format!(".staging-{backup_id}"));
    fs::create_dir_all(&staging_dir)
        .map_err(|e| format!("Failed creating staging directory: {e}"))?;

    let mut manifest_entries = Vec::with_capacity(scanned.len());
    let mut total_bytes = 0u64;
    let mut stored_new_bytes = 0u64;
    let mut reused_bytes = 0u64;
    let mut reused_files = 0u64;
    let mut copied_files = 0u64;
    let mut file_count = 0u64;

    for (idx, item) in scanned.into_iter().enumerate() {
        if let Some(limit) = simulate_interrupt_after_files {
            if idx >= limit {
                return Err(format!(
                    "Backup interrupted cleanly in staging (.staging-{backup_id})"
                ));
            }
        }
        let ScannedItem {
            root_idx,
            rel_within_root,
            src_path,
            rel_path,
            original_path,
            kind,
            size,
            mode: mode_bits,
            mtime,
            link_target,
        } = item;

        match kind {
            EntryKind::Directory | EntryKind::Symlink => {
                manifest_entries.push(ManifestEntry {
                    rel_path,
                    original_path,
                    kind,
                    size: 0,
                    mode: mode_bits,
                    mtime_secs: mtime,
                    sha256: String::new(),
                    blob_rel: String::new(),
                    link_target,
                });
            }
            EntryKind::File => {
                file_count += 1;
                total_bytes = total_bytes.saturating_add(size);
                let comp_refs: Vec<&str> = rel_within_root.iter().map(String::as_str).collect();

                // Can we reuse unchanged file from previous backup safely (descriptor-checked)?
                let mut reused = false;
                if let Some(prev) = prior_map.get(&rel_path) {
                    if prev.kind == EntryKind::File
                        && prev.size == size
                        && prev.mtime_secs == mtime
                        && !prev.blob_rel.is_empty()
                        && open_blob_read_checked(&blobs_root_fd, &prev.blob_rel).is_ok()
                    {
                        if let Ok(mut fh) =
                            open_beneath_path_nofollow(&root_fds[root_idx], &comp_refs)
                        {
                            if let Ok((src_hash, _)) = sha256_file_handle(&mut fh, &src_path) {
                                if src_hash == prev.sha256 {
                                    reused = true;
                                    reused_files += 1;
                                    reused_bytes = reused_bytes.saturating_add(size);
                                    manifest_entries.push(ManifestEntry {
                                        rel_path: rel_path.clone(),
                                        original_path: original_path.clone(),
                                        kind: EntryKind::File,
                                        size,
                                        mode: mode_bits,
                                        mtime_secs: mtime,
                                        sha256: src_hash,
                                        blob_rel: prev.blob_rel.clone(),
                                        link_target: String::new(),
                                    });
                                }
                            }
                        }
                    }
                }

                if !reused {
                    let mut scan_fh = open_beneath_path_nofollow(&root_fds[root_idx], &comp_refs)?;
                    let (src_hash, actual_len) = sha256_file_handle(&mut scan_fh, &src_path)?;
                    drop(scan_fh);
                    if let Some(hook) = pre_copy_hook {
                        hook(&src_path);
                    }
                    let prefix = &src_hash[..2];
                    let prefix_fd = blobs_root_fd.mkdir_and_open_nofollow(prefix)?;

                    let blob_filename = if encrypted {
                        format!("{src_hash}-{backup_id}.nvbk")
                    } else {
                        src_hash.clone()
                    };
                    let blob_rel = format!("{prefix}/{blob_filename}");

                    match prefix_fd.try_open_file_read_nofollow(&blob_filename)? {
                        Some(mut existing_fh) => {
                            if let Some(ref k) = key {
                                let aad_ctx = format!("NVBK-BLOB:{src_hash}");
                                decrypt_and_verify_handle(
                                    &mut existing_fh,
                                    None,
                                    k,
                                    &salt,
                                    aad_ctx.as_bytes(),
                                )?;
                            } else {
                                let label = PathBuf::from(&blob_rel);
                                let (existing_hash, existing_len) =
                                    sha256_file_handle(&mut existing_fh, &label)?;
                                if existing_hash != src_hash || existing_len != actual_len {
                                    return Err(
                                        "Existing repository blob failed SHA-256 verification; refusing unsafe reuse"
                                            .to_string(),
                                    );
                                }
                            }
                            reused_bytes = reused_bytes.saturating_add(actual_len);
                        }
                        None => {
                            let mut copy_fh =
                                open_beneath_path_nofollow(&root_fds[root_idx], &comp_refs)?;
                            if let Some(ref k) = key {
                                let aad_ctx = format!("NVBK-BLOB:{src_hash}");
                                let (enc_hash, enc_len) = encrypt_file_handle_into_dir(
                                    &mut copy_fh,
                                    &src_path,
                                    &prefix_fd,
                                    &blob_filename,
                                    k,
                                    &salt,
                                    aad_ctx.as_bytes(),
                                )?;
                                if enc_hash != src_hash || enc_len != actual_len {
                                    let _ = prefix_fd.unlink_file(&blob_filename);
                                    return Err(
                                        "Source file changed or integrity mismatch during encrypted backup write"
                                            .to_string(),
                                    );
                                }
                            } else {
                                let (copy_hash, _) = copy_plain_verified_into_dir(
                                    &mut copy_fh,
                                    &src_path,
                                    &prefix_fd,
                                    &blob_filename,
                                    &src_hash,
                                )?;
                                if copy_hash != src_hash {
                                    let _ = prefix_fd.unlink_file(&blob_filename);
                                    return Err(
                                        "Integrity mismatch copying backup blob".to_string()
                                    );
                                }
                            }
                            stored_new_bytes = stored_new_bytes.saturating_add(actual_len);
                        }
                    }
                    copied_files += 1;
                    manifest_entries.push(ManifestEntry {
                        rel_path,
                        original_path,
                        kind: EntryKind::File,
                        size: actual_len,
                        mode: mode_bits,
                        mtime_secs: mtime,
                        sha256: src_hash,
                        blob_rel,
                        link_target: String::new(),
                    });
                }
            }
        }
    }

    let meta = BackupMeta {
        id: backup_id.clone(),
        timestamp: current_epoch_secs(),
        mode: mode.as_str().to_string(),
        status: "Completed".to_string(),
        integrity_state: "Verified".to_string(),
        encrypted,
        salt_hex: if encrypted {
            hex_encode(&salt)
        } else {
            String::new()
        },
        file_count,
        total_bytes,
        stored_new_bytes,
        reused_bytes,
        parent_id,
        source_roots: canon_roots,
    };
    let manifest = BackupManifest {
        meta: meta.clone(),
        entries: manifest_entries,
    };

    let meta_json = meta_to_json_str(&meta);
    let manifest_json = manifest_to_json_str(&manifest);

    write_and_sync_file(&staging_dir.join("backup.meta.json"), meta_json.as_bytes())?;

    if let Some(ref k) = key {
        let aad_ctx = format!("NVBK-MANIFEST:{backup_id}");
        let enc_manifest =
            encrypt_bytes_authenticated(manifest_json.as_bytes(), k, &salt, aad_ctx.as_bytes())?;
        write_and_sync_file(&staging_dir.join("manifest.enc"), &enc_manifest)?;
    } else {
        let m_sha = sha256_bytes(manifest_json.as_bytes())?;
        write_and_sync_file(&staging_dir.join("manifest.json"), manifest_json.as_bytes())?;
        write_and_sync_file(&staging_dir.join("manifest.sha256"), m_sha.as_bytes())?;
    }
    DirFd::open_root(&staging_dir)?.sync_dir()?;

    let snaps_dir = snapshots_dir(dest_dir);
    let final_snap_dir = snaps_dir.join(&backup_id);
    fs::rename(&staging_dir, &final_snap_dir)
        .map_err(|e| format!("commit backup snapshot failed: {e}"))?;
    DirFd::open_root(&snaps_dir)?.sync_dir()?;

    Ok(BackupRunResult {
        meta,
        reused_files,
        copied_files,
        skipped_symlinks,
    })
}

pub fn verify_backup(dest_dir: &Path, backup_id: &str, passphrase: Option<&str>) -> VerifyResult {
    let _shared_lock = match RepoLockGuard::acquire_shared_if_exists(dest_dir) {
        Ok(g) => g,
        Err(e) => {
            return VerifyResult {
                backup_id: backup_id.to_string(),
                valid: false,
                state: "Failed".to_string(),
                checked_files: 0,
                failed_files: Vec::new(),
                detail: e,
            };
        }
    };
    verify_backup_unlocked(dest_dir, backup_id, passphrase)
}

pub fn verify_backup_unlocked(
    dest_dir: &Path,
    backup_id: &str,
    passphrase: Option<&str>,
) -> VerifyResult {
    let manifest = match load_manifest_unlocked(dest_dir, backup_id, passphrase) {
        Ok(m) => m,
        Err(e) => {
            return VerifyResult {
                backup_id: backup_id.to_string(),
                valid: false,
                state: "Failed".to_string(),
                checked_files: 0,
                failed_files: Vec::new(),
                detail: e,
            };
        }
    };

    let key_and_salt: Option<(ZeroizingKey, [u8; SALT_LEN])> = if manifest.meta.encrypted {
        let Some(pass) = passphrase.filter(|p| !p.is_empty()) else {
            return VerifyResult {
                backup_id: backup_id.to_string(),
                valid: false,
                state: "PassphraseRequired".to_string(),
                checked_files: 0,
                failed_files: Vec::new(),
                detail: "Passphrase required to verify encrypted backup blobs".to_string(),
            };
        };
        let Some(salt_vec) = hex_decode(&manifest.meta.salt_hex).filter(|v| v.len() == SALT_LEN)
        else {
            return VerifyResult {
                backup_id: backup_id.to_string(),
                valid: false,
                state: "Corrupted".to_string(),
                checked_files: 0,
                failed_files: Vec::new(),
                detail: "Corrupt encryption salt".to_string(),
            };
        };
        let mut salt = [0u8; SALT_LEN];
        salt.copy_from_slice(&salt_vec);
        match derive_key_pbkdf2(pass, &salt, PBKDF2_ITERS) {
            Ok(k) => Some((k, salt)),
            Err(e) => {
                return VerifyResult {
                    backup_id: backup_id.to_string(),
                    valid: false,
                    state: "Failed".to_string(),
                    checked_files: 0,
                    failed_files: Vec::new(),
                    detail: e,
                };
            }
        }
    } else {
        None
    };

    let blobs_root_fd = match DirFd::open_root(&blobs_dir(dest_dir)) {
        Ok(fd) => fd,
        Err(e) => {
            return VerifyResult {
                backup_id: backup_id.to_string(),
                valid: false,
                state: "Corrupted".to_string(),
                checked_files: 0,
                failed_files: Vec::new(),
                detail: format!("Blob repository unavailable or symlinked: {e}"),
            };
        }
    };

    let mut checked = 0u64;
    let mut failed_files = Vec::new();
    for entry in &manifest.entries {
        if entry.kind != EntryKind::File {
            continue;
        }
        checked += 1;
        let mut blob_fh = match open_blob_read_checked(&blobs_root_fd, &entry.blob_rel) {
            Ok(fh) => fh,
            Err(e) => {
                failed_files.push(format!("{} (blob error: {e})", entry.rel_path));
                continue;
            }
        };
        if let Some((ref k, ref salt)) = key_and_salt {
            let aad_ctx = format!("NVBK-BLOB:{}", entry.sha256);
            match decrypt_and_verify_handle(&mut blob_fh, None, k, salt, aad_ctx.as_bytes()) {
                Ok((actual_hash, actual_len)) => {
                    if actual_hash != entry.sha256 || actual_len != entry.size {
                        failed_files.push(format!("{} (hash/size mismatch)", entry.rel_path));
                    }
                }
                Err(e) => {
                    failed_files.push(format!("{} ({e})", entry.rel_path));
                }
            }
        } else {
            let label = PathBuf::from(&entry.blob_rel);
            match sha256_file_handle(&mut blob_fh, &label) {
                Ok((actual_hash, actual_len)) => {
                    if actual_hash != entry.sha256 || actual_len != entry.size {
                        failed_files.push(format!("{} (hash/size mismatch)", entry.rel_path));
                    }
                }
                Err(e) => {
                    failed_files.push(format!("{} ({e})", entry.rel_path));
                }
            }
        }
    }

    if failed_files.is_empty() {
        VerifyResult {
            backup_id: backup_id.to_string(),
            valid: true,
            state: "Verified".to_string(),
            checked_files: checked,
            failed_files,
            detail: format!("Verified {checked} backed-up file(s) and manifest integrity"),
        }
    } else {
        VerifyResult {
            backup_id: backup_id.to_string(),
            valid: false,
            state: "Corrupted".to_string(),
            checked_files: checked,
            failed_files,
            detail: "One or more backup blobs failed cryptographic verification".to_string(),
        }
    }
}

pub fn discard_interrupted_staging(dest_dir: &Path, backup_id: &str) -> Result<(), String> {
    if !is_valid_backup_id(backup_id) {
        return Err("Invalid staging backup ID".to_string());
    }
    let _repo_lock = RepoLockGuard::acquire(dest_dir)?;
    let stage = snapshots_dir(dest_dir).join(format!(".staging-{backup_id}"));
    if !stage.is_dir() {
        return Err("Staging directory not found".to_string());
    }
    fs::remove_dir_all(&stage).map_err(|e| format!("remove staging failed: {e}"))
}

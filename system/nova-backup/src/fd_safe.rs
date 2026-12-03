//! Descriptor-relative (`openat2` / `openat` / `mkdirat` / `linkat` / `renameat2` / `symlinkat` / `fsync`)
//! filesystem operations preventing intermediate directory symlink races below an anchored `DirFd`.

use std::ffi::{c_char, c_int, c_long, c_uint, c_void, CStr, CString};
use std::fs::{File, Permissions};
use std::io::{self, Read};
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::{MetadataExt, PermissionsExt};
use std::os::unix::io::{AsRawFd, FromRawFd, OwnedFd};
use std::path::{Component, Path};

const O_RDONLY: c_int = 0o0;
const O_WRONLY: c_int = 0o1;
const O_RDWR: c_int = 0o2;
const O_CREAT: c_int = 0o100;
const O_EXCL: c_int = 0o200;
const O_NONBLOCK: c_int = 0o4000;
const O_DIRECTORY: c_int = 0o200_000;
const O_NOFOLLOW: c_int = 0o400_000;
const O_CLOEXEC: c_int = 0o2_000_000;
const O_PATH: c_int = 0o10_000_000;
const AT_REMOVEDIR: c_int = 0x200;
const RENAME_NOREPLACE: c_uint = 1;
const RENAME_EXCHANGE: c_uint = 2;

const RESOLVE_NO_SYMLINKS: u64 = 0x04;
const RESOLVE_BENEATH: u64 = 0x08;
#[cfg(target_arch = "x86_64")]
const SYS_OPENAT2: c_long = 437;

#[repr(C)]
struct OpenHow {
    flags: u64,
    mode: u64,
    resolve: u64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LinkOutcome {
    Created,
    AlreadyExists,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TargetKind {
    Missing,
    RegularFile,
    Directory,
    Symlink,
    Special,
}

impl TargetKind {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Missing => "missing",
            Self::RegularFile => "file",
            Self::Directory => "dir",
            Self::Symlink => "symlink",
            Self::Special => "special",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TargetStat {
    pub kind: TargetKind,
    pub dev: u64,
    pub ino: u64,
    pub mode: u32,
    pub size: u64,
    pub mtime_sec: i64,
    pub mtime_nsec: i64,
    pub ctime_sec: i64,
    pub ctime_nsec: i64,
}

impl TargetStat {
    pub fn missing() -> Self {
        Self {
            kind: TargetKind::Missing,
            dev: 0,
            ino: 0,
            mode: 0,
            size: 0,
            mtime_sec: 0,
            mtime_nsec: 0,
            ctime_sec: 0,
            ctime_nsec: 0,
        }
    }

    pub fn exists(&self) -> bool {
        self.kind != TargetKind::Missing
    }

    /// Compares immutable identity, permissions, size, and mtime after `RENAME_EXCHANGE`,
    /// excluding `ctime` because `renameat2(RENAME_EXCHANGE)` itself updates `ctime`.
    pub fn matches_post_exchange(&self, baseline: &TargetStat) -> bool {
        self.kind == baseline.kind
            && self.dev == baseline.dev
            && self.ino == baseline.ino
            && self.mode == baseline.mode
            && self.size == baseline.size
            && self.mtime_sec == baseline.mtime_sec
            && self.mtime_nsec == baseline.mtime_nsec
    }
}

#[repr(C)]
struct Dirent64 {
    d_ino: u64,
    d_off: i64,
    d_reclen: u16,
    d_type: u8,
    d_name: [c_char; 256],
}

extern "C" {
    fn open(pathname: *const c_char, flags: c_int, ...) -> c_int;
    fn openat(dirfd: c_int, pathname: *const c_char, flags: c_int, ...) -> c_int;
    fn mkdirat(dirfd: c_int, pathname: *const c_char, mode: c_uint) -> c_int;
    fn unlinkat(dirfd: c_int, pathname: *const c_char, flags: c_int) -> c_int;
    fn linkat(
        olddirfd: c_int,
        oldpath: *const c_char,
        newdirfd: c_int,
        newpath: *const c_char,
        flags: c_int,
    ) -> c_int;
    fn renameat2(
        olddirfd: c_int,
        oldpath: *const c_char,
        newdirfd: c_int,
        newpath: *const c_char,
        flags: c_uint,
    ) -> c_int;
    fn symlinkat(target: *const c_char, newdirfd: c_int, linkpath: *const c_char) -> c_int;
    fn readlinkat(dirfd: c_int, pathname: *const c_char, buf: *mut u8, bufsiz: usize) -> isize;
    fn fsync(fd: c_int) -> c_int;
    fn dup(oldfd: c_int) -> c_int;
    fn close(fd: c_int) -> c_int;
    fn fdopendir(fd: c_int) -> *mut c_void;
    fn readdir64(dirp: *mut c_void) -> *mut Dirent64;
    fn closedir(dirp: *mut c_void) -> c_int;
    fn __errno_location() -> *mut c_int;
    #[cfg(target_arch = "x86_64")]
    fn syscall(number: c_long, ...) -> c_long;
}

fn path_to_cstr(p: &Path) -> Result<CString, String> {
    CString::new(p.as_os_str().as_bytes())
        .map_err(|_| "Interior NUL byte in filesystem path".to_string())
}

fn name_to_cstr(name: &str) -> Result<CString, String> {
    if name.is_empty() || name.contains('/') || name == "." || name == ".." {
        return Err(format!("Invalid relative path component '{name}'"));
    }
    CString::new(name.as_bytes()).map_err(|_| "Interior NUL byte in filename".to_string())
}

fn rel_slice_to_cstr(rel_components: &[&str]) -> Result<CString, String> {
    if rel_components.is_empty() {
        return Err("Empty relative component list".to_string());
    }
    for comp in rel_components {
        let _ = name_to_cstr(comp)?;
    }
    let joined = rel_components.join("/");
    CString::new(joined.as_bytes()).map_err(|_| "Interior NUL byte in relative path".to_string())
}

/// Owned file descriptor pointing to an opened directory (`O_DIRECTORY | O_NOFOLLOW`).
pub struct DirFd(OwnedFd);

impl DirFd {
    /// Opens an existing directory root without following a symlink at the final component.
    pub fn open_root(path: &Path) -> Result<Self, String> {
        let cpath = path_to_cstr(path)?;
        let fd = unsafe {
            open(
                cpath.as_ptr(),
                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            return Err(format!("open directory {} failed: {err}", path.display()));
        }
        Ok(Self(unsafe { OwnedFd::from_raw_fd(fd) }))
    }

    pub fn try_clone(&self) -> Result<Self, String> {
        self.0
            .try_clone()
            .map(Self)
            .map_err(|e| format!("dup dir fd failed: {e}"))
    }

    #[cfg(target_arch = "x86_64")]
    fn try_openat2(&self, rel: &CString, open_flags: c_int) -> Result<Option<OwnedFd>, String> {
        let how = OpenHow {
            flags: open_flags as u64,
            mode: 0,
            resolve: RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS,
        };
        let fd = unsafe {
            syscall(
                SYS_OPENAT2,
                self.0.as_raw_fd(),
                rel.as_ptr(),
                (&raw const how).cast::<u8>(),
                std::mem::size_of::<OpenHow>(),
            )
        };
        if fd >= 0 {
            return Ok(Some(unsafe { OwnedFd::from_raw_fd(fd as c_int) }));
        }
        let err = io::Error::last_os_error();
        let raw = err.raw_os_error().unwrap_or(0);
        // Only fall back to per-component O_NOFOLLOW traversal when openat2 itself is unsupported.
        if raw == 38 /* ENOSYS */ || raw == 1
        /* EPERM */
        {
            return Ok(None);
        }
        Err(format!(
            "openat2({}, RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS) failed: {err}",
            rel.to_string_lossy()
        ))
    }

    #[cfg(not(target_arch = "x86_64"))]
    fn try_openat2(&self, _rel: &CString, _open_flags: c_int) -> Result<Option<OwnedFd>, String> {
        Ok(None)
    }

    pub fn open_subdir_nofollow(&self, name: &str) -> Result<Self, String> {
        let cname = name_to_cstr(name)?;
        let fd = unsafe {
            openat(
                self.0.as_raw_fd(),
                cname.as_ptr(),
                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            return Err(format!(
                "open subdirectory '{name}' failed (possible symlink race): {err}"
            ));
        }
        Ok(Self(unsafe { OwnedFd::from_raw_fd(fd) }))
    }

    pub fn try_open_subdir_nofollow(&self, name: &str) -> Result<Option<Self>, String> {
        let cname = name_to_cstr(name)?;
        let fd = unsafe {
            openat(
                self.0.as_raw_fd(),
                cname.as_ptr(),
                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::NotFound {
                return Ok(None);
            }
            return Err(format!(
                "open subdirectory '{name}' failed (possible symlink race): {err}"
            ));
        }
        Ok(Some(Self(unsafe { OwnedFd::from_raw_fd(fd) })))
    }

    pub fn mkdir_and_open_nofollow(&self, name: &str) -> Result<Self, String> {
        let cname = name_to_cstr(name)?;
        let rc = unsafe { mkdirat(self.0.as_raw_fd(), cname.as_ptr(), 0o755) };
        if rc < 0 {
            let err = io::Error::last_os_error();
            if err.kind() != io::ErrorKind::AlreadyExists {
                return Err(format!("mkdirat '{name}' failed: {err}"));
            }
        }
        self.open_subdir_nofollow(name)
    }

    pub fn walk_dirs_nofollow(&self, components: &[&str], create: bool) -> Result<Self, String> {
        if components.is_empty() {
            return self.try_clone();
        }
        if !create {
            let rel = rel_slice_to_cstr(components)?;
            if let Some(fd) = self.try_openat2(&rel, O_RDONLY | O_DIRECTORY | O_CLOEXEC)? {
                return Ok(Self(fd));
            }
        }
        let mut cur = self.try_clone()?;
        for comp in components {
            cur = if create {
                cur.mkdir_and_open_nofollow(comp)?
            } else {
                cur.open_subdir_nofollow(comp)?
            };
        }
        Ok(cur)
    }

    pub fn try_open_file_read_nofollow(&self, name: &str) -> Result<Option<File>, String> {
        let cname = name_to_cstr(name)?;
        let fd = unsafe {
            openat(
                self.0.as_raw_fd(),
                cname.as_ptr(),
                O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::NotFound {
                return Ok(None);
            }
            return Err(format!("open '{name}' (O_NOFOLLOW) failed: {err}"));
        }
        let file = File::from(unsafe { OwnedFd::from_raw_fd(fd) });
        let meta = file
            .metadata()
            .map_err(|e| format!("fstat '{name}' failed: {e}"))?;
        if !meta.file_type().is_file() {
            return Err(format!(
                "Refusing non-regular file '{name}' during descriptor read"
            ));
        }
        Ok(Some(file))
    }

    pub fn open_file_read_nofollow(&self, name: &str) -> Result<File, String> {
        match self.try_open_file_read_nofollow(name)? {
            Some(f) => Ok(f),
            None => Err(format!("open '{name}' failed: No such file")),
        }
    }

    pub fn open_file_create_excl(&self, name: &str, mode: u32) -> Result<File, String> {
        let cname = name_to_cstr(name)?;
        let fd = unsafe {
            openat(
                self.0.as_raw_fd(),
                cname.as_ptr(),
                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                mode & 0o0777,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            return Err(format!(
                "exclusive create '{name}' (O_EXCL|O_NOFOLLOW) failed: {err}"
            ));
        }
        Ok(File::from(unsafe { OwnedFd::from_raw_fd(fd) }))
    }

    pub fn open_file_rw_create_nofollow(&self, name: &str, mode: u32) -> Result<File, String> {
        let cname = name_to_cstr(name)?;
        let fd = unsafe {
            openat(
                self.0.as_raw_fd(),
                cname.as_ptr(),
                O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC,
                mode & 0o0777,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            return Err(format!(
                "open/create '{name}' (O_RDWR|O_CREAT|O_NOFOLLOW) failed: {err}"
            ));
        }
        let file = File::from(unsafe { OwnedFd::from_raw_fd(fd) });
        let meta = file
            .metadata()
            .map_err(|e| format!("fstat '{name}' failed: {e}"))?;
        if !meta.file_type().is_file() {
            return Err(format!("Refusing non-regular file '{name}'"));
        }
        Ok(file)
    }

    pub fn write_and_sync_file_excl(
        &self,
        name: &str,
        mode: u32,
        data: &[u8],
    ) -> Result<(), String> {
        use std::io::Write;
        let mut f = self.open_file_create_excl(name, mode)?;
        if let Err(e) = f.write_all(data).and_then(|_| f.sync_all()) {
            drop(f);
            let _ = self.unlink_file(name);
            return Err(format!("write/sync '{name}' failed: {e}"));
        }
        Ok(())
    }

    pub fn link_file_here(&self, from_name: &str, to_name: &str) -> Result<LinkOutcome, String> {
        let cfrom = name_to_cstr(from_name)?;
        let cto = name_to_cstr(to_name)?;
        let rc = unsafe {
            linkat(
                self.0.as_raw_fd(),
                cfrom.as_ptr(),
                self.0.as_raw_fd(),
                cto.as_ptr(),
                0,
            )
        };
        if rc == 0 {
            return Ok(LinkOutcome::Created);
        }
        let err = io::Error::last_os_error();
        if err.kind() == io::ErrorKind::AlreadyExists {
            return Ok(LinkOutcome::AlreadyExists);
        }
        Err(format!("linkat '{from_name}' -> '{to_name}' failed: {err}"))
    }

    pub fn set_permissions(&self, mode: u32) -> Result<(), String> {
        let dir_handle = File::from(
            self.0
                .try_clone()
                .map_err(|e| format!("dup fd for fchmod failed: {e}"))?,
        );
        dir_handle
            .set_permissions(Permissions::from_mode(mode & 0o0777))
            .map_err(|e| format!("fchmod directory failed: {e}"))
    }

    pub fn unlink_file(&self, name: &str) -> Result<(), String> {
        let cname = name_to_cstr(name)?;
        let rc = unsafe { unlinkat(self.0.as_raw_fd(), cname.as_ptr(), 0) };
        if rc < 0 {
            let err = io::Error::last_os_error();
            if err.kind() != io::ErrorKind::NotFound {
                return Err(format!("unlinkat '{name}' failed: {err}"));
            }
        }
        Ok(())
    }

    pub fn unlink_empty_subdir(&self, name: &str) -> Result<(), String> {
        let cname = name_to_cstr(name)?;
        let rc = unsafe { unlinkat(self.0.as_raw_fd(), cname.as_ptr(), AT_REMOVEDIR) };
        if rc < 0 {
            let err = io::Error::last_os_error();
            return Err(format!("unlinkat(AT_REMOVEDIR) '{name}' failed: {err}"));
        }
        Ok(())
    }

    pub fn rename_file(&self, from: &str, to: &str, allow_overwrite: bool) -> Result<(), String> {
        let cfrom = name_to_cstr(from)?;
        let cto = name_to_cstr(to)?;
        let flags = if allow_overwrite { 0 } else { RENAME_NOREPLACE };
        let rc = unsafe {
            renameat2(
                self.0.as_raw_fd(),
                cfrom.as_ptr(),
                self.0.as_raw_fd(),
                cto.as_ptr(),
                flags,
            )
        };
        if rc < 0 {
            let err = io::Error::last_os_error();
            return Err(format!("renameat2 '{from}' -> '{to}' failed: {err}"));
        }
        Ok(())
    }

    pub fn rename_file_raw(
        &self,
        from: &str,
        to: &str,
        allow_overwrite: bool,
    ) -> Result<(), io::Error> {
        let cfrom =
            name_to_cstr(from).map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e))?;
        let cto = name_to_cstr(to).map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e))?;
        let flags = if allow_overwrite { 0 } else { RENAME_NOREPLACE };
        let rc = unsafe {
            renameat2(
                self.0.as_raw_fd(),
                cfrom.as_ptr(),
                self.0.as_raw_fd(),
                cto.as_ptr(),
                flags,
            )
        };
        if rc < 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(())
    }

    pub fn rename_exchange(&self, from: &str, to: &str) -> Result<(), io::Error> {
        let cfrom =
            name_to_cstr(from).map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e))?;
        let cto = name_to_cstr(to).map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e))?;
        let rc = unsafe {
            renameat2(
                self.0.as_raw_fd(),
                cfrom.as_ptr(),
                self.0.as_raw_fd(),
                cto.as_ptr(),
                RENAME_EXCHANGE,
            )
        };
        if rc < 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(())
    }

    pub fn stat_at_nofollow(&self, name: &str) -> Result<TargetStat, String> {
        let cname = name_to_cstr(name)?;
        let fd = unsafe {
            openat(
                self.0.as_raw_fd(),
                cname.as_ptr(),
                O_PATH | O_NOFOLLOW | O_CLOEXEC,
            )
        };
        if fd < 0 {
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::NotFound {
                return Ok(TargetStat::missing());
            }
            return Err(format!("openat(O_PATH|O_NOFOLLOW) '{name}' failed: {err}"));
        }
        let handle = File::from(unsafe { OwnedFd::from_raw_fd(fd) });
        let meta = handle
            .metadata()
            .map_err(|e| format!("fstat '{name}' failed: {e}"))?;
        let ft = meta.file_type();
        let kind = if ft.is_symlink() {
            TargetKind::Symlink
        } else if ft.is_dir() {
            TargetKind::Directory
        } else if ft.is_file() {
            TargetKind::RegularFile
        } else {
            TargetKind::Special
        };
        Ok(TargetStat {
            kind,
            dev: meta.dev(),
            ino: meta.ino(),
            mode: meta.mode() & 0o7777,
            size: meta.size(),
            mtime_sec: meta.mtime(),
            mtime_nsec: meta.mtime_nsec(),
            ctime_sec: meta.ctime(),
            ctime_nsec: meta.ctime_nsec(),
        })
    }

    pub fn stat_rel_path_nofollow(&self, rel_components: &[&str]) -> Result<TargetStat, String> {
        if rel_components.is_empty() {
            return Err("Empty relative component path for stat_rel_path_nofollow".to_string());
        }
        let mut cur = self.try_clone()?;
        for comp in &rel_components[..rel_components.len() - 1] {
            let st = cur.stat_at_nofollow(comp)?;
            match st.kind {
                TargetKind::Missing => return Ok(TargetStat::missing()),
                TargetKind::Directory => {
                    cur = cur.open_subdir_nofollow(comp)?;
                }
                TargetKind::Symlink => {
                    return Err(format!(
                        "Refusing intermediate symlink '{comp}' during anchored inspection"
                    ));
                }
                TargetKind::RegularFile | TargetKind::Special => {
                    return Err(format!(
                        "Intermediate component '{comp}' is not a directory"
                    ));
                }
            }
        }
        cur.stat_at_nofollow(rel_components[rel_components.len() - 1])
    }

    pub fn read_link_at(&self, name: &str) -> Result<String, String> {
        let cname = name_to_cstr(name)?;
        let mut buf_len = 512usize;
        loop {
            let mut buf = vec![0u8; buf_len];
            let n = unsafe {
                readlinkat(
                    self.0.as_raw_fd(),
                    cname.as_ptr(),
                    buf.as_mut_ptr(),
                    buf.len(),
                )
            };
            if n < 0 {
                let err = io::Error::last_os_error();
                return Err(format!("readlinkat '{name}' failed: {err}"));
            }
            let used = n as usize;
            if used < buf.len() {
                buf.truncate(used);
                return String::from_utf8(buf)
                    .map_err(|_| format!("Non-UTF-8 symlink target for '{name}'"));
            }
            if buf_len >= 65536 {
                return Err(format!("Symlink target for '{name}' exceeds 64 KiB limit"));
            }
            buf_len *= 2;
        }
    }

    pub fn read_dir_names(&self) -> Result<Vec<String>, String> {
        struct DirPtr(*mut c_void);
        impl Drop for DirPtr {
            fn drop(&mut self) {
                if !self.0.is_null() {
                    unsafe {
                        let _ = closedir(self.0);
                    }
                }
            }
        }

        let dup_fd = unsafe { dup(self.0.as_raw_fd()) };
        if dup_fd < 0 {
            let err = io::Error::last_os_error();
            return Err(format!("dup dirfd for readdir failed: {err}"));
        }
        let dirp = unsafe { fdopendir(dup_fd) };
        if dirp.is_null() {
            let err = io::Error::last_os_error();
            unsafe {
                let _ = close(dup_fd);
            }
            return Err(format!("fdopendir failed: {err}"));
        }
        let _guard = DirPtr(dirp);
        let mut names = Vec::new();
        loop {
            unsafe {
                *__errno_location() = 0;
            }
            let ent = unsafe { readdir64(dirp) };
            if ent.is_null() {
                let err = io::Error::last_os_error();
                if err.raw_os_error().unwrap_or(0) != 0 {
                    return Err(format!("readdir64 failed: {err}"));
                }
                break;
            }
            let name_cstr = unsafe { CStr::from_ptr((*ent).d_name.as_ptr()) };
            let bytes = name_cstr.to_bytes();
            if bytes == b"." || bytes == b".." {
                continue;
            }
            if let Ok(text) = std::str::from_utf8(bytes) {
                names.push(text.to_string());
            }
        }
        names.sort();
        Ok(names)
    }

    pub fn try_read_file_to_vec_nofollow(&self, name: &str) -> Result<Option<Vec<u8>>, String> {
        let Some(mut file) = self.try_open_file_read_nofollow(name)? else {
            return Ok(None);
        };
        let mut data = Vec::new();
        file.read_to_end(&mut data)
            .map_err(|e| format!("read '{name}' failed: {e}"))?;
        Ok(Some(data))
    }

    pub fn read_file_to_vec_nofollow(&self, name: &str) -> Result<Vec<u8>, String> {
        let mut file = self.open_file_read_nofollow(name)?;
        let mut data = Vec::new();
        file.read_to_end(&mut data)
            .map_err(|e| format!("read '{name}' failed: {e}"))?;
        Ok(data)
    }

    pub fn read_file_to_string_nofollow(&self, name: &str) -> Result<String, String> {
        let data = self.read_file_to_vec_nofollow(name)?;
        String::from_utf8(data).map_err(|_| format!("Non-UTF-8 content in '{name}'"))
    }

    pub fn try_read_file_to_string_nofollow(&self, name: &str) -> Result<Option<String>, String> {
        let Some(data) = self.try_read_file_to_vec_nofollow(name)? else {
            return Ok(None);
        };
        String::from_utf8(data)
            .map(Some)
            .map_err(|_| format!("Non-UTF-8 content in '{name}'"))
    }

    pub fn symlink_at(&self, link_target: &str, name: &str) -> Result<(), String> {
        self.symlink_at_raw(link_target, name)
            .map_err(|err| format!("symlinkat '{name}' failed: {err}"))
    }

    pub fn symlink_at_raw(&self, link_target: &str, name: &str) -> Result<(), io::Error> {
        if link_target.is_empty() || link_target.contains('\0') {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "Invalid symlink target",
            ));
        }
        let ctarget = CString::new(link_target.as_bytes()).map_err(|_| {
            io::Error::new(
                io::ErrorKind::InvalidInput,
                "Interior NUL byte in symlink target",
            )
        })?;
        let cname =
            name_to_cstr(name).map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e))?;
        let rc = unsafe { symlinkat(ctarget.as_ptr(), self.0.as_raw_fd(), cname.as_ptr()) };
        if rc < 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(())
    }

    pub fn sync_dir(&self) -> Result<(), String> {
        loop {
            let rc = unsafe { fsync(self.0.as_raw_fd()) };
            if rc == 0 {
                return Ok(());
            }
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::Interrupted {
                continue;
            }
            return Err(format!("fsync directory failed: {err}"));
        }
    }
}

/// Opens a regular file located at `rel_components` beneath `root_fd`, preferring `openat2`
/// (`RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS`) with per-component `O_DIRECTORY | O_NOFOLLOW` fallback.
pub fn open_beneath_path_nofollow(
    root_fd: &DirFd,
    rel_components: &[&str],
) -> Result<File, String> {
    if rel_components.is_empty() {
        return Err("Empty relative path for descriptor read".to_string());
    }
    let rel_cstr = rel_slice_to_cstr(rel_components)?;
    if let Some(fd) = root_fd.try_openat2(&rel_cstr, O_RDONLY | O_NONBLOCK | O_CLOEXEC)? {
        let file = File::from(fd);
        let meta = file
            .metadata()
            .map_err(|e| format!("fstat {} failed: {e}", rel_cstr.to_string_lossy()))?;
        if !meta.file_type().is_file() {
            return Err(format!(
                "Refusing non-regular file '{}' during openat2 read",
                rel_cstr.to_string_lossy()
            ));
        }
        return Ok(file);
    }

    let parent_dirs = &rel_components[..rel_components.len() - 1];
    let fname = rel_components[rel_components.len() - 1];
    let parent = root_fd.walk_dirs_nofollow(parent_dirs, false)?;
    parent.open_file_read_nofollow(fname)
}

/// Anchors at `/` (`O_DIRECTORY | O_NOFOLLOW`) and traverses every component of `abs_dir`
/// without following any symlinks (`openat2` on read-only traversal, `mkdirat` + `openat(O_NOFOLLOW)`
/// when creating missing subdirectories).
pub fn open_anchored_abs_dir(abs_dir: &Path, create: bool) -> Result<DirFd, String> {
    if !abs_dir.is_absolute() {
        return Err(format!(
            "Anchored open requires absolute path: {}",
            abs_dir.display()
        ));
    }
    let mut comps = Vec::new();
    for comp in abs_dir.components() {
        match comp {
            Component::RootDir => {}
            Component::Normal(s) => {
                let text = s
                    .to_str()
                    .ok_or_else(|| "Non-UTF-8 component in anchored path".to_string())?;
                comps.push(text);
            }
            Component::CurDir | Component::ParentDir | Component::Prefix(_) => {
                return Err(format!(
                    "Unsafe path component in anchored path: {}",
                    abs_dir.display()
                ));
            }
        }
    }
    let root_anchor = DirFd::open_root(Path::new("/"))?;
    root_anchor.walk_dirs_nofollow(&comps, create)
}

/// Inspects an absolute target path strictly from `/` (`O_DIRECTORY | O_NOFOLLOW` / `O_PATH`)
/// without creating any directories or following symlinks in any ancestor or leaf component.
pub fn stat_abs_path_nofollow(abs_path: &Path) -> Result<TargetStat, String> {
    if !abs_path.is_absolute() {
        return Err(format!(
            "Anchored stat requires absolute path: {}",
            abs_path.display()
        ));
    }
    let mut comps = Vec::new();
    for comp in abs_path.components() {
        match comp {
            Component::RootDir => {}
            Component::Normal(s) => {
                let text = s
                    .to_str()
                    .ok_or_else(|| "Non-UTF-8 component in anchored path".to_string())?;
                comps.push(text);
            }
            Component::CurDir | Component::ParentDir | Component::Prefix(_) => {
                return Err(format!(
                    "Unsafe path component in anchored path: {}",
                    abs_path.display()
                ));
            }
        }
    }
    if comps.is_empty() {
        return Err("Cannot stat root directory as restore file target".to_string());
    }
    let root_anchor = DirFd::open_root(Path::new("/"))?;
    root_anchor.stat_rel_path_nofollow(&comps)
}

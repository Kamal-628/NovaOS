//! Descriptor-relative (`openat2` / `openat` / `mkdirat` / `linkat` / `renameat2` / `symlinkat` / `fsync`)
//! filesystem operations preventing intermediate directory symlink races below an anchored `DirFd`.

use std::ffi::{c_char, c_int, c_long, c_uint, CString};
use std::fs::{File, Permissions};
use std::io;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::PermissionsExt;
use std::os::unix::io::{AsRawFd, FromRawFd, OwnedFd};
use std::path::{Component, Path};

const O_RDONLY: c_int = 0o0;
const O_WRONLY: c_int = 0o1;
const O_CREAT: c_int = 0o100;
const O_EXCL: c_int = 0o200;
const O_DIRECTORY: c_int = 0o200_000;
const O_NOFOLLOW: c_int = 0o400_000;
const O_CLOEXEC: c_int = 0o2_000_000;
const AT_REMOVEDIR: c_int = 0x200;
const RENAME_NOREPLACE: c_uint = 1;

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
    fn fsync(fd: c_int) -> c_int;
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
                O_RDONLY | O_NOFOLLOW | O_CLOEXEC,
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

    pub fn symlink_at(&self, link_target: &str, name: &str) -> Result<(), String> {
        if link_target.is_empty() || link_target.contains('\0') {
            return Err("Invalid symlink target".to_string());
        }
        let ctarget = CString::new(link_target.as_bytes())
            .map_err(|_| "Interior NUL byte in symlink target".to_string())?;
        let cname = name_to_cstr(name)?;
        let rc = unsafe { symlinkat(ctarget.as_ptr(), self.0.as_raw_fd(), cname.as_ptr()) };
        if rc < 0 {
            let err = io::Error::last_os_error();
            return Err(format!("symlinkat '{name}' failed: {err}"));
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
    if let Some(fd) = root_fd.try_openat2(&rel_cstr, O_RDONLY | O_CLOEXEC)? {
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

//! Authenticated encryption (`AES-256-GCM`), KDF (`PBKDF2-HMAC-SHA256`), CSPRNG, and streaming
//! `SHA-256` backed strictly by system OpenSSL `libcrypto`, plus optional `secret-tool` keyring.

use std::ffi::{c_char, c_int, c_uint, c_void};
use std::fs::{File, OpenOptions};
use std::io::{Read, Write};
use std::os::unix::fs::OpenOptionsExt;
use std::path::Path;
use std::process::{Command, Stdio};
use std::ptr;

use crate::fd_safe::{DirFd, LinkOutcome};

pub const LINUX_O_NOFOLLOW: i32 = 0o400_000;

/// Overwrites every byte in `buf` with zeros via volatile writes so LLVM cannot elide scrubbing.
pub fn zeroize_bytes(buf: &mut [u8]) {
    for b in buf {
        unsafe {
            ptr::write_volatile(b, 0);
        }
    }
}

pub fn open_nofollow_read(path: &Path) -> Result<File, String> {
    OpenOptions::new()
        .read(true)
        .custom_flags(LINUX_O_NOFOLLOW)
        .open(path)
        .map_err(|e| format!("open {} failed: {e}", path.display()))
}

#[repr(C)]
struct EvpMdCtx {
    _private: [u8; 0],
}
#[repr(C)]
struct EvpMd {
    _private: [u8; 0],
}
#[repr(C)]
struct EvpCipherCtx {
    _private: [u8; 0],
}
#[repr(C)]
struct EvpCipher {
    _private: [u8; 0],
}

const EVP_CTRL_AEAD_SET_IVLEN: c_int = 0x9;
const EVP_CTRL_AEAD_GET_TAG: c_int = 0x10;
const EVP_CTRL_AEAD_SET_TAG: c_int = 0x11;

pub const SALT_LEN: usize = 16;
pub const IV_LEN: usize = 12;
pub const TAG_LEN: usize = 16;
pub const KEY_LEN: usize = 32;
pub const PBKDF2_ITERS: i32 = 600_000;
pub const STREAM_CHUNK_SIZE: usize = 1024 * 1024;
const MAGIC_BLOB: &[u8; 5] = b"NVBK1";

#[link(name = "crypto")]
extern "C" {
    fn RAND_bytes(buf: *mut u8, num: c_int) -> c_int;
    fn EVP_sha256() -> *const EvpMd;
    fn EVP_MD_CTX_new() -> *mut EvpMdCtx;
    fn EVP_MD_CTX_free(ctx: *mut EvpMdCtx);
    fn EVP_DigestInit_ex(ctx: *mut EvpMdCtx, md: *const EvpMd, impl_ptr: *mut c_void) -> c_int;
    fn EVP_DigestUpdate(ctx: *mut EvpMdCtx, d: *const c_void, cnt: usize) -> c_int;
    fn EVP_DigestFinal_ex(ctx: *mut EvpMdCtx, md: *mut u8, s: *mut c_uint) -> c_int;

    fn PKCS5_PBKDF2_HMAC(
        pass: *const c_char,
        passlen: c_int,
        salt: *const u8,
        saltlen: c_int,
        iter: c_int,
        digest: *const EvpMd,
        keylen: c_int,
        out: *mut u8,
    ) -> c_int;

    fn EVP_aes_256_gcm() -> *const EvpCipher;
    fn EVP_CIPHER_CTX_new() -> *mut EvpCipherCtx;
    fn EVP_CIPHER_CTX_free(ctx: *mut EvpCipherCtx);
    fn EVP_CIPHER_CTX_ctrl(
        ctx: *mut EvpCipherCtx,
        type_: c_int,
        arg: c_int,
        ptr: *mut c_void,
    ) -> c_int;

    fn EVP_EncryptInit_ex(
        ctx: *mut EvpCipherCtx,
        cipher: *const EvpCipher,
        impl_ptr: *mut c_void,
        key: *const u8,
        iv: *const u8,
    ) -> c_int;
    fn EVP_EncryptUpdate(
        ctx: *mut EvpCipherCtx,
        out: *mut u8,
        outl: *mut c_int,
        in_buf: *const u8,
        inl: c_int,
    ) -> c_int;
    fn EVP_EncryptFinal_ex(ctx: *mut EvpCipherCtx, out: *mut u8, outl: *mut c_int) -> c_int;

    fn EVP_DecryptInit_ex(
        ctx: *mut EvpCipherCtx,
        cipher: *const EvpCipher,
        impl_ptr: *mut c_void,
        key: *const u8,
        iv: *const u8,
    ) -> c_int;
    fn EVP_DecryptUpdate(
        ctx: *mut EvpCipherCtx,
        out: *mut u8,
        outl: *mut c_int,
        in_buf: *const u8,
        inl: c_int,
    ) -> c_int;
    fn EVP_DecryptFinal_ex(ctx: *mut EvpCipherCtx, outm: *mut u8, outl: *mut c_int) -> c_int;
}

/// Key buffer automatically scrubbed via volatile writes on Drop.
pub struct ZeroizingKey(pub [u8; KEY_LEN]);

impl Drop for ZeroizingKey {
    fn drop(&mut self) {
        zeroize_bytes(&mut self.0);
    }
}

struct MdCtxGuard(*mut EvpMdCtx);
impl Drop for MdCtxGuard {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe { EVP_MD_CTX_free(self.0) };
        }
    }
}

struct CipherCtxGuard(*mut EvpCipherCtx);
impl Drop for CipherCtxGuard {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe { EVP_CIPHER_CTX_free(self.0) };
        }
    }
}

pub fn hex_encode(bytes: &[u8]) -> String {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut s = String::with_capacity(bytes.len() * 2);
    for &b in bytes {
        s.push(HEX[(b >> 4) as usize] as char);
        s.push(HEX[(b & 0x0f) as usize] as char);
    }
    s
}

pub fn hex_decode(hex: &str) -> Option<Vec<u8>> {
    let bytes = hex.as_bytes();
    if !bytes.len().is_multiple_of(2) {
        return None;
    }
    let (chunks, _) = bytes.as_chunks::<2>();
    let mut out = Vec::with_capacity(chunks.len());
    for chunk in chunks {
        let hi = (chunk[0] as char).to_digit(16)? as u8;
        let lo = (chunk[1] as char).to_digit(16)? as u8;
        out.push((hi << 4) | lo);
    }
    Some(out)
}

pub fn random_bytes(out: &mut [u8]) -> Result<(), String> {
    let len = c_int::try_from(out.len()).map_err(|_| "random length overflow".to_string())?;
    let ok = unsafe { RAND_bytes(out.as_mut_ptr(), len) };
    if ok == 1 {
        Ok(())
    } else {
        Err("OpenSSL RAND_bytes CSPRNG failed".to_string())
    }
}

pub fn sha256_bytes(data: &[u8]) -> Result<String, String> {
    let md = unsafe { EVP_sha256() };
    if md.is_null() {
        return Err("EVP_sha256 returned null".to_string());
    }
    let ctx = unsafe { EVP_MD_CTX_new() };
    if ctx.is_null() {
        return Err("EVP_MD_CTX_new failed".to_string());
    }
    let _guard = MdCtxGuard(ctx);
    if unsafe { EVP_DigestInit_ex(ctx, md, ptr::null_mut()) } != 1 {
        return Err("EVP_DigestInit_ex failed".to_string());
    }
    if !data.is_empty() && unsafe { EVP_DigestUpdate(ctx, data.as_ptr().cast(), data.len()) } != 1 {
        return Err("EVP_DigestUpdate failed".to_string());
    }
    let mut digest = [0u8; 32];
    let mut out_len: c_uint = 0;
    if unsafe { EVP_DigestFinal_ex(ctx, digest.as_mut_ptr(), &mut out_len) } != 1 {
        return Err("EVP_DigestFinal_ex failed".to_string());
    }
    if out_len as usize != digest.len() {
        return Err("Unexpected SHA-256 digest length".to_string());
    }
    Ok(hex_encode(&digest))
}

pub fn sha256_file_handle(file: &mut File, label: &Path) -> Result<(String, u64), String> {
    let md = unsafe { EVP_sha256() };
    if md.is_null() {
        return Err("EVP_sha256 returned null".to_string());
    }
    let ctx = unsafe { EVP_MD_CTX_new() };
    if ctx.is_null() {
        return Err("EVP_MD_CTX_new failed".to_string());
    }
    let _guard = MdCtxGuard(ctx);
    if unsafe { EVP_DigestInit_ex(ctx, md, ptr::null_mut()) } != 1 {
        return Err("EVP_DigestInit_ex failed".to_string());
    }
    let mut buf = vec![0u8; 64 * 1024];
    let mut total = 0u64;
    loop {
        let n = file
            .read(&mut buf)
            .map_err(|e| format!("read {} failed: {e}", label.display()))?;
        if n == 0 {
            break;
        }
        total = total.saturating_add(n as u64);
        if unsafe { EVP_DigestUpdate(ctx, buf.as_ptr().cast(), n) } != 1 {
            zeroize_bytes(&mut buf);
            return Err("EVP_DigestUpdate failed".to_string());
        }
    }
    zeroize_bytes(&mut buf);
    let mut digest = [0u8; 32];
    let mut out_len: c_uint = 0;
    if unsafe { EVP_DigestFinal_ex(ctx, digest.as_mut_ptr(), &mut out_len) } != 1 {
        return Err("EVP_DigestFinal_ex failed".to_string());
    }
    if out_len as usize != digest.len() {
        return Err("Unexpected SHA-256 digest length".to_string());
    }
    Ok((hex_encode(&digest), total))
}

pub fn sha256_file(path: &Path) -> Result<(String, u64), String> {
    let mut file = open_nofollow_read(path)?;
    sha256_file_handle(&mut file, path)
}

pub fn derive_key_pbkdf2(
    passphrase: &str,
    salt: &[u8; SALT_LEN],
    iterations: i32,
) -> Result<ZeroizingKey, String> {
    if passphrase.is_empty() {
        return Err("Passphrase cannot be empty for encrypted backups".to_string());
    }
    if iterations < 100_000 {
        return Err("Refusing weak PBKDF2 iteration count".to_string());
    }
    let md = unsafe { EVP_sha256() };
    if md.is_null() {
        return Err("EVP_sha256 returned null".to_string());
    }
    let pass_bytes = passphrase.as_bytes();
    let pass_len =
        c_int::try_from(pass_bytes.len()).map_err(|_| "Passphrase too long".to_string())?;
    let mut key = ZeroizingKey([0u8; KEY_LEN]);
    let ok = unsafe {
        PKCS5_PBKDF2_HMAC(
            pass_bytes.as_ptr().cast(),
            pass_len,
            salt.as_ptr(),
            SALT_LEN as c_int,
            iterations,
            md,
            KEY_LEN as c_int,
            key.0.as_mut_ptr(),
        )
    };
    if ok == 1 {
        Ok(key)
    } else {
        Err("OpenSSL PKCS5_PBKDF2_HMAC failed".to_string())
    }
}

pub fn aead_encrypt_chunk(
    key: &ZeroizingKey,
    iv: &[u8; IV_LEN],
    aad: &[u8],
    plaintext: &[u8],
) -> Result<(Vec<u8>, [u8; TAG_LEN]), String> {
    let cipher = unsafe { EVP_aes_256_gcm() };
    if cipher.is_null() {
        return Err("EVP_aes_256_gcm returned null".to_string());
    }
    let ctx = unsafe { EVP_CIPHER_CTX_new() };
    if ctx.is_null() {
        return Err("EVP_CIPHER_CTX_new failed".to_string());
    }
    let _guard = CipherCtxGuard(ctx);

    if unsafe { EVP_EncryptInit_ex(ctx, cipher, ptr::null_mut(), ptr::null(), ptr::null()) } != 1 {
        return Err("EVP_EncryptInit_ex failed".to_string());
    }
    if unsafe {
        EVP_CIPHER_CTX_ctrl(
            ctx,
            EVP_CTRL_AEAD_SET_IVLEN,
            IV_LEN as c_int,
            ptr::null_mut(),
        )
    } != 1
    {
        return Err("EVP_CTRL_AEAD_SET_IVLEN failed".to_string());
    }
    if unsafe {
        EVP_EncryptInit_ex(
            ctx,
            ptr::null(),
            ptr::null_mut(),
            key.0.as_ptr(),
            iv.as_ptr(),
        )
    } != 1
    {
        return Err("EVP_EncryptInit_ex key/iv failed".to_string());
    }

    let mut outl: c_int = 0;
    if !aad.is_empty() {
        let aad_len = c_int::try_from(aad.len()).map_err(|_| "AAD overflow".to_string())?;
        if unsafe { EVP_EncryptUpdate(ctx, ptr::null_mut(), &mut outl, aad.as_ptr(), aad_len) } != 1
        {
            return Err("EVP_EncryptUpdate AAD failed".to_string());
        }
    }

    let mut ciphertext = vec![0u8; plaintext.len() + 16];
    let mut written = 0usize;
    if !plaintext.is_empty() {
        let in_len = c_int::try_from(plaintext.len()).map_err(|_| "chunk overflow".to_string())?;
        if unsafe {
            EVP_EncryptUpdate(
                ctx,
                ciphertext.as_mut_ptr(),
                &mut outl,
                plaintext.as_ptr(),
                in_len,
            )
        } != 1
        {
            return Err("EVP_EncryptUpdate payload failed".to_string());
        }
        written +=
            usize::try_from(outl).map_err(|_| "OpenSSL negative output length".to_string())?;
    }

    let mut fin_len: c_int = 0;
    if unsafe { EVP_EncryptFinal_ex(ctx, ciphertext[written..].as_mut_ptr(), &mut fin_len) } != 1 {
        return Err("EVP_EncryptFinal_ex failed".to_string());
    }
    written +=
        usize::try_from(fin_len).map_err(|_| "OpenSSL negative final output length".to_string())?;
    ciphertext.truncate(written);

    let mut tag = [0u8; TAG_LEN];
    if unsafe {
        EVP_CIPHER_CTX_ctrl(
            ctx,
            EVP_CTRL_AEAD_GET_TAG,
            TAG_LEN as c_int,
            tag.as_mut_ptr().cast(),
        )
    } != 1
    {
        return Err("EVP_CTRL_AEAD_GET_TAG failed".to_string());
    }

    Ok((ciphertext, tag))
}

pub fn aead_decrypt_chunk(
    key: &ZeroizingKey,
    iv: &[u8; IV_LEN],
    aad: &[u8],
    ciphertext: &[u8],
    tag: &[u8; TAG_LEN],
) -> Result<Vec<u8>, String> {
    let cipher = unsafe { EVP_aes_256_gcm() };
    if cipher.is_null() {
        return Err("EVP_aes_256_gcm returned null".to_string());
    }
    let ctx = unsafe { EVP_CIPHER_CTX_new() };
    if ctx.is_null() {
        return Err("EVP_CIPHER_CTX_new failed".to_string());
    }
    let _guard = CipherCtxGuard(ctx);

    if unsafe { EVP_DecryptInit_ex(ctx, cipher, ptr::null_mut(), ptr::null(), ptr::null()) } != 1 {
        return Err("EVP_DecryptInit_ex failed".to_string());
    }
    if unsafe {
        EVP_CIPHER_CTX_ctrl(
            ctx,
            EVP_CTRL_AEAD_SET_IVLEN,
            IV_LEN as c_int,
            ptr::null_mut(),
        )
    } != 1
    {
        return Err("EVP_CTRL_AEAD_SET_IVLEN failed".to_string());
    }
    if unsafe {
        EVP_DecryptInit_ex(
            ctx,
            ptr::null(),
            ptr::null_mut(),
            key.0.as_ptr(),
            iv.as_ptr(),
        )
    } != 1
    {
        return Err("EVP_DecryptInit_ex key/iv failed".to_string());
    }

    let mut outl: c_int = 0;
    if !aad.is_empty() {
        let aad_len = c_int::try_from(aad.len()).map_err(|_| "AAD overflow".to_string())?;
        if unsafe { EVP_DecryptUpdate(ctx, ptr::null_mut(), &mut outl, aad.as_ptr(), aad_len) } != 1
        {
            return Err("EVP_DecryptUpdate AAD failed".to_string());
        }
    }

    let mut plaintext = vec![0u8; ciphertext.len() + 16];
    let mut written = 0usize;
    if !ciphertext.is_empty() {
        let in_len =
            c_int::try_from(ciphertext.len()).map_err(|_| "ciphertext overflow".to_string())?;
        if unsafe {
            EVP_DecryptUpdate(
                ctx,
                plaintext.as_mut_ptr(),
                &mut outl,
                ciphertext.as_ptr(),
                in_len,
            )
        } != 1
        {
            zeroize_bytes(&mut plaintext);
            return Err("EVP_DecryptUpdate failed".to_string());
        }
        let chunk_out = match usize::try_from(outl) {
            Ok(v) => v,
            Err(_) => {
                zeroize_bytes(&mut plaintext);
                return Err("OpenSSL negative decrypt length".to_string());
            }
        };
        written += chunk_out;
    }

    let mut tag_copy = *tag;
    if unsafe {
        EVP_CIPHER_CTX_ctrl(
            ctx,
            EVP_CTRL_AEAD_SET_TAG,
            TAG_LEN as c_int,
            tag_copy.as_mut_ptr().cast(),
        )
    } != 1
    {
        zeroize_bytes(&mut plaintext);
        return Err("EVP_CTRL_AEAD_SET_TAG failed".to_string());
    }

    let mut fin_len: c_int = 0;
    if unsafe { EVP_DecryptFinal_ex(ctx, plaintext[written..].as_mut_ptr(), &mut fin_len) } != 1 {
        zeroize_bytes(&mut plaintext);
        return Err("Authentication failed: wrong passphrase or tampered backup data".to_string());
    }
    let fin_out = match usize::try_from(fin_len) {
        Ok(v) => v,
        Err(_) => {
            zeroize_bytes(&mut plaintext);
            return Err("OpenSSL negative decrypt final length".to_string());
        }
    };
    written += fin_out;
    plaintext.truncate(written);
    Ok(plaintext)
}

fn build_chunk_aad(context_tag: &[u8], chunk_index: u64, is_final: u8, pt_len: u32) -> Vec<u8> {
    let mut aad = Vec::with_capacity(context_tag.len() + 13);
    aad.extend_from_slice(context_tag);
    aad.extend_from_slice(&chunk_index.to_le_bytes());
    aad.push(is_final);
    aad.extend_from_slice(&pt_len.to_le_bytes());
    aad
}

/// Streams an already-opened `reader` into an encrypted `NVBK1` blob inside verified `blob_dir_fd`
/// using `O_CREAT | O_EXCL | O_NOFOLLOW` temp creation, `sync_all`, non-overwriting `linkat`, and `sync_dir`.
#[allow(clippy::too_many_arguments)]
pub fn encrypt_file_handle_into_dir(
    reader: &mut File,
    label: &Path,
    blob_dir_fd: &DirFd,
    blob_filename: &str,
    key: &ZeroizingKey,
    salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<(String, u64), String> {
    let mut rnd = [0u8; 4];
    random_bytes(&mut rnd)?;
    let tmp_name = format!(".tmp-{}-{}", std::process::id(), hex_encode(&rnd));
    let mut writer = blob_dir_fd.open_file_create_excl(&tmp_name, 0o600)?;

    let res = stream_encrypt_to_writer(reader, label, &mut writer, key, salt, context_tag);
    drop(writer);
    match res {
        Ok(tuple) => match blob_dir_fd.link_file_here(&tmp_name, blob_filename) {
            Ok(LinkOutcome::Created) | Ok(LinkOutcome::AlreadyExists) => {
                let _ = blob_dir_fd.unlink_file(&tmp_name);
                blob_dir_fd.sync_dir()?;
                Ok(tuple)
            }
            Err(e) => {
                let _ = blob_dir_fd.unlink_file(&tmp_name);
                Err(e)
            }
        },
        Err(e) => {
            let _ = blob_dir_fd.unlink_file(&tmp_name);
            Err(e)
        }
    }
}

fn stream_encrypt_to_writer(
    reader: &mut File,
    label: &Path,
    writer: &mut File,
    key: &ZeroizingKey,
    salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<(String, u64), String> {
    writer
        .write_all(MAGIC_BLOB)
        .and_then(|_| writer.write_all(salt))
        .map_err(|e| format!("write blob header failed: {e}"))?;

    let md = unsafe { EVP_sha256() };
    if md.is_null() {
        return Err("EVP_sha256 returned null".to_string());
    }
    let sha_ctx = unsafe { EVP_MD_CTX_new() };
    if sha_ctx.is_null() {
        return Err("EVP_MD_CTX_new failed".to_string());
    }
    let _sha_guard = MdCtxGuard(sha_ctx);
    if unsafe { EVP_DigestInit_ex(sha_ctx, md, ptr::null_mut()) } != 1 {
        return Err("EVP_DigestInit_ex failed".to_string());
    }

    let mut buf = vec![0u8; STREAM_CHUNK_SIZE];
    let mut chunk_index = 0u64;
    let mut total_bytes = 0u64;

    loop {
        let mut filled = 0usize;
        while filled < STREAM_CHUNK_SIZE {
            let n = reader
                .read(&mut buf[filled..])
                .map_err(|e| format!("read source {} failed: {e}", label.display()))?;
            if n == 0 {
                break;
            }
            filled += n;
        }
        let is_final = if filled < STREAM_CHUNK_SIZE { 1u8 } else { 0u8 };
        if filled > 0 {
            total_bytes = total_bytes.saturating_add(filled as u64);
            if unsafe { EVP_DigestUpdate(sha_ctx, buf.as_ptr().cast(), filled) } != 1 {
                zeroize_bytes(&mut buf);
                return Err("EVP_DigestUpdate failed".to_string());
            }
        }

        let mut iv = [0u8; IV_LEN];
        random_bytes(&mut iv)?;
        let pt_len = u32::try_from(filled).map_err(|_| "chunk length overflow".to_string())?;
        let aad = build_chunk_aad(context_tag, chunk_index, is_final, pt_len);
        let (ct, tag) = aead_encrypt_chunk(key, &iv, &aad, &buf[..filled])?;
        let ct_len_u32 =
            u32::try_from(ct.len()).map_err(|_| "ciphertext length overflow".to_string())?;

        writer
            .write_all(&[is_final])
            .and_then(|_| writer.write_all(&iv))
            .and_then(|_| writer.write_all(&ct_len_u32.to_le_bytes()))
            .and_then(|_| writer.write_all(&ct))
            .and_then(|_| writer.write_all(&tag))
            .map_err(|e| format!("write encrypted chunk failed: {e}"))?;

        chunk_index += 1;
        if is_final == 1 {
            break;
        }
    }
    zeroize_bytes(&mut buf);

    writer
        .sync_all()
        .map_err(|e| format!("sync encrypted blob failed: {e}"))?;

    let mut digest = [0u8; 32];
    let mut out_len: c_uint = 0;
    if unsafe { EVP_DigestFinal_ex(sha_ctx, digest.as_mut_ptr(), &mut out_len) } != 1 {
        return Err("EVP_DigestFinal_ex failed".to_string());
    }
    if out_len as usize != digest.len() {
        return Err("Unexpected SHA-256 digest length".to_string());
    }
    Ok((hex_encode(&digest), total_bytes))
}

/// Streams an already-opened `reader` into chunked AEAD `NVBK1` format at `dst`.
pub fn encrypt_file_handle_streaming(
    reader: &mut File,
    label: &Path,
    dst: &Path,
    key: &ZeroizingKey,
    salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<(String, u64), String> {
    let parent = dst
        .parent()
        .ok_or_else(|| format!("Invalid blob target path: {}", dst.display()))?;
    let fname = dst
        .file_name()
        .and_then(|s| s.to_str())
        .ok_or_else(|| format!("Invalid blob filename: {}", dst.display()))?;
    let dir_fd = DirFd::open_root(parent)?;
    encrypt_file_handle_into_dir(reader, label, &dir_fd, fname, key, salt, context_tag)
}

pub fn encrypt_file_streaming(
    src: &Path,
    dst: &Path,
    key: &ZeroizingKey,
    salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<(String, u64), String> {
    let mut reader = open_nofollow_read(src)?;
    encrypt_file_handle_streaming(&mut reader, src, dst, key, salt, context_tag)
}

/// Streams an already-opened `NVBK1` `reader` handle into optional `dst`, verifying GCM tags,
/// final chunk marker, and plaintext SHA-256.
pub fn decrypt_and_verify_handle(
    reader: &mut File,
    mut dst: Option<&mut File>,
    key: &ZeroizingKey,
    expected_salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<(String, u64), String> {
    let mut header = [0u8; 5 + SALT_LEN];
    reader
        .read_exact(&mut header)
        .map_err(|_| "Corrupt encrypted container: truncated header".to_string())?;
    if &header[..5] != MAGIC_BLOB {
        return Err("Corrupt encrypted container: invalid magic header".to_string());
    }
    if &header[5..] != expected_salt {
        return Err("Encrypted container salt mismatch (possible blob swap/tampering)".to_string());
    }

    let md = unsafe { EVP_sha256() };
    if md.is_null() {
        return Err("EVP_sha256 returned null".to_string());
    }
    let sha_ctx = unsafe { EVP_MD_CTX_new() };
    if sha_ctx.is_null() {
        return Err("EVP_MD_CTX_new failed".to_string());
    }
    let _sha_guard = MdCtxGuard(sha_ctx);
    if unsafe { EVP_DigestInit_ex(sha_ctx, md, ptr::null_mut()) } != 1 {
        return Err("EVP_DigestInit_ex failed".to_string());
    }

    let mut chunk_index = 0u64;
    let mut total_bytes = 0u64;
    let mut saw_final = false;

    loop {
        let mut flag = [0u8; 1];
        match reader.read_exact(&mut flag) {
            Ok(()) => {}
            Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => {
                if !saw_final {
                    return Err(
                        "Truncated encrypted stream: missing authenticated final chunk".to_string(),
                    );
                }
                break;
            }
            Err(e) => return Err(format!("read encrypted chunk flag failed: {e}")),
        }
        if saw_final {
            return Err("Tampered encrypted stream: trailing bytes after final chunk".to_string());
        }
        let is_final = flag[0];
        let mut iv = [0u8; IV_LEN];
        let mut len_buf = [0u8; 4];
        reader
            .read_exact(&mut iv)
            .and_then(|_| reader.read_exact(&mut len_buf))
            .map_err(|_| "Truncated encrypted chunk header".to_string())?;
        let ct_len = u32::from_le_bytes(len_buf) as usize;
        if ct_len > STREAM_CHUNK_SIZE + 64 {
            return Err("Invalid encrypted chunk size bound exceeded".to_string());
        }
        let mut ct = vec![0u8; ct_len];
        let mut tag = [0u8; TAG_LEN];
        reader
            .read_exact(&mut ct)
            .and_then(|_| reader.read_exact(&mut tag))
            .map_err(|_| "Truncated encrypted chunk payload/tag".to_string())?;

        let aad = build_chunk_aad(context_tag, chunk_index, is_final, ct_len as u32);
        let mut pt = aead_decrypt_chunk(key, &iv, &aad, &ct, &tag)?;
        total_bytes = total_bytes.saturating_add(pt.len() as u64);
        if !pt.is_empty() {
            if unsafe { EVP_DigestUpdate(sha_ctx, pt.as_ptr().cast(), pt.len()) } != 1 {
                zeroize_bytes(&mut pt);
                return Err("EVP_DigestUpdate failed".to_string());
            }
            if let Some(ref mut out_file) = dst {
                out_file
                    .write_all(&pt)
                    .map_err(|e| format!("write restored plaintext failed: {e}"))?;
            }
        }
        zeroize_bytes(&mut pt);
        chunk_index += 1;
        if is_final == 1 {
            saw_final = true;
        }
    }

    if !saw_final {
        return Err("Empty or truncated encrypted container".to_string());
    }
    let mut digest = [0u8; 32];
    let mut out_len: c_uint = 0;
    if unsafe { EVP_DigestFinal_ex(sha_ctx, digest.as_mut_ptr(), &mut out_len) } != 1 {
        return Err("EVP_DigestFinal_ex failed".to_string());
    }
    if out_len as usize != digest.len() {
        return Err("Unexpected SHA-256 digest length".to_string());
    }
    Ok((hex_encode(&digest), total_bytes))
}

/// Streams encrypted `NVBK1` file at `src` into optional `dst`.
pub fn decrypt_and_verify_file(
    src: &Path,
    dst: Option<&mut File>,
    key: &ZeroizingKey,
    expected_salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<(String, u64), String> {
    let mut reader = open_nofollow_read(src)?;
    decrypt_and_verify_handle(&mut reader, dst, key, expected_salt, context_tag)
}

pub fn encrypt_bytes_authenticated(
    plaintext: &[u8],
    key: &ZeroizingKey,
    salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<Vec<u8>, String> {
    let mut iv = [0u8; IV_LEN];
    random_bytes(&mut iv)?;
    let mut aad = Vec::with_capacity(context_tag.len() + SALT_LEN);
    aad.extend_from_slice(context_tag);
    aad.extend_from_slice(salt);
    let (ct, tag) = aead_encrypt_chunk(key, &iv, &aad, plaintext)?;
    let mut out = Vec::with_capacity(5 + SALT_LEN + IV_LEN + TAG_LEN + ct.len());
    out.extend_from_slice(MAGIC_BLOB);
    out.extend_from_slice(salt);
    out.extend_from_slice(&iv);
    out.extend_from_slice(&tag);
    out.extend_from_slice(&ct);
    Ok(out)
}

pub fn decrypt_bytes_authenticated(
    blob: &[u8],
    key: &ZeroizingKey,
    expected_salt: &[u8; SALT_LEN],
    context_tag: &[u8],
) -> Result<Vec<u8>, String> {
    let min_len = 5 + SALT_LEN + IV_LEN + TAG_LEN;
    if blob.len() < min_len || &blob[..5] != MAGIC_BLOB {
        return Err("Corrupt authenticated manifest container".to_string());
    }
    if &blob[5..5 + SALT_LEN] != expected_salt {
        return Err("Manifest salt mismatch".to_string());
    }
    let mut iv = [0u8; IV_LEN];
    iv.copy_from_slice(&blob[5 + SALT_LEN..5 + SALT_LEN + IV_LEN]);
    let mut tag = [0u8; TAG_LEN];
    tag.copy_from_slice(&blob[5 + SALT_LEN + IV_LEN..min_len]);
    let ct = &blob[min_len..];

    let mut aad = Vec::with_capacity(context_tag.len() + SALT_LEN);
    aad.extend_from_slice(context_tag);
    aad.extend_from_slice(expected_salt);
    aead_decrypt_chunk(key, &iv, &aad, ct, &tag)
}

pub fn crypto_backend_summary() -> String {
    "OpenSSL libcrypto (AES-256-GCM AEAD + PBKDF2-HMAC-SHA256 600k + SHA-256)".to_string()
}

/// Optional `org.freedesktop.secrets` lookup via `secret-tool` (passes zero args/secrets in ps).
pub fn secret_tool_available() -> bool {
    Command::new("secret-tool")
        .arg("--version")
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status()
        .map(|s| s.success())
        .unwrap_or(false)
}

pub fn store_passphrase_in_keyring(profile_id: &str, passphrase: &str) -> Result<(), String> {
    if profile_id.is_empty()
        || !profile_id
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.'))
    {
        return Err("Invalid keyring profile ID".to_string());
    }
    if passphrase.is_empty() {
        return Err("Cannot store empty passphrase".to_string());
    }
    let mut child = Command::new("secret-tool")
        .args([
            "store",
            "--label=Nova Backup Passphrase",
            "application",
            "nova-backup",
            "profile",
            profile_id,
        ])
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("secret-tool unavailable: {e}"))?;

    if let Some(mut stdin) = child.stdin.take() {
        stdin
            .write_all(passphrase.as_bytes())
            .map_err(|e| format!("write secret-tool stdin failed: {e}"))?;
    }
    let out = child
        .wait_with_output()
        .map_err(|e| format!("secret-tool wait failed: {e}"))?;
    if out.status.success() {
        Ok(())
    } else {
        Err(format!(
            "Keyring unavailable or locked: {}",
            String::from_utf8_lossy(&out.stderr).trim()
        ))
    }
}

pub fn lookup_passphrase_in_keyring(profile_id: &str) -> Result<String, String> {
    if profile_id.is_empty()
        || !profile_id
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.'))
    {
        return Err("Invalid keyring profile ID".to_string());
    }
    let out = Command::new("secret-tool")
        .args([
            "lookup",
            "application",
            "nova-backup",
            "profile",
            profile_id,
        ])
        .output()
        .map_err(|e| format!("secret-tool unavailable: {e}"))?;
    if out.status.success() {
        let secret = String::from_utf8_lossy(&out.stdout)
            .trim_end_matches(&['\n', '\r'][..])
            .to_string();
        if secret.is_empty() {
            Err("No passphrase stored for this profile in Secret Service keyring".to_string())
        } else {
            Ok(secret)
        }
    } else {
        Err("Keyring lookup unavailable or passphrase not stored".to_string())
    }
}

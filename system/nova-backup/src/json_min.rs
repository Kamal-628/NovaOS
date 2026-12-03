//! Bounded zero-dependency JSON parser and RFC 8259 string escaper for `nova-backup`.

use std::collections::BTreeMap;
use std::fmt::Write as _;
use std::ptr;

const MAX_JSON_DEPTH: usize = 32;

#[derive(Debug, Clone, PartialEq)]
pub enum JsonValue {
    Null,
    Bool(bool),
    Number(f64),
    String(String),
    Array(Vec<JsonValue>),
    Object(BTreeMap<String, JsonValue>),
}

impl JsonValue {
    pub fn as_str(&self) -> Option<&str> {
        match self {
            Self::String(s) => Some(s.as_str()),
            _ => None,
        }
    }

    pub fn as_bool(&self) -> Option<bool> {
        match self {
            Self::Bool(b) => Some(*b),
            _ => None,
        }
    }

    pub fn as_u64(&self) -> Option<u64> {
        match self {
            Self::Number(n) if *n >= 0.0 && n.is_finite() => Some(*n as u64),
            _ => None,
        }
    }

    pub fn as_i64(&self) -> Option<i64> {
        match self {
            Self::Number(n) if n.is_finite() => Some(*n as i64),
            _ => None,
        }
    }

    pub fn as_array(&self) -> Option<&[JsonValue]> {
        match self {
            Self::Array(arr) => Some(arr.as_slice()),
            _ => None,
        }
    }

    pub fn as_object(&self) -> Option<&BTreeMap<String, JsonValue>> {
        match self {
            Self::Object(obj) => Some(obj),
            _ => None,
        }
    }

    pub fn get(&self, key: &str) -> Option<&JsonValue> {
        self.as_object()?.get(key)
    }
}

/// Scrubs all string buffers inside a parsed `JsonValue` tree via volatile zero writes.
pub fn zeroize_json_value(val: &mut JsonValue) {
    match val {
        JsonValue::String(s) => {
            // SAFETY: replacing string bytes with 0x00 keeps valid UTF-8 before clearing.
            let bytes = unsafe { s.as_bytes_mut() };
            for b in bytes {
                unsafe {
                    ptr::write_volatile(b, 0);
                }
            }
            s.clear();
        }
        JsonValue::Array(arr) => {
            for item in arr.iter_mut() {
                zeroize_json_value(item);
            }
            arr.clear();
        }
        JsonValue::Object(obj) => {
            for v in obj.values_mut() {
                zeroize_json_value(v);
            }
            obj.clear();
        }
        JsonValue::Null | JsonValue::Bool(_) | JsonValue::Number(_) => {}
    }
}

pub fn parse_json(input: &str) -> Option<JsonValue> {
    let bytes = input.as_bytes();
    let mut pos = 0usize;
    let val = parse_val(bytes, &mut pos, 0)?;
    skip_ws(bytes, &mut pos);
    if pos == bytes.len() {
        Some(val)
    } else {
        None
    }
}

fn skip_ws(b: &[u8], pos: &mut usize) {
    while *pos < b.len() && matches!(b[*pos], b' ' | b'\t' | b'\n' | b'\r') {
        *pos += 1;
    }
}

fn parse_val(b: &[u8], pos: &mut usize, depth: usize) -> Option<JsonValue> {
    if depth >= MAX_JSON_DEPTH {
        return None;
    }
    skip_ws(b, pos);
    let ch = *b.get(*pos)?;
    match ch {
        b'n' => {
            if b.get(*pos..*pos + 4)? == b"null" {
                *pos += 4;
                Some(JsonValue::Null)
            } else {
                None
            }
        }
        b't' => {
            if b.get(*pos..*pos + 4)? == b"true" {
                *pos += 4;
                Some(JsonValue::Bool(true))
            } else {
                None
            }
        }
        b'f' => {
            if b.get(*pos..*pos + 5)? == b"false" {
                *pos += 5;
                Some(JsonValue::Bool(false))
            } else {
                None
            }
        }
        b'"' => parse_string(b, pos).map(JsonValue::String),
        b'[' => parse_array(b, pos, depth + 1).map(JsonValue::Array),
        b'{' => parse_object(b, pos, depth + 1).map(JsonValue::Object),
        b'-' | b'0'..=b'9' => parse_number(b, pos).map(JsonValue::Number),
        _ => None,
    }
}

fn parse_string(b: &[u8], pos: &mut usize) -> Option<String> {
    if *b.get(*pos)? != b'"' {
        return None;
    }
    *pos += 1;
    let mut out = String::new();
    while *pos < b.len() {
        let ch = b[*pos];
        if ch == b'"' {
            *pos += 1;
            return Some(out);
        }
        if ch == b'\\' {
            *pos += 1;
            let esc = *b.get(*pos)?;
            *pos += 1;
            match esc {
                b'"' => out.push('"'),
                b'\\' => out.push('\\'),
                b'/' => out.push('/'),
                b'b' => out.push('\x08'),
                b'f' => out.push('\x0c'),
                b'n' => out.push('\n'),
                b'r' => out.push('\r'),
                b't' => out.push('\t'),
                b'u' => {
                    let hex = std::str::from_utf8(b.get(*pos..*pos + 4)?).ok()?;
                    let code = u32::from_str_radix(hex, 16).ok()?;
                    *pos += 4;
                    if let Some(c) = char::from_u32(code) {
                        out.push(c);
                    }
                }
                _ => return None,
            }
        } else {
            let rest = std::str::from_utf8(&b[*pos..]).ok()?;
            let next_char = rest.chars().next()?;
            out.push(next_char);
            *pos += next_char.len_utf8();
        }
    }
    None
}

fn parse_number(b: &[u8], pos: &mut usize) -> Option<f64> {
    let start = *pos;
    if b.get(*pos) == Some(&b'-') {
        *pos += 1;
    }
    while *pos < b.len() && matches!(b[*pos], b'0'..=b'9' | b'.' | b'e' | b'E' | b'+' | b'-') {
        *pos += 1;
    }
    let slice = std::str::from_utf8(&b[start..*pos]).ok()?;
    slice.parse::<f64>().ok()
}

fn parse_array(b: &[u8], pos: &mut usize, depth: usize) -> Option<Vec<JsonValue>> {
    *pos += 1;
    let mut items = Vec::new();
    skip_ws(b, pos);
    if b.get(*pos) == Some(&b']') {
        *pos += 1;
        return Some(items);
    }
    loop {
        items.push(parse_val(b, pos, depth)?);
        skip_ws(b, pos);
        match *b.get(*pos)? {
            b',' => *pos += 1,
            b']' => {
                *pos += 1;
                return Some(items);
            }
            _ => return None,
        }
    }
}

fn parse_object(b: &[u8], pos: &mut usize, depth: usize) -> Option<BTreeMap<String, JsonValue>> {
    *pos += 1;
    let mut map = BTreeMap::new();
    skip_ws(b, pos);
    if b.get(*pos) == Some(&b'}') {
        *pos += 1;
        return Some(map);
    }
    loop {
        skip_ws(b, pos);
        let key = parse_string(b, pos)?;
        skip_ws(b, pos);
        if *b.get(*pos)? != b':' {
            return None;
        }
        *pos += 1;
        let val = parse_val(b, pos, depth)?;
        map.insert(key, val);
        skip_ws(b, pos);
        match *b.get(*pos)? {
            b',' => *pos += 1,
            b'}' => {
                *pos += 1;
                return Some(map);
            }
            _ => return None,
        }
    }
}

pub fn escape_json(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 8);
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => {
                let _ = write!(out, "\\u{:04x}", c as u32);
            }
            c => out.push(c),
        }
    }
    out
}

pub fn push_json_str_array(buf: &mut String, items: &[String]) {
    buf.push('[');
    for (idx, item) in items.iter().enumerate() {
        if idx > 0 {
            buf.push(',');
        }
        let _ = write!(buf, "\"{}\"", escape_json(item));
    }
    buf.push(']');
}

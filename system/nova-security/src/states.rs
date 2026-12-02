use std::fmt::Write as _;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CheckState {
    Enabled,
    Disabled,
    Warning,
    Unsupported,
    Unavailable,
    PermissionDenied,
}

impl CheckState {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Enabled => "Enabled",
            Self::Disabled => "Disabled",
            Self::Warning => "Warning",
            Self::Unsupported => "Unsupported",
            Self::Unavailable => "Unavailable",
            Self::PermissionDenied => "Permission denied",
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

//! Peer transfer and pairing validation for `nova-syncd` (`NovaDrop`).

pub fn is_valid_sas_code(code: &str) -> bool {
    code.len() == 6 && code.chars().all(|c| c.is_ascii_digit())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_six_digit_pairing_code() {
        assert!(is_valid_sas_code("482910"));
        assert!(!is_valid_sas_code("48291"));
        assert!(!is_valid_sas_code("48291a"));
    }
}

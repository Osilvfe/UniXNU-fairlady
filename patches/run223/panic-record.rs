// The first panic's payload and location, kept allocation-free for the FFI
// boundary. The previous hook still prints the full panic to stderr, so the
// log keeps its backtrace; this record survives `catch_unwind` and reaches the
// HUD even where that text is unreadable.

use std::fmt::Write as _;
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Mutex, Once};

/// The checkpoint published before the failing call, read back on failure.
pub static LAST_STAGE: AtomicU32 = AtomicU32::new(0);

const CAPACITY: usize = 160;

struct Record {
    length: usize,
    bytes: [u8; CAPACITY],
}

static RECORD: Mutex<Record> = Mutex::new(Record { length: 0, bytes: [0; CAPACITY] });

struct Fixed<'a> {
    bytes: &'a mut [u8],
    length: usize,
}

impl core::fmt::Write for Fixed<'_> {
    fn write_str(&mut self, text: &str) -> core::fmt::Result {
        for &byte in text.as_bytes() {
            if self.length == self.bytes.len() {
                break;
            }
            self.bytes[self.length] = if (32..127).contains(&byte) { byte } else { b'?' };
            self.length += 1;
        }
        Ok(())
    }
}

/// Publishes the checkpoint a later panic reports as its last one.
pub fn checkpoint_stage(stage: u32) {
    LAST_STAGE.store(stage, Ordering::Relaxed);
}

/// Installs the recording hook once, in front of whatever hook was there.
pub fn install() {
    static ONCE: Once = Once::new();
    ONCE.call_once(|| {
        let previous = std::panic::take_hook();
        std::panic::set_hook(Box::new(move |info| {
            record(info);
            previous(info);
        }));
    });
}

fn record(info: &std::panic::PanicHookInfo<'_>) {
    let mut entry = match RECORD.lock() {
        Ok(guard) => guard,
        Err(poisoned) => poisoned.into_inner(),
    };
    if entry.length != 0 {
        return;
    }
    let mut fixed = Fixed { bytes: &mut entry.bytes, length: 0 };
    let payload = info.payload();
    let _ = if let Some(text) = payload.downcast_ref::<&str>() {
        write!(fixed, "{text}")
    } else if let Some(text) = payload.downcast_ref::<String>() {
        write!(fixed, "{text}")
    } else {
        write!(fixed, "<panic>")
    };
    if let Some(location) = info.location() {
        let file = location.file();
        let base = file.rsplit('/').next().unwrap_or(file);
        let _ = write!(fixed, " @{base}:{}", location.line());
    }
    entry.length = fixed.length;
}

/// `"<payload> @<file>:<line> m=<last checkpoint>"`, empty before any panic.
pub fn summary() -> Option<String> {
    let entry = match RECORD.lock() {
        Ok(guard) => guard,
        Err(poisoned) => poisoned.into_inner(),
    };
    if entry.length == 0 {
        return None;
    }
    let payload = String::from_utf8_lossy(&entry.bytes[..entry.length]);
    Some(format!("{payload} m={:x}", LAST_STAGE.load(Ordering::Relaxed)))
}

/// `"<payload> @<file>:<line> m=<last checkpoint>"`, empty before any panic.
pub fn text() -> String {
    let entry = match RECORD.lock() {
        Ok(guard) => guard,
        Err(poisoned) => poisoned.into_inner(),
    };
    const EMPTY: [u8; 0] = [];
    let bytes = if entry.length == 0 { &EMPTY[..] } else { &entry.bytes[..entry.length] };
    let payload = String::from_utf8_lossy(bytes);
    if payload.is_empty() {
        return String::from("panic");
    }
    format!("{payload} m={:x}", LAST_STAGE.load(Ordering::Relaxed))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn records_the_first_panic_with_its_location_and_last_stage() {
        install();
        checkpoint_stage(0x65ac);
        let caught = std::panic::catch_unwind(|| panic!("scale buffer missing {}", 7));
        assert!(caught.is_err());
        let first = text();
        assert!(first.contains("scale buffer missing 7"), "{first}");
        assert!(first.contains("panic-record.rs:"), "{first}");
        assert!(first.ends_with(" m=65ac"), "{first}");
        let _ = std::panic::catch_unwind(|| panic!("second panic must not win"));
        assert!(text().contains("scale buffer missing 7"), "{}", text());
        assert!(first.len() < 200, "{}", first.len());
    }

    #[test]
    fn truncates_a_long_payload_to_the_fixed_buffer() {
        install();
        checkpoint_stage(0x6501);
        let long = "y".repeat(500);
        let _ = std::panic::catch_unwind(|| panic!("{long}"));
        let recorded = text();
        assert!(recorded.len() <= CAPACITY + 16, "{}", recorded.len());
        assert!(recorded.ends_with(" m=6501"), "{recorded}");
        assert!(recorded.bytes().all(|byte| byte.is_ascii()));
    }
}

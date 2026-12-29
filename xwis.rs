use std::ffi::{c_char, CString};
use std::fmt::Write;
use std::slice;

struct Input<'a>(&'a [u8]);

impl Input<'_> {
    fn take(&mut self, token: &[u8]) -> bool {
        self.0 = self.0.trim_ascii_start();
        if let Some(rest) = self.0.strip_prefix(token) {
            self.0 = rest;
            true
        } else {
            false
        }
    }

    fn number(&mut self) -> Option<i64> {
        self.0 = self.0.trim_ascii_start();
        let len = self.0.iter().take_while(|b| b.is_ascii_digit()).count();
        let (digits, rest) = self.0.split_at(len);
        self.0 = rest;
        std::str::from_utf8(digits).ok()?.parse().ok()
    }

    fn string(&mut self) -> Option<Vec<u8>> {
        let mut bytes = Vec::new();
        while let Some((&b, rest)) = self.0.split_first() {
            self.0 = rest;
            match b {
                b'\'' => return Some(bytes),
                b'\\' => {
                    let (&escape, tail) = rest.split_first()?;
                    self.0 = tail;
                    match escape {
                        b'x' | b'u' => {
                            let len = if escape == b'x' { 2 } else { 4 };
                            let digits = std::str::from_utf8(tail.get(..len)?).ok()?;
                            let value = u16::from_str_radix(digits, 16).ok()?;
                            if value <= 255 {
                                bytes.push(value as u8);
                            } else {
                                let ch = char::from_u32(value.into())?;
                                bytes.extend_from_slice(ch.encode_utf8(&mut [0; 4]).as_bytes());
                            }
                            self.0 = &tail[len..];
                        }
                        b'n' => bytes.push(b'\n'),
                        b'r' => bytes.push(b'\r'),
                        b't' => bytes.push(b'\t'),
                        b'0' => bytes.push(0),
                        b'b' => bytes.push(8),
                        b'f' => bytes.push(12),
                        b'v' => bytes.push(11),
                        _ => bytes.push(escape),
                    }
                }
                _ => bytes.push(b),
            }
        }
        None
    }

    fn array<const N: usize>(&mut self) -> Option<Vec<[Vec<u8>; N]>> {
        self.take(b"new Array(").then_some(())?;
        let mut rows = Vec::new();
        loop {
            let mut row = [const { Vec::new() }; N];
            for (i, cell) in row.iter_mut().enumerate() {
                if self.take(b"'") {
                    *cell = self.string()?;
                } else {
                    let negative = self.take(b"-");
                    let n = self.number()?;
                    if i == 0 && n == 0 && self.take(b")") {
                        return Some(rows);
                    }
                    if n != 0 || (N == 8 && matches!(i, 0 | 2..=4)) {
                        *cell = (if negative { -n } else { n }).to_string().into_bytes();
                    }
                }
                self.take(b",").then_some(())?;
            }
            rows.push(row);
        }
    }
}

fn clean(s: &[u8]) -> String {
    String::from_utf8_lossy(s).chars().filter(|c| !c.is_control()).collect()
}

fn unpack_topic(topic: &[u8]) -> Option<[u8; 69]> {
    // The three version bytes precede 78 marked groups and one optional six-bit tail.
    let packed = topic.get(7..)?;
    if !matches!(packed.len(), 78 | 79)
        || packed[..78].iter().any(|b| b & 0x80 == 0)
        || packed.get(78).is_some_and(|b| *b > 0x3f)
    {
        return None;
    }
    let mut record = [0u8; 69];
    for (i, &group) in packed.iter().enumerate() {
        let bit = i * 7;
        let value = u16::from(group & 0x7f) << (bit % 8);
        record[bit / 8] |= value as u8;
        if let Some(next) = record.get_mut(bit / 8 + 1) {
            *next |= (value >> 8) as u8;
        }
    }
    if record[1] != 0xff || record[0] >> 4 > 2 || record[3] > record[4] {
        return None;
    }
    for text in [&record[11..20], &record[20..35]] {
        if text.iter().take_while(|&&b| b != 0).any(u8::is_ascii_control) {
            return None;
        }
    }
    Some(record)
}

fn host(channel: &str) -> Option<&str> {
    channel.strip_prefix('#')?.strip_suffix("'s_game").filter(|s| !s.is_empty())
}

// Return tab-separated rows only after both arrays and the timestamp are complete.
fn parse(page: &[u8]) -> Option<String> {
    let start = page.windows(4).position(|w| w == b"p16(")? + 4;
    let mut input = Input(&page[start..]);
    let games = input.array::<3>()?;
    input.take(b",").then_some(())?;
    let players = input.array::<8>()?;
    input.take(b",").then_some(())?;
    input.number()?;
    input.take(b")").then_some(())?;

    let mut result = String::new();
    for [channel, topic, sku] in games {
        if matches!(sku.as_slice(), b"16" | b"37") {
            let sku = clean(&sku);
            let channel = clean(&channel);
            let owner = host(&channel).unwrap_or_default();
            write!(result, "G\t{channel}\t{owner}\t").ok()?;
            if topic.starts_with(b"G1P3") || topic.starts_with(b"g1P3") {
                if let Some(record) = unpack_topic(&topic) {
                    // Keep the binary record out of the delimiters of the Qt text interface.
                    write!(result, "\t{sku}\t").ok()?;
                    for byte in record {
                        write!(result, "{byte:02x}").ok()?;
                    }
                    write!(result, "\t{}\t{:02X}{:02X}{:02X}",
                           topic[0] as char, topic[6], topic[5], topic[4]).ok()?;
                } else {
                    write!(result, "\t{sku}\tinvalid").ok()?;
                }
            } else {
                write!(result, "{}\t{sku}", clean(&topic)).ok()?;
            }
            result.push('\n');
        }
    }
    for [rank, name, wins, losses, points, clan, channel, sku] in players {
        if matches!(sku.as_slice(), b"16" | b"37") {
            let sku = clean(&sku);
            let name = clean(&name);
            if name.trim().is_empty() {
                return None;
            }
            let channel = clean(&channel);
            let role = if host(&channel).is_some_and(|h| h.eq_ignore_ascii_case(&name)) {
                "H"
            } else {
                "P"
            };
            result.push_str(&format!(
                "{role}\t{name}\t{channel}\t{}\t{}\t{}\t{}\t{}\t{sku}\n",
                clean(&rank), clean(&wins), clean(&losses), clean(&points), clean(&clan)
            ));
        }
    }
    Some(result)
}

// Qt owns the input buffer. The returned string must be released with free_xwis.
#[no_mangle]
pub unsafe extern "C" fn parse_xwis(data: *const u8, len: usize) -> *mut c_char {
    parse(slice::from_raw_parts(data, len))
        .and_then(|s| CString::new(s).ok())
        .map_or(std::ptr::null_mut(), CString::into_raw)
}

#[no_mangle]
pub unsafe extern "C" fn free_xwis(data: *mut c_char) {
    drop(CString::from_raw(data));
}

#[test]
fn mixed_games_and_roles() {
    let data = b"p16(new Array('#O\\'Neil\\'s_game','G1P3\xfe',37,'#other',0,5,0),new Array(0,'o\\'neil',0,0,0,0,'#O\\'Neil\\'s_game',37,0,'A',0,0,0,0,0,16,0,'B',0,0,0,0,0,5,0),123)";
    assert_eq!(parse(data).unwrap(), concat!(
        "G\t#O'Neil's_game\tO'Neil\t\t37\tinvalid\n",
        "H\to'neil\t#O'Neil's_game\t0\t0\t0\t0\t\t37\n",
        "P\tA\t\t0\t0\t0\t0\t\t16\n"
    ));
}

#[test]
fn stats_and_text_fields() {
    let data = b"p16(new Array('#Arena','Duel',16,0),new Array(12,'Alice',10,2,-3,'Ab\tC','#Arena',16,0),1)";
    assert_eq!(parse(data).unwrap(), concat!(
        "G\t#Arena\t\tDuel\t16\n",
        "P\tAlice\t#Arena\t12\t10\t2\t-3\tAbC\t16\n"
    ));
}

#[test]
fn packed_and_escaped_topics() {
    let mut topic = b"g1P3\x9a\x03\x01".to_vec();
    let mut record = [0u8; 69];
    record[1] = 0xff;
    record[4] = 16;
    record[20..24].copy_from_slice(b"Game");
    record[63] = 0x20;
    for group in 0..78 {
        let mut byte = 0x80;
        for i in 0..7 {
            let bit = group * 7 + i;
            byte |= ((record[bit / 8] >> (bit % 8)) & 1) << i;
        }
        topic.push(byte);
    }
    assert_eq!(unpack_topic(&topic), Some(record));
    let mut page = br"p16(new Array('#A','g1P3\x9a\u0003\x01".to_vec();
    page.extend_from_slice(&topic[7..]);
    page.extend_from_slice(br"\0',37,0),new Array(0),1)");
    assert!(parse(&page).unwrap().ends_with("\tg\t01039A\n"));
    topic.push(0x27);
    record[68] |= 0x27 << 2;
    assert_eq!(unpack_topic(&topic), Some(record));
    assert!(unpack_topic(&topic[..84]).is_none());
    topic[12] &= 0x7f;
    assert!(unpack_topic(&topic).is_none());
}

#[test]
fn invalid_is_not_empty() {
    assert_eq!(parse(b"p16(new Array(0),new Array(0),1)"), Some(String::new()));
    for bad in [
        "p16(new Array(0),new Array(0),",
        "p16(new Array(0),new Array(0,'abc',0),1)",
        "p16(new Array(run(),0),new Array(0),1)",
        "p16(new Array('0'),new Array(0),1)",
    ] {
        assert!(parse(bad.as_bytes()).is_none());
    }
}

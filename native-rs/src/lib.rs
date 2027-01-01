//! Platform-independent building blocks for the experimental Rust viewer.
//! The wire layout is documented in `docs/PROTOCOL.md`.

pub const MAX_WIDTH: u32 = 3840;
pub const MAX_HEIGHT: u32 = 2160;
pub const MAX_PAYLOAD: u32 = 10_000_000;
pub const INPUT_SIZE: usize = 44;
pub const PACKET_SIZE: usize = 24;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Profile {
    Auto = 0,
    Extreme = 1,
    Balanced = 2,
    Efficient = 3,
}
impl Profile {
    pub fn from_wire(value: u32) -> Option<Self> {
        match value {
            0 => Some(Self::Auto),
            1 => Some(Self::Extreme),
            2 => Some(Self::Balanced),
            3 => Some(Self::Efficient),
            _ => None,
        }
    }
    pub fn label(self) -> &'static str {
        match self {
            Self::Auto => "Auto",
            Self::Extreme => "Performance (Extreme)",
            Self::Balanced => "Mid / Balanced",
            Self::Efficient => "Savings (Efficient)",
        }
    }
    pub fn next(self) -> Self {
        Self::from_wire((self as u32 + 1) % 4).unwrap()
    }
    pub fn select(self) -> Input {
        Input::new(11, self as i32, 0, "").unwrap()
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Input {
    pub kind: i32,
    pub a: i32,
    pub b: i32,
    pub key: [u8; 32],
}
impl Input {
    /// Text must fit with a terminating NUL, as expected by the server.
    pub fn new(kind: i32, a: i32, b: i32, text: &str) -> Result<Self, &'static str> {
        if text.len() >= 32 || text.as_bytes().contains(&0) {
            return Err("invalid input text");
        }
        let mut key = [0; 32];
        key[..text.len()].copy_from_slice(text.as_bytes());
        Ok(Self { kind, a, b, key })
    }
    pub fn encode(&self) -> [u8; INPUT_SIZE] {
        let mut out = [0; INPUT_SIZE];
        out[..4].copy_from_slice(&self.kind.to_le_bytes());
        out[4..8].copy_from_slice(&self.a.to_le_bytes());
        out[8..12].copy_from_slice(&self.b.to_le_bytes());
        out[12..].copy_from_slice(&self.key);
        out
    }
    pub fn decode(bytes: &[u8]) -> Result<Self, &'static str> {
        if bytes.len() != INPUT_SIZE {
            return Err("invalid input size");
        }
        let mut key = [0; 32];
        key.copy_from_slice(&bytes[12..]);
        Ok(Self {
            kind: i32::from_le_bytes(bytes[0..4].try_into().unwrap()),
            a: i32::from_le_bytes(bytes[4..8].try_into().unwrap()),
            b: i32::from_le_bytes(bytes[8..12].try_into().unwrap()),
            key,
        })
    }
}

pub fn viewport(width: u32, height: u32) -> (u32, u32) {
    (
        width.clamp(800, MAX_WIDTH) & !1,
        height.clamp(600, MAX_HEIGHT) & !1,
    )
}
pub fn handshake(width: u32, height: u32, dpi: u32, avc: bool, hevc: bool) -> Input {
    let (w, h) = viewport(width, height);
    let dpi = if (96..=192).contains(&dpi) { dpi } else { 96 };
    Input::new(
        7,
        w as i32,
        h as i32,
        &format!(
            "{dpi},frames{}{},rle,modes",
            if avc { ",avc" } else { "" },
            if hevc { ",hevc" } else { "" }
        ),
    )
    .expect("DPI and capabilities fit in input")
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Packet {
    pub kind: u32,
    pub bytes: u32,
    pub x: u32,
    pub y: u32,
    pub w: u32,
    pub h: u32,
}
impl Packet {
    pub fn decode(buf: &[u8]) -> Result<Self, &'static str> {
        if buf.len() != PACKET_SIZE {
            return Err("invalid packet header size");
        }
        let mut fields = [0; 6];
        for (field, bytes) in fields.iter_mut().zip(buf.as_chunks::<4>().0.iter()) {
            *field = u32::from_le_bytes(*bytes);
        }
        let p = Self {
            kind: fields[0],
            bytes: fields[1],
            x: fields[2],
            y: fields[3],
            w: fields[4],
            h: fields[5],
        };
        if p.bytes == 0 || p.bytes > MAX_PAYLOAD {
            return Err("invalid payload size");
        }
        Ok(p)
    }
    pub fn validate_region(&self, width: u32, height: u32) -> Result<(), &'static str> {
        if width > MAX_WIDTH
            || height > MAX_HEIGHT
            || self.w == 0
            || self.h == 0
            || self.x.checked_add(self.w).filter(|&v| v <= width).is_none()
            || self
                .y
                .checked_add(self.h)
                .filter(|&v| v <= height)
                .is_none()
        {
            return Err("invalid region");
        }
        Ok(())
    }
    pub fn timestamp(&self) -> u64 {
        (u64::from(self.y) << 32) | u64::from(self.x)
    }
    pub fn profile_status(&self) -> Option<(Profile, Profile, u32, u32)> {
        if self.kind != 11 || self.bytes != 1 {
            return None;
        }
        let requested = Profile::from_wire(self.x)?;
        let effective = Profile::from_wire(self.y)?;
        if effective == Profile::Auto {
            return None;
        }
        Some((requested, effective, self.w, self.h))
    }
}

/// Returns BGRA pixels. Validate every run before allocating or emitting pixels.
pub fn decode_rle(
    packet: Packet,
    payload: &[u8],
    width: u32,
    height: u32,
) -> Result<Vec<u8>, &'static str> {
    packet.validate_region(width, height)?;
    if packet.kind != 10
        || payload.len() != packet.bytes as usize
        || !payload.len().is_multiple_of(5)
    {
        return Err("invalid RLE payload");
    }
    let total = packet.w as usize * packet.h as usize;
    let mut count = 0usize;
    for run in payload.as_chunks::<5>().0.iter() {
        let n = u16::from_le_bytes([run[0], run[1]]) as usize;
        if n == 0 || n > total - count {
            return Err("invalid RLE run");
        }
        count += n;
    }
    if count != total {
        return Err("incomplete RLE region");
    }
    let mut out = Vec::with_capacity(total * 4);
    for run in payload.as_chunks::<5>().0.iter() {
        let n = u16::from_le_bytes([run[0], run[1]]) as usize;
        for _ in 0..n {
            out.extend_from_slice(&[run[2], run[3], run[4], 255]);
        }
    }
    Ok(out)
}

/// Maps Windows virtual-key values to the DOM-style codes used by the server.
pub fn key_code(vk: u32) -> Option<String> {
    match vk {
        0x41..=0x5a => Some(format!("Key{}", vk as u8 as char)),
        0x30..=0x39 => Some(format!("Digit{}", vk as u8 as char)),
        0x70..=0x7b => Some(format!("F{}", vk - 0x70 + 1)),
        _ => Some(
            match vk {
                0x0d => "Enter",
                0x20 => "Space",
                0x08 => "Backspace",
                0x1b => "Escape",
                0x09 => "Tab",
                0x2e => "Delete",
                0x24 => "Home",
                0x23 => "End",
                0x21 => "PageUp",
                0x22 => "PageDown",
                0x25 => "ArrowLeft",
                0x27 => "ArrowRight",
                0x26 => "ArrowUp",
                0x28 => "ArrowDown",
                0x11 => "ControlLeft",
                0x12 => "AltLeft",
                0x10 => "ShiftLeft",
                0x5b => "MetaLeft",
                0xba => "Semicolon",
                0xbf => "Slash",
                0xc0 => "Backquote",
                0xdb => "BracketLeft",
                0xdc => "Backslash",
                0xdd => "BracketRight",
                0xde => "Quote",
                0xbb => "Equal",
                0xbd => "Minus",
                0xbc => "Comma",
                0xbe => "Period",
                _ => return None,
            }
            .to_owned(),
        ),
    }
}

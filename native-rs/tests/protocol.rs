use rgbdesk_protocol::*;

fn packet(kind: u32, bytes: u32, x: u32, y: u32, w: u32, h: u32) -> Packet {
    Packet {
        kind,
        bytes,
        x,
        y,
        w,
        h,
    }
}
fn header(p: Packet) -> Vec<u8> {
    [p.kind, p.bytes, p.x, p.y, p.w, p.h]
        .iter()
        .flat_map(|n| n.to_le_bytes())
        .collect()
}

#[test]
fn input_wire_layout_and_round_trip() {
    let msg = Input::new(4, -2, 7, "KeyA").unwrap();
    let bytes = msg.encode();
    assert_eq!(&bytes[..12], &[4, 0, 0, 0, 254, 255, 255, 255, 7, 0, 0, 0]);
    assert_eq!(&bytes[12..17], b"KeyA\0");
    assert_eq!(Input::decode(&bytes).unwrap(), msg);
    assert!(Input::decode(&bytes[..43]).is_err());
    assert!(Input::new(4, 0, 0, &"x".repeat(32)).is_err());
    assert!(Input::new(4, 0, 0, "a\0b").is_err());
}

#[test]
fn packet_header_and_bounds() {
    let p = packet(10, 5, 3, 4, 2, 3);
    assert_eq!(Packet::decode(&header(p)).unwrap(), p);
    assert!(Packet::decode(&header(packet(1, 0, 0, 0, 1, 1))).is_err());
    assert!(Packet::decode(&header(packet(1, MAX_PAYLOAD + 1, 0, 0, 1, 1))).is_err());
    assert!(Packet::decode(&[0; 23]).is_err());
    assert!(p.validate_region(5, 7).is_ok());
    assert!(p.validate_region(4, 7).is_err());
    assert!(packet(1, 1, u32::MAX, 0, 2, 1)
        .validate_region(3840, 2160)
        .is_err());
}

#[test]
fn rle_validates_exact_total_before_decoding() {
    let p = packet(10, 10, 0, 0, 3, 1);
    assert_eq!(
        decode_rle(p, &[2, 0, 1, 2, 3, 1, 0, 4, 5, 6], 3, 1).unwrap(),
        vec![1, 2, 3, 255, 1, 2, 3, 255, 4, 5, 6, 255]
    );
    assert!(decode_rle(p, &[0, 0, 1, 2, 3, 3, 0, 4, 5, 6], 3, 1).is_err());
    assert!(decode_rle(p, &[3, 0, 1, 2, 3, 1, 0, 4, 5, 6], 3, 1).is_err());
    assert!(decode_rle(p, &[1, 0, 1, 2, 3, 1, 0, 4, 5, 6], 3, 1).is_err());
    assert!(decode_rle(p, &[1, 0, 1, 2, 3], 3, 1).is_err());
}

#[test]
fn profile_wire_values_and_status() {
    let profiles = [
        Profile::Auto,
        Profile::Extreme,
        Profile::Balanced,
        Profile::Efficient,
    ];
    for (n, profile) in profiles.iter().enumerate() {
        assert_eq!(Profile::from_wire(n as u32), Some(*profile));
        assert_eq!(profile.select().a, n as i32);
        assert_eq!(profile.next(), profiles[(n + 1) % 4]);
        assert!(!profile.label().is_empty());
    }
    assert_eq!(
        packet(11, 1, 0, 3, 30, 5000).profile_status(),
        Some((Profile::Auto, Profile::Efficient, 30, 5000))
    );
    assert!(packet(11, 1, 0, 0, 30, 5000).profile_status().is_none());
    assert!(Profile::from_wire(4).is_none());
}

#[test]
fn handshake_and_key_mapping() {
    let h = handshake(801, 10000, 144, true, true);
    assert_eq!((h.a, h.b), (800, 2160));
    assert_eq!(&h.key[..30], b"144,frames,avc,hevc,rle,modes\0");
    assert!(handshake(800, 600, u32::MAX, true, true)
        .key
        .starts_with(b"96,"));
    assert_eq!(key_code(0x41).as_deref(), Some("KeyA"));
    assert_eq!(key_code(0x39).as_deref(), Some("Digit9"));
    assert_eq!(key_code(0x7b).as_deref(), Some("F12"));
    assert_eq!(key_code(0x25).as_deref(), Some("ArrowLeft"));
    assert_eq!(key_code(0xff), None);
}

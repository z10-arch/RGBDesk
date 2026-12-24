# Native wire protocol

Experimental, single TCP connection over a private VPN. Linux and Windows use x86-64 little-endian fixed-width fields. No separate TLS layer currently exists. Authentication is a 32-character hexadecimal access key (32 bytes from the file, newline excluded). Server binds the selected VPN IP. After authentication the client sends an `Input` type 7 with width/height and a comma-separated capability string beginning with DPI. Negotiated capabilities currently include frames, avc, hevc, rle and modes.

`Packet` header is six little-endian uint32 fields (24 bytes): type, bytes, x, y, w, h. Exactly bytes payload bytes follow. `Input` is three int32 fields followed by 32 bytes of key/text (44 bytes).

## Server packets

| Type | Payload and header |
|---:|---|
| 1 | JPEG region at x,y of w×h |
| 2 | Lossless PNG region at x,y of w×h |
| 3 | 3840-byte stereo 48 kHz signed 16-bit PCM (20 ms), timestamp in x/y low/high halves |
| 4 | One-byte display acknowledgment; w/h are dimensions. Value 2 indicates live viewport resize support |
| 5 | One-byte frame marker; capture timestamp in x/y low/high halves |
| 6 | Annex-B H.264 access unit, w/h display dimensions |
| 9 | Annex-B HEVC access unit, w/h display dimensions |
| 10 | Lossless RGB runs. Each five-byte record is uint16 LE run count, then B,G,R. Runs traverse the region row-major, exact total w×h |
| 11 | One-byte profile status; x requested profile, y effective profile, w FPS cap, h target kbps |

## Client inputs

| Type | Meaning |
|---:|---|
| 1 | Absolute pointer position using a/b in display pixels |
| 2 | Mouse button index a, press/release b |
| 3 | Legacy wheel delta a/b |
| 4 | DOM-style key code in key, press/release a, modifier flags b |
| 5 | Release input state |
| 6 | Desktop quality toggle |
| 7 | Initial handshake; a/b dimensions, key contains DPI and capability string |
| 8 | Disable AVC/video decoder after failure |
| 9 | Request HEVC (a=1) or H.264 (a=0) |
| 10 | Disable HEVC on decoder failure |
| 11 | Select profile: Auto=0, Extreme=1, Balanced=2, Efficient=3 |
| 12 | Smooth relative scroll a/b |
| 13 | End smooth scroll sequence |
| 14 | Resize request a/b in physical pixels (even, bounded by 3840×2160); only when server acknowledges live resizing |

The server tracks desktop changes in 128-pixel regions, and a frame marker tells the new client to present. When exiting video, a complete lossless desktop reconstruction is transmitted. Status/control packets use the same connection; the server serializes message writes. Receiver bounds payload and coordinates. Authentication, transport isolation, maximum image sizes, version negotiation, connection lifetime and error behavior must be preserved when refining the protocol.

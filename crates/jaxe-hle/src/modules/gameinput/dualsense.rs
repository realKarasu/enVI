//! DualSense and DualSense Edge read straight from HID, USB or Bluetooth,
//! with no XInput wrapper running beside the title. Each pad gets two
//! handles: a reader thread blocks on the first, rumble and the light bar
//! go out through the second. A scan thread looks for new pads every
//! `RESCAN` and drops the ones that went away.
//!
//! `JAXE_DUALSENSE=0` turns this off (for a wrapper that already shows the
//! pad to XInput, so it is not seen twice).

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, PoisonError};
use std::time::Duration;

use super::{
    A, B, DOWN, LEFT, LEFT_SHOULDER, LEFT_STICK, MENU, PadState, RIGHT, RIGHT_SHOULDER, RIGHT_STICK, UP, VIEW, X,
    Y,
};

const VENDOR: u16 = 0x054C;
/// DualSense, DualSense Edge.
const PRODUCTS: [u16; 2] = [0x0CE6, 0x0DF2];
const RESCAN: Duration = Duration::from_secs(2);

/// Input report over USB (0x01, 64 bytes) and the full Bluetooth one (0x31,
/// 78 bytes, two bytes more in front). Over Bluetooth the pad sends a short
/// 0x01 report until feature report 0x05 has been read once.
const USB_INPUT: u8 = 0x01;
const BT_INPUT: u8 = 0x31;
const USB_OUTPUT: u8 = 0x02;
const BT_OUTPUT: u8 = 0x31;
const CALIBRATION: u8 = 0x05;

/// The output report's common part (Linux `hid-playstation`).
const COMMON: usize = 47;
const FLAG0_RUMBLE: u8 = 0x01 | 0x02; // compatible vibration, rumble instead of haptics
const FLAG1_LIGHTBAR: u8 = 0x04;
const FLAG1_PLAYER_LEDS: u8 = 0x10;
const FLAG2_LIGHTBAR_SETUP: u8 = 0x02;
const LIGHTBAR_SETUP_OUT: u8 = 0x02;

/// Whether pads are read here (`JAXE_DUALSENSE`, on unless `0`).
pub(super) fn enabled() -> bool {
    std::env::var("JAXE_DUALSENSE").map_or(true, |v| !matches!(v.trim(), "0" | "false" | "off" | "no"))
}

fn stick(v: u8) -> f32 {
    ((f32::from(v) - 128.0) / 127.0).clamp(-1.0, 1.0)
}

/// Buttons from the three button bytes (same order in every report).
fn buttons(b0: u8, b1: u8, b2: u8) -> u32 {
    let hat = match b0 & 0x0F {
        0 => UP,
        1 => UP | RIGHT,
        2 => RIGHT,
        3 => DOWN | RIGHT,
        4 => DOWN,
        5 => DOWN | LEFT,
        6 => LEFT,
        7 => UP | LEFT,
        _ => 0,
    };
    let bits: [(u8, u8, u32); 10] = [
        (0, 0x10, X),              // square
        (0, 0x20, A),              // cross
        (0, 0x40, B),              // circle
        (0, 0x80, Y),              // triangle
        (1, 0x01, LEFT_SHOULDER),  // L1
        (1, 0x02, RIGHT_SHOULDER), // R1
        (1, 0x10, VIEW),           // create
        (1, 0x20, MENU),           // options
        (1, 0x40, LEFT_STICK),     // L3
        (1, 0x80, RIGHT_STICK),    // R3
    ];
    let bytes = [b0, b1, b2];
    let mut all = bits.iter().filter(|(i, m, _)| bytes[*i as usize] & m != 0).fold(hat, |all, (_, _, b)| all | b);
    if b2 & 0x02 != 0 {
        all |= VIEW; // touch pad click: the map, as the View button
    }
    all
}

/// One input report as a pad; `None` for reports of other kinds.
pub(super) fn parse(report: &[u8], bluetooth: bool) -> Option<PadState> {
    // Sticks, triggers and buttons at their offsets inside `data`.
    let read = |data: &[u8], (lt, rt, b): (usize, usize, usize)| PadState {
        buttons: buttons(data[b], data[b + 1], data[b + 2]),
        left_trigger: f32::from(data[lt]) / 255.0,
        right_trigger: f32::from(data[rt]) / 255.0,
        left_x: stick(data[0]),
        left_y: -stick(data[1]),
        right_x: stick(data[2]),
        right_y: -stick(data[3]),
    };
    match *report.first()? {
        BT_INPUT if report.len() >= 12 => Some(read(&report[2..], (4, 5, 7))),
        USB_INPUT if !bluetooth && report.len() >= 11 => Some(read(&report[1..], (4, 5, 7))),
        USB_INPUT if bluetooth && report.len() >= 10 => Some(read(&report[1..], (7, 8, 4))),
        _ => None,
    }
}

/// CRC-32 (IEEE) that Bluetooth output reports end with.
fn crc32(parts: &[&[u8]]) -> u32 {
    let mut crc = !0u32;
    for byte in parts.iter().flat_map(|p| p.iter()) {
        crc ^= u32::from(*byte);
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xEDB8_8320 & (crc & 1).wrapping_neg());
        }
    }
    !crc
}

/// What the pad is told: motors and the light.
#[derive(Clone, Copy, PartialEq, Default)]
struct Output {
    low: u8,
    high: u8,
    /// Player lights and light bar colour, sent once.
    light: Option<(u8, [u8; 3])>,
}

/// An output report of `len` bytes (the device's output report length).
fn output(out: Output, bluetooth: bool, seq: u8, len: usize) -> Vec<u8> {
    let mut common = [0u8; COMMON];
    common[0] = FLAG0_RUMBLE;
    common[2] = out.high; // right motor: high frequency
    common[3] = out.low;
    if let Some((players, [r, g, b])) = out.light {
        common[1] = FLAG1_LIGHTBAR | FLAG1_PLAYER_LEDS;
        common[38] = FLAG2_LIGHTBAR_SETUP;
        common[41] = LIGHTBAR_SETUP_OUT;
        common[43] = players;
        common[44..47].copy_from_slice(&[r, g, b]);
    }
    if bluetooth {
        let mut report = vec![0u8; len.max(78)];
        report[0] = BT_OUTPUT;
        report[1] = (seq & 0x0F) << 4;
        report[2] = 0x10;
        report[3..3 + COMMON].copy_from_slice(&common);
        let crc = crc32(&[&[0xA2], &report[..74]]);
        report[74..78].copy_from_slice(&crc.to_le_bytes());
        report
    } else {
        let mut report = vec![0u8; len.max(1 + COMMON)];
        report[0] = USB_OUTPUT;
        report[1..1 + COMMON].copy_from_slice(&common);
        report
    }
}

/// Player lights for host slot `slot` (centre, then outward), the way the
/// console lights them.
fn player_lights(slot: usize) -> u8 {
    [0x04, 0x0A, 0x15, 0x1B][slot.min(3)]
}

#[cfg(windows)]
pub(super) use host::{Pad, Pads};

#[cfg(windows)]
mod host {
    use std::ffi::c_void;

    use windows_sys::Win32::Foundation::{CloseHandle, GENERIC_READ, GENERIC_WRITE, HANDLE, INVALID_HANDLE_VALUE};
    use windows_sys::Win32::Storage::FileSystem::{
        CreateFileW, FILE_SHARE_READ, FILE_SHARE_WRITE, OPEN_EXISTING, ReadFile, WriteFile,
    };
    use windows_sys::core::GUID;

    use super::*;

    const HID_INTERFACE: GUID = GUID::from_u128(0x4d1e55b2_f16f_11cf_88cb_001111000030);
    const CR_SUCCESS: u32 = 0;
    const CR_BUFFER_SMALL: u32 = 0x1A;
    const HIDP_STATUS_SUCCESS: i32 = 0x0011_0000;

    #[repr(C)]
    #[derive(Default)]
    struct Attributes {
        size: u32,
        vendor: u16,
        product: u16,
        version: u16,
    }

    #[repr(C)]
    #[derive(Default)]
    struct Caps {
        usage: u16,
        usage_page: u16,
        input_len: u16,
        output_len: u16,
        feature_len: u16,
        reserved: [u16; 17],
        counts: [u16; 10],
    }

    #[link(name = "hid", kind = "raw-dylib")]
    unsafe extern "system" {
        fn HidD_GetAttributes(device: HANDLE, attributes: *mut Attributes) -> u8;
        fn HidD_GetPreparsedData(device: HANDLE, data: *mut isize) -> u8;
        fn HidD_FreePreparsedData(data: isize) -> u8;
        fn HidD_GetFeature(device: HANDLE, buffer: *mut c_void, length: u32) -> u8;
        fn HidP_GetCaps(data: isize, caps: *mut Caps) -> i32;
    }

    #[link(name = "cfgmgr32", kind = "raw-dylib")]
    unsafe extern "system" {
        fn CM_Get_Device_Interface_List_SizeW(len: *mut u32, class: *const GUID, id: *const u16, flags: u32) -> u32;
        fn CM_Get_Device_Interface_ListW(
            class: *const GUID,
            id: *const u16,
            buffer: *mut u16,
            len: u32,
            flags: u32,
        ) -> u32;
    }

    /// An open device handle, closed on drop.
    struct Handle(HANDLE);
    // SAFETY: a kernel handle; used from one thread at a time (reader, or
    // the writer behind its mutex).
    unsafe impl Send for Handle {}
    unsafe impl Sync for Handle {}
    impl Drop for Handle {
        fn drop(&mut self) {
            // SAFETY: ours, opened by `open`.
            unsafe { CloseHandle(self.0) };
        }
    }

    fn open(path: &[u16], access: u32) -> Option<Handle> {
        // SAFETY: `path` ends with a NUL; plain open.
        let h = unsafe {
            CreateFileW(
                path.as_ptr(),
                access,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                std::ptr::null(),
                OPEN_EXISTING,
                0,
                std::ptr::null_mut(),
            )
        };
        (h != INVALID_HANDLE_VALUE && !h.is_null()).then_some(Handle(h))
    }

    /// HID interface paths present now, each with its NUL.
    fn hid_paths() -> Vec<Vec<u16>> {
        for _ in 0..4 {
            let mut len = 0u32;
            // SAFETY: queries into our locals.
            if unsafe { CM_Get_Device_Interface_List_SizeW(&mut len, &HID_INTERFACE, std::ptr::null(), 0) }
                != CR_SUCCESS
            {
                return Vec::new();
            }
            let mut list = vec![0u16; len as usize];
            // SAFETY: `list` holds `len` characters.
            let cr = unsafe {
                CM_Get_Device_Interface_ListW(&HID_INTERFACE, std::ptr::null(), list.as_mut_ptr(), len, 0)
            };
            if cr == CR_BUFFER_SMALL {
                continue; // a device arrived in between
            }
            if cr != CR_SUCCESS {
                return Vec::new();
            }
            return list
                .split(|&c| c == 0)
                .filter(|p| !p.is_empty())
                .map(|p| p.iter().copied().chain([0]).collect())
                .collect();
        }
        Vec::new()
    }

    /// One connected pad.
    pub struct Pad {
        path: Vec<u16>,
        bluetooth: bool,
        output_len: usize,
        state: Mutex<Option<PadState>>,
        alive: AtomicBool,
        writer: Mutex<Writer>,
    }

    struct Writer {
        handle: Handle,
        seq: u8,
        sent: Option<Output>,
        light: Option<(u8, [u8; 3])>,
    }

    impl Pad {
        pub fn alive(&self) -> bool {
            self.alive.load(Ordering::Acquire)
        }

        /// The last report, `None` before the first one.
        pub fn state(&self) -> Option<PadState> {
            *self.state.lock().unwrap_or_else(PoisonError::into_inner)
        }

        /// Motor speeds as XInput gives them.
        pub fn rumble(&self, low: u16, high: u16) {
            self.send(|out| {
                out.low = (low >> 8) as u8;
                out.high = (high >> 8) as u8;
            });
        }

        /// Lights the player lights for `slot` and the light bar.
        pub fn assign(&self, slot: usize) {
            self.writer.lock().unwrap_or_else(PoisonError::into_inner).light =
                Some((player_lights(slot), [0x10, 0x60, 0xFF]));
            self.send(|_| {});
        }

        fn send(&self, change: impl FnOnce(&mut Output)) {
            let mut w = self.writer.lock().unwrap_or_else(PoisonError::into_inner);
            let mut out = w.sent.unwrap_or_default();
            out.light = w.light.take();
            change(&mut out);
            if w.sent == Some(out) {
                return;
            }
            let report = output(out, self.bluetooth, w.seq, self.output_len);
            w.seq = w.seq.wrapping_add(1);
            let mut written = 0u32;
            // SAFETY: a full output report from our buffer, synchronous.
            let ok = unsafe {
                WriteFile(w.handle.0, report.as_ptr(), report.len() as u32, &mut written, std::ptr::null_mut())
            } != 0;
            // Once lit, the light stays: later reports leave it alone.
            w.sent = ok.then_some(Output { light: None, ..out });
        }
    }

    /// The pads found so far; the scan thread keeps the list.
    #[derive(Clone)]
    pub struct Pads(Arc<Mutex<Vec<Arc<Pad>>>>);

    impl Pads {
        pub fn start() -> Pads {
            let pads = Pads(Arc::new(Mutex::new(Vec::new())));
            let list = pads.clone();
            let _ = std::thread::Builder::new().name("dualsense scan".into()).spawn(move || {
                loop {
                    list.scan();
                    std::thread::sleep(RESCAN);
                }
            });
            pads
        }

        /// The live pads that have sent a report.
        pub fn live(&self) -> Vec<Arc<Pad>> {
            self.0
                .lock()
                .unwrap_or_else(PoisonError::into_inner)
                .iter()
                .filter(|p| p.alive() && p.state().is_some())
                .cloned()
                .collect()
        }

        fn scan(&self) {
            let mut list = self.0.lock().unwrap_or_else(PoisonError::into_inner);
            list.retain(|p| p.alive());
            for path in hid_paths() {
                if list.iter().any(|p| p.path == path) {
                    continue;
                }
                if let Some(pad) = connect(path) {
                    list.push(pad);
                }
            }
        }
    }

    fn connect(path: Vec<u16>) -> Option<Arc<Pad>> {
        // Attributes need no access rights: other HID devices are not
        // opened for reading at all.
        let probe = open(&path, 0)?;
        let mut attributes = Attributes { size: size_of::<Attributes>() as u32, ..Default::default() };
        // SAFETY: room for the attributes.
        if unsafe { HidD_GetAttributes(probe.0, &mut attributes) } == 0
            || attributes.vendor != VENDOR
            || !PRODUCTS.contains(&attributes.product)
        {
            return None;
        }
        let mut caps = Caps::default();
        let mut data = 0isize;
        // SAFETY: preparsed data freed right after reading the caps.
        unsafe {
            if HidD_GetPreparsedData(probe.0, &mut data) == 0 {
                return None;
            }
            let status = HidP_GetCaps(data, &mut caps);
            HidD_FreePreparsedData(data);
            if status != HIDP_STATUS_SUCCESS {
                return None;
            }
        }
        // The pad's own collection only (usage page 1, game pad 5).
        if caps.usage_page != 1 || caps.usage != 5 {
            return None;
        }
        let reader = open(&path, GENERIC_READ | GENERIC_WRITE)?;
        let writer = open(&path, GENERIC_READ | GENERIC_WRITE)?;
        let bluetooth = caps.input_len > 64;
        if bluetooth {
            // Reading the calibration turns on the full 0x31 report.
            let mut feature = vec![0u8; usize::from(caps.feature_len).max(64)];
            feature[0] = CALIBRATION;
            // SAFETY: room for the report.
            unsafe { HidD_GetFeature(reader.0, feature.as_mut_ptr().cast(), feature.len() as u32) };
        }
        let pad = Arc::new(Pad {
            path,
            bluetooth,
            output_len: usize::from(caps.output_len),
            state: Mutex::new(None),
            alive: AtomicBool::new(true),
            writer: Mutex::new(Writer { handle: writer, seq: 0, sent: None, light: None }),
        });
        tracing::info!(
            product = format_args!("{:#06x}", attributes.product),
            bluetooth,
            "DualSense connected"
        );
        let input_len = usize::from(caps.input_len).max(64);
        let read = Arc::clone(&pad);
        let spawned = std::thread::Builder::new().name("dualsense".into()).spawn(move || {
            // Moves the whole handle in (not just its raw field), so it is
            // closed when the thread ends.
            let reader = reader;
            let mut report = vec![0u8; input_len];
            loop {
                let mut got = 0u32;
                // SAFETY: room for one report; blocks until it comes.
                let ok = unsafe {
                    ReadFile(reader.0, report.as_mut_ptr(), report.len() as u32, &mut got, std::ptr::null_mut())
                } != 0;
                if !ok || got == 0 {
                    break;
                }
                if let Some(state) = parse(&report[..got as usize], read.bluetooth) {
                    *read.state.lock().unwrap_or_else(PoisonError::into_inner) = Some(state);
                }
            }
            read.alive.store(false, Ordering::Release);
            tracing::info!("DualSense disconnected");
        });
        if spawned.is_err() {
            return None;
        }
        Some(pad)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn usb(sticks: [u8; 4], triggers: [u8; 2], b: [u8; 3]) -> Vec<u8> {
        let mut r = vec![0u8; 64];
        r[0] = USB_INPUT;
        r[1..5].copy_from_slice(&sticks);
        r[5..7].copy_from_slice(&triggers);
        r[8..11].copy_from_slice(&b);
        r
    }

    #[test]
    fn usb_report_reads_face_buttons_sticks_and_triggers() {
        let pad = parse(&usb([128, 0, 255, 128], [255, 0], [0x24, 0x21, 0x00]), false).unwrap();
        assert_eq!(pad.buttons, A | DOWN | LEFT_SHOULDER | MENU);
        assert_eq!((pad.left_x, pad.left_y, pad.right_x, pad.right_y), (0.0, 1.0, 1.0, 0.0));
        assert_eq!((pad.left_trigger, pad.right_trigger), (1.0, 0.0));
    }

    #[test]
    fn face_buttons_map_by_position() {
        let face = |b0: u8| parse(&usb([128; 4], [0; 2], [0x08 | b0, 0, 0]), false).unwrap().buttons;
        assert_eq!(face(0x10), X); // square, left
        assert_eq!(face(0x20), A); // cross, bottom
        assert_eq!(face(0x40), B); // circle, right
        assert_eq!(face(0x80), Y); // triangle, top
        assert_eq!(face(0), 0, "hat 8 is centred");
    }

    #[test]
    fn touch_pad_click_and_create_are_view() {
        let b = |b1, b2| parse(&usb([128; 4], [0; 2], [0x08, b1, b2]), false).unwrap().buttons;
        assert_eq!(b(0x10, 0), VIEW);
        assert_eq!(b(0, 0x02), VIEW);
        assert_eq!(b(0xC0, 0), LEFT_STICK | RIGHT_STICK);
    }

    #[test]
    fn bluetooth_full_and_short_reports() {
        let mut full = vec![0u8; 78];
        full[0] = BT_INPUT;
        full[2..6].copy_from_slice(&[128, 128, 0, 128]);
        full[6] = 128;
        full[9..12].copy_from_slice(&[0x83, 0x02, 0]);
        let pad = parse(&full, true).unwrap();
        assert_eq!(pad.buttons, Y | DOWN | RIGHT | RIGHT_SHOULDER);
        assert_eq!(pad.right_x, -1.0);
        assert!((pad.left_trigger - 128.0 / 255.0).abs() < 1e-6);

        let short = [USB_INPUT, 128, 128, 128, 128, 0x48, 0, 0, 0, 255];
        let pad = parse(&short, true).unwrap();
        assert_eq!(pad.buttons, B);
        assert_eq!(pad.right_trigger, 1.0);
        assert!(parse(&[0x05, 0, 0], true).is_none());
    }

    #[test]
    fn crc_matches_the_standard_check_value() {
        assert_eq!(crc32(&[b"123456789"]), 0xCBF4_3926);
        assert_eq!(crc32(&[b"1234", b"56789"]), 0xCBF4_3926);
    }

    #[test]
    fn output_reports_carry_motors_light_and_crc() {
        let out = Output { low: 0x80, high: 0x40, light: Some((0x04, [1, 2, 3])) };
        let usb = output(out, false, 0, 48);
        assert_eq!(usb.len(), 48);
        assert_eq!(&usb[..5], &[USB_OUTPUT, FLAG0_RUMBLE, FLAG1_LIGHTBAR | FLAG1_PLAYER_LEDS, 0x40, 0x80]);
        assert_eq!(&usb[44..48], &[0x04, 1, 2, 3]);

        let bt = output(out, true, 3, 78);
        assert_eq!(&bt[..3], &[BT_OUTPUT, 0x30, 0x10]);
        assert_eq!(&bt[3..7], &usb[1..5]);
        let crc = crc32(&[&[0xA2], &bt[..74]]);
        assert_eq!(bt[74..78], crc.to_le_bytes());

        let plain = output(Output { light: None, ..out }, false, 0, 48);
        assert_eq!(plain[2], 0, "no light flags once lit");
    }
}

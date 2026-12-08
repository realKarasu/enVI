//! Menu pad: host runtime bus bridge (DualSense USB/BT, DS4, SDL3, XInput) + SHVI sample
//! + XInput + winmm joystick (with proper Sony DualSense / DS4 Cross & Circle mapping).

use alloc::vec::Vec;
use core::sync::atomic::{AtomicUsize, Ordering};

use viper_rt::{sys, win32};

#[repr(C)]
struct XInputGamepad {
    buttons: u16,
    left_trigger: u8,
    right_trigger: u8,
    thumb_lx: i16,
    thumb_ly: i16,
    thumb_rx: i16,
    thumb_ry: i16,
}

#[repr(C)]
struct XInputState {
    packet: u32,
    pad: XInputGamepad,
}

type XInputGetStateFn = unsafe extern "system" fn(u32, *mut XInputState) -> u32;

const DPAD_UP: u16 = 0x0001;
const DPAD_DOWN: u16 = 0x0002;
const DPAD_LEFT: u16 = 0x0004;
const DPAD_RIGHT: u16 = 0x0008;
const BTN_LB: u16 = 0x0100;
const BTN_RB: u16 = 0x0200;
const BTN_A: u16 = 0x1000; // Xbox A / PlayStation Cross
const BTN_B: u16 = 0x2000; // Xbox B / PlayStation Circle

/// Bits in `viper_rt::bus::Header::host_pad_buttons`.
pub const BUS_UP: u64 = 1 << 0;
pub const BUS_DOWN: u64 = 1 << 1;
pub const BUS_LEFT: u64 = 1 << 2;
pub const BUS_RIGHT: u64 = 1 << 3;
pub const BUS_ACCEPT: u64 = 1 << 4;
pub const BUS_CANCEL: u64 = 1 << 5;
pub const BUS_PAGE_UP: u64 = 1 << 6;
pub const BUS_PAGE_DOWN: u64 = 1 << 7;

static XINPUT_GET: AtomicUsize = AtomicUsize::new(0);
static JOY_GET: AtomicUsize = AtomicUsize::new(0);
static JOY_CAPS: AtomicUsize = AtomicUsize::new(0);

fn resolve_xinput() -> Option<XInputGetStateFn> {
    let cached = XINPUT_GET.load(Ordering::Acquire);
    if cached == 1 {
        return None;
    }
    if cached != 0 {
        return Some(unsafe { core::mem::transmute(cached) });
    }
    for (name_str, name_nul) in [
        ("xinput1_4.dll", b"xinput1_4.dll\0" as &[u8]),
        ("xinput9_1_0.dll", b"xinput9_1_0.dll\0"),
        ("xinput1_3.dll", b"xinput1_3.dll\0"),
    ] {
        if let Some(p) = unsafe { win32::resolve_proc(name_str, "XInputGetState") } {
            XINPUT_GET.store(p as usize, Ordering::Release);
            return Some(unsafe { core::mem::transmute(p) });
        }
        if let Some(f) = try_load(name_nul, b"XInputGetState\0") {
            XINPUT_GET.store(f, Ordering::Release);
            return Some(unsafe { core::mem::transmute(f) });
        }
    }
    XINPUT_GET.store(1, Ordering::Release);
    None
}

#[repr(C)]
struct JoyInfoEx {
    size: u32,
    flags: u32,
    x_pos: u32,
    y_pos: u32,
    z_pos: u32,
    r_pos: u32,
    u_pos: u32,
    v_pos: u32,
    buttons: u32,
    button_number: u32,
    pov: u32,
    reserved1: u32,
    reserved2: u32,
}

#[repr(C)]
struct JoyCapsW {
    w_mid: u16,
    w_pid: u16,
    _rest: [u8; 724],
}

type JoyGetPosExFn = unsafe extern "system" fn(u32, *mut JoyInfoEx) -> u32;
type JoyGetDevCapsWFn = unsafe extern "system" fn(usize, *mut JoyCapsW, u32) -> u32;

const JOYERR_NOERROR: u32 = 0;
const JOY_RETURNALL: u32 = 0x0000_00FF;
const JOY_POVCENTERED: u32 = 0xFFFF_FFFF;
const SONY_VID: u16 = 0x054C;

fn resolve_joy() -> Option<JoyGetPosExFn> {
    let cached = JOY_GET.load(Ordering::Acquire);
    if cached == 1 {
        return None;
    }
    if cached != 0 {
        return Some(unsafe { core::mem::transmute(cached) });
    }
    if let Some(p) = unsafe { win32::resolve_proc("winmm.dll", "joyGetPosEx") } {
        JOY_GET.store(p as usize, Ordering::Release);
        return Some(unsafe { core::mem::transmute(p) });
    }
    if let Some(f) = try_load(b"winmm.dll\0", b"joyGetPosEx\0") {
        JOY_GET.store(f, Ordering::Release);
        return Some(unsafe { core::mem::transmute(f) });
    }
    JOY_GET.store(1, Ordering::Release);
    None
}

fn resolve_joy_caps() -> Option<JoyGetDevCapsWFn> {
    let cached = JOY_CAPS.load(Ordering::Acquire);
    if cached == 1 {
        return None;
    }
    if cached != 0 {
        return Some(unsafe { core::mem::transmute(cached) });
    }
    if let Some(p) = unsafe { win32::resolve_proc("winmm.dll", "joyGetDevCapsW") } {
        JOY_CAPS.store(p as usize, Ordering::Release);
        return Some(unsafe { core::mem::transmute(p) });
    }
    if let Some(f) = try_load(b"winmm.dll\0", b"joyGetDevCapsW\0") {
        JOY_CAPS.store(f, Ordering::Release);
        return Some(unsafe { core::mem::transmute(f) });
    }
    JOY_CAPS.store(1, Ordering::Release);
    None
}

fn is_sony_joy(id: u32) -> bool {
    let Some(caps_fn) = resolve_joy_caps() else {
        return false;
    };
    let mut caps = JoyCapsW {
        w_mid: 0,
        w_pid: 0,
        _rest: [0u8; 724],
    };
    let err = unsafe { caps_fn(id as usize, &mut caps, core::mem::size_of::<JoyCapsW>() as u32) };
    err == JOYERR_NOERROR && caps.w_mid == SONY_VID
}

fn try_load(dll_nul: &[u8], proc_nul: &[u8]) -> Option<usize> {
    let wide: Vec<u16> = dll_nul.iter().map(|&b| b as u16).collect();
    let load = sys::load_library_ex_w()?;
    let proc = sys::get_proc_address()?;
    let module = unsafe { load(wide.as_ptr(), core::ptr::null_mut(), 0) };
    if module.is_null() {
        return None;
    }
    let addr = unsafe { proc(module, proc_nul.as_ptr()) };
    if addr == 0 {
        return None;
    }
    Some(addr)
}

#[derive(Clone, Copy, Default)]
pub struct PadButtons {
    pub up: bool,
    pub down: bool,
    pub left: bool,
    pub right: bool,
    pub accept: bool,
    pub cancel: bool,
    pub page_up: bool,
    pub page_down: bool,
}

impl PadButtons {
    fn or(self, o: Self) -> Self {
        Self {
            up: self.up || o.up,
            down: self.down || o.down,
            left: self.left || o.left,
            right: self.right || o.right,
            accept: self.accept || o.accept,
            cancel: self.cancel || o.cancel,
            page_up: self.page_up || o.page_up,
            page_down: self.page_down || o.page_down,
        }
    }

    fn any(self) -> bool {
        self.up || self.down || self.left || self.right || self.accept || self.cancel || self.page_up || self.page_down
    }
}

fn from_host_bus(bits: u64) -> PadButtons {
    if bits == 0 {
        return PadButtons::default();
    }
    PadButtons {
        up: (bits & BUS_UP) != 0,
        down: (bits & BUS_DOWN) != 0,
        left: (bits & BUS_LEFT) != 0,
        right: (bits & BUS_RIGHT) != 0,
        accept: (bits & BUS_ACCEPT) != 0,
        cancel: (bits & BUS_CANCEL) != 0,
        page_up: (bits & BUS_PAGE_UP) != 0,
        page_down: (bits & BUS_PAGE_DOWN) != 0,
    }
}

/// Bits published by SHVI `player.menulock` into `shvi\menupad.bin`.
fn read_shvi_menupad() -> PadButtons {
    let try_path = |path: &sys::WidePath| -> Option<PadButtons> {
        let bytes = sys::read_file(path, 4)?;
        let b = *bytes.first()?;
        Some(PadButtons {
            up: (b & 0x01) != 0,
            down: (b & 0x02) != 0,
            accept: (b & 0x04) != 0,
            cancel: (b & 0x08) != 0,
            ..PadButtons::default()
        })
    };
    let dir = sys::exe_dir();
    if !dir.is_empty() {
        if let Some(p) = try_path(&sys::WidePath::join(&[&dir], "shvi\\menupad_shvi.bin")) {
            return p;
        }
        if let Some(p) = try_path(&sys::WidePath::join(&[&dir], "shvi\\menupad.bin")) {
            return p;
        }
    }
    PadButtons::default()
}

fn read_xinput() -> PadButtons {
    let Some(get) = resolve_xinput() else {
        return PadButtons::default();
    };
    let mut state = XInputState {
        packet: 0,
        pad: XInputGamepad {
            buttons: 0,
            left_trigger: 0,
            right_trigger: 0,
            thumb_lx: 0,
            thumb_ly: 0,
            thumb_rx: 0,
            thumb_ry: 0,
        },
    };
    for user in 0u32..4 {
        let err = unsafe { get(user, &mut state) };
        if err != 0 {
            continue;
        }
        let b = state.pad.buttons;
        return PadButtons {
            up: (b & DPAD_UP) != 0,
            down: (b & DPAD_DOWN) != 0,
            left: (b & DPAD_LEFT) != 0,
            right: (b & DPAD_RIGHT) != 0,
            accept: (b & BTN_A) != 0,
            cancel: (b & BTN_B) != 0,
            page_up: (b & BTN_LB) != 0,
            page_down: (b & BTN_RB) != 0,
        };
    }
    PadButtons::default()
}

/// DualSense / DirectInput pads show up here when they are not XInput devices.
fn read_winmm_joy() -> PadButtons {
    let Some(get) = resolve_joy() else {
        return PadButtons::default();
    };
    for id in 0u32..4 {
        let mut info = JoyInfoEx {
            size: core::mem::size_of::<JoyInfoEx>() as u32,
            flags: JOY_RETURNALL,
            x_pos: 0,
            y_pos: 0,
            z_pos: 0,
            r_pos: 0,
            u_pos: 0,
            v_pos: 0,
            buttons: 0,
            button_number: 0,
            pov: JOY_POVCENTERED,
            reserved1: 0,
            reserved2: 0,
        };
        let err = unsafe { get(id, &mut info) };
        if err != JOYERR_NOERROR {
            continue;
        }
        let pov = info.pov;
        let up = pov == 0 || pov == 4500 || pov == 31500;
        let down = pov == 18000 || pov == 13500 || pov == 22500;
        let left = pov == 27000 || pov == 22500 || pov == 31500;
        let right = pov == 9000 || pov == 4500 || pov == 13500;
        let b = info.buttons;
        // Sony DualSense / DualShock 4 HID-to-DirectInput button order:
        // bit0 = Square, bit1 = Cross (Accept), bit2 = Circle (Cancel), bit3 = Triangle,
        // bit4 = L1, bit5 = R1.
        // Generic / Xbox DirectInput order: bit0 = A (Accept), bit1 = B (Cancel), bit4 = LB, bit5 = RB.
        let sony = is_sony_joy(id);
        let (accept, cancel) = if sony {
            ((b & 0x02) != 0, (b & 0x04) != 0)
        } else {
            ((b & 0x01) != 0, (b & 0x02) != 0)
        };
        let page_up = (b & 0x10) != 0;
        let page_down = (b & 0x20) != 0;
        let pad = PadButtons {
            up,
            down,
            left,
            right,
            accept,
            cancel,
            page_up,
            page_down,
        };
        if pad.any() {
            return pad;
        }
    }
    PadButtons::default()
}

/// D-pad + Cross/A + Circle/B + L1/R1 from the host runtime bus and Win32 backends.
pub fn read(host_bus_bits: u64) -> PadButtons {
    let host = from_host_bus(host_bus_bits);
    if host.any() {
        return host;
    }
    read_shvi_menupad()
        .or(read_xinput())
        .or(read_winmm_joy())
}

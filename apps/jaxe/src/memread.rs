//! Reads of the own process that fail instead of faulting.

unsafe extern "system" {
    fn GetCurrentProcess() -> isize;
    fn ReadProcessMemory(process: isize, address: usize, buffer: *mut u8, size: usize, read: *mut usize) -> i32;
}

/// Fills `out` from `address`; false when any part is not readable.
pub fn read(address: usize, out: &mut [u8]) -> bool {
    let mut got = 0usize;
    // SAFETY: a read of the own process into a buffer of `out.len()` bytes.
    let ok = unsafe { ReadProcessMemory(GetCurrentProcess(), address, out.as_mut_ptr(), out.len(), &mut got) };
    ok != 0 && got == out.len()
}

pub fn read_vec(address: usize, len: usize) -> Option<Vec<u8>> {
    let mut data = vec![0u8; len];
    read(address, &mut data).then_some(data)
}

pub fn read_u64(address: usize) -> Option<u64> {
    let mut b = [0u8; 8];
    read(address, &mut b).then(|| u64::from_le_bytes(b))
}

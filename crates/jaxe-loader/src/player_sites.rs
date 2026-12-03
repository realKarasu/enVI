//! The two globals the keyboard and mouse layout reads to know whether the player is on foot or in a vehicle
//! (`jaxe`'s `player_context.rs`), found in the mapped image by short patterns of its code. Only read: nothing
//! in the title is changed.
//!
//! Every place is named by a short pattern of its bytes (`??`: any byte, where another build changes) and must
//! be in the image's code exactly once, never by address.

#![cfg_attr(not(windows), allow(dead_code))]

use crate::title_patch::Pattern;

/// What the layout needs, an offset in the image each.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(usize)]
pub enum Site {
    /// The global that holds the player's ped.
    PlayerPed,
    /// The global that holds the vehicle the player is in, null on foot.
    PlayerVehicle,
}

/// How many [`Site`]s there are.
pub const SITES: usize = Site::PlayerVehicle as usize + 1;

/// Where an entity keeps its id.
pub const ENTITY_ID_AT: usize = 0x9c;
/// Where an entity keeps its position (`vmovaps xmm0, [rax + 70h]` in the pattern of [`Site::PlayerPed`]).
pub const ENTITY_POSITION_AT: usize = 0x70;

/// A place in the code and the global a 32-bit displacement in it points at: the displacement at `at`, counted
/// from `next` (offsets in the pattern).
struct Place {
    what: &'static str,
    pattern: &'static str,
    site: Site,
    at: usize,
    next: usize,
}

const PLACES: &[Place] = &[
    Place {
        what: "the function that gives the player's position",
        // sub rsp, 38h; mov rax, [player]; mov rdx, rcx; test rax, rax; je +1Bh; vmovaps xmm0, [rax + 70h]
        pattern: "48 83 EC 38 48 8B 05 ?? ?? ?? ?? 48 89 CA 48 85 C0 74 1B C5 F8 28 40 70",
        site: Site::PlayerPed,
        at: 7,
        next: 11,
    },
    Place {
        what: "the function that records the vehicle the player is in",
        // push rsi, rdi; sub rsp, 38h; mov rsi, rcx; lea rcx, [player's vehicle]; mov rdx, rsi; call (set
        // reference); test rsi, rsi; je; mov rcx, rsi; call; test al, al; jne
        pattern: "56 57 48 83 EC 38 48 89 CE 48 8D 0D ?? ?? ?? ?? 48 89 F2 E8 ?? ?? ?? ?? 48 85 F6 0F 84 ?? ?? ?? ?? \
                  48 89 F1 E8 ?? ?? ?? ?? 84 C0 0F 85",
        site: Site::PlayerVehicle,
        at: 12,
        next: 16,
    },
];

/// What was found: each [`Site`]'s offset in the image, `None` where the executable does not have it.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Sites {
    found: [Option<usize>; SITES],
    /// The places that were not found, or found more than once, as text for the log.
    pub missing: Vec<String>,
}

impl Sites {
    /// The site's offset in the image.
    pub fn get(&self, site: Site) -> Option<usize> {
        self.found[site as usize]
    }

    /// How many of the [`SITES`] were found.
    pub fn count(&self) -> usize {
        self.found.iter().flatten().count()
    }
}

/// Where a pattern is in `code` (section, offset in the image), if it is there exactly once.
fn once(pattern: &Pattern, code: &[(usize, &[u8])]) -> Result<(usize, usize), &'static str> {
    let mut found = None;
    for (section, &(start, bytes)) in code.iter().enumerate() {
        for offset in pattern.find(bytes, 2) {
            if found.is_some() {
                return Err("is there more than once");
            }
            found = Some((section, start + offset));
        }
    }
    found.ok_or("is not there")
}

/// The sites of the image whose executable sections are `code` (offset in the image, bytes) and whose size is
/// `image_size`. A place missing, there twice, or pointing outside the image leaves its site `None` and a line
/// in [`Sites::missing`].
pub fn resolve(code: &[(usize, &[u8])], image_size: usize) -> Sites {
    let mut sites = Sites::default();
    for place in PLACES {
        let Some(pattern) = Pattern::parse(place.pattern) else {
            sites.missing.push(format!("{}: its pattern does not read", place.what));
            continue;
        };
        let (section, at) = match once(&pattern, code) {
            Ok(found) => found,
            Err(why) => {
                sites.missing.push(format!("{}: its code {why} in this executable", place.what));
                continue;
            }
        };
        let (start, bytes) = code[section];
        let here = &bytes[at - start..];
        let target = here
            .get(place.at..place.at + 4)
            .and_then(|b| b.try_into().ok())
            .map(|b: [u8; 4]| (at + place.next) as i64 + i64::from(i32::from_le_bytes(b)))
            .and_then(|t| usize::try_from(t).ok())
            .filter(|t| *t > 0 && *t < image_size);
        match target {
            Some(value) => sites.found[place.site as usize] = Some(value),
            None => sites.missing.push(format!("{}: it does not lead where it should", place.what)),
        }
    }
    sites
}

/// The sites of the image mapped at `base`. Reads the image's code and changes nothing.
///
/// # Safety
/// `base` is the mapped image `info` describes, and nothing writes its code meanwhile (none of it runs yet).
pub unsafe fn find(base: usize, info: &jaxe_pe::ImageInfo) -> Sites {
    let code: Vec<(usize, &[u8])> = info
        .sections
        .iter()
        .filter(|s| s.characteristics & crate::title_patch::SCN_MEM_EXECUTE != 0)
        .filter(|s| u64::from(s.rva) + u64::from(s.virtual_size) <= u64::from(info.size_of_image))
        .map(|s| {
            let (start, len) = (s.rva as usize, s.virtual_size as usize);
            // SAFETY: a section of the mapped image, readable, and nothing writes it now.
            (start, unsafe { std::slice::from_raw_parts((base + start) as *const u8, len) })
        })
        .collect();
    resolve(&code, info.size_of_image as usize)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A pattern's bytes with its `??` as zero.
    fn bytes_of(pattern: &str) -> Vec<u8> {
        pattern.split_ascii_whitespace().map(|t| u8::from_str_radix(t, 16).unwrap_or(0)).collect()
    }

    /// An image with every place 0x400 apart, in filler no pattern matches.
    fn image() -> Vec<u8> {
        let mut code = vec![0xCCu8; 0x1000 + PLACES.len() * 0x400];
        for (i, place) in PLACES.iter().enumerate() {
            let bytes = bytes_of(place.pattern);
            code[i * 0x400 + 0x40..][..bytes.len()].copy_from_slice(&bytes);
        }
        code
    }

    #[test]
    fn every_place_reads_and_points_at_a_displacement() {
        for place in PLACES {
            let tokens: Vec<&str> = place.pattern.split_ascii_whitespace().collect();
            assert!(Pattern::parse(place.pattern).is_some(), "{}", place.what);
            assert!(tokens[place.at..place.at + 4].iter().all(|t| *t == "??"), "{}", place.what);
            assert!(place.next >= place.at + 4 && place.next <= tokens.len(), "{}", place.what);
        }
        let ped = PLACES.iter().find(|p| p.site == Site::PlayerPed).unwrap();
        assert!(ped.pattern.contains("C5 F8 28 40 70"));
        assert_eq!(ENTITY_POSITION_AT, 0x70);
    }

    #[test]
    fn both_sites_are_found_where_their_displacements_point() {
        let mut code = image();
        let vehicle = 0x400 + 0x40;
        code[vehicle + 12..vehicle + 16].copy_from_slice(&0x4321i32.to_le_bytes());
        let sites = resolve(&[(0x1000, &code[..])], 0x10_0000);
        assert!(sites.missing.is_empty(), "{:?}", sites.missing);
        assert_eq!(sites.count(), SITES);
        assert_eq!(sites.get(Site::PlayerPed), Some(0x1000 + 0x40 + 11));
        assert_eq!(sites.get(Site::PlayerVehicle), Some(0x1000 + vehicle + 16 + 0x4321));
    }

    #[test]
    fn a_place_there_twice_is_not_taken() {
        let mut code = image();
        let bytes = bytes_of(PLACES[0].pattern);
        let end = code.len();
        code.extend_from_slice(&bytes);
        code.resize(end + 0x400, 0xCC);
        let sites = resolve(&[(0x1000, &code[..])], 0x10_0000);
        assert_eq!(sites.get(Site::PlayerPed), None);
        assert_eq!(sites.missing.len(), 1);
    }
}

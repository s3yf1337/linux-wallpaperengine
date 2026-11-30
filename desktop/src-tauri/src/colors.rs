//! Colour search support for Workshop items.
//!
//! Steam does not expose colours in UGC metadata, so we build our own tiny
//! palette cache:
//! - request the CDN-resized version of the preview (`imw=64&imh=64`),
//! - for animated previews request only the first ~16 KB with an HTTP Range
//!   so the first GIF frame is enough (GIF frame 1 usually ends at 3-4%),
//! - decode the first frame with ImageMagick and keep 3-6 dominant colours,
//! - cache only the palette (`~/.cache/lwe_colors.json`), never the image.
//!
//! Matching uses CIEDE2000 in CIE Lab so "red" does not match "orange" as
//! eagerly as it would in plain RGB.

use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::OnceLock;
use std::time::Duration;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PaletteColor {
    pub hex: String,
    /// Fraction of the analysed pixels (0.0..=1.0).
    #[serde(default)]
    pub weight: f64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PaletteEntry {
    /// Preview URL the palette was computed from (cache invalidation).
    pub src: String,
    pub colors: Vec<PaletteColor>,
}

pub fn cache_path() -> PathBuf {
    dirs::home_dir()
        .unwrap_or_else(|| PathBuf::from("/"))
        .join(".cache/lwe_colors.json")
}

fn tmp_dir() -> PathBuf {
    dirs::home_dir()
        .unwrap_or_else(|| PathBuf::from("/tmp"))
        .join(".cache/lwe_colors_tmp")
}

pub fn load_cache() -> HashMap<String, PaletteEntry> {
    let path = cache_path();
    let Ok(raw) = std::fs::read_to_string(&path) else {
        return HashMap::new();
    };
    serde_json::from_str(&raw).unwrap_or_default()
}

pub fn save_cache(cache: &HashMap<String, PaletteEntry>) {
    let path = cache_path();
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    if let Ok(raw) = serde_json::to_string(cache) {
        // Write-then-rename so a crash cannot leave a truncated palette cache.
        let tmp = path.with_extension("json.tmp");
        if std::fs::write(&tmp, raw).is_ok() {
            let _ = std::fs::rename(&tmp, &path);
        }
    }
}

/// Ensure palettes for `items` (`id`, `preview_url`) are cached. Unknown
/// entries are fetched/extracted with a small worker pool. Returns only the
/// palettes for the requested items.
pub fn ensure_palettes(
    cache: &mut HashMap<String, PaletteEntry>,
    items: &[(String, String)],
    workers: usize,
) -> HashMap<String, Vec<PaletteColor>> {
    let mut out = HashMap::with_capacity(items.len());
    let mut misses: Vec<(String, String)> = Vec::new();

    for (id, src) in items {
        if id.is_empty() || src.is_empty() {
            continue;
        }
        if let Some(entry) = cache.get(id) {
            if entry.src == *src {
                out.insert(id.clone(), entry.colors.clone());
                continue;
            }
        }
        misses.push((id.clone(), src.clone()));
    }

    if !misses.is_empty() {
        let workers = workers.clamp(1, 16);
        let chunk = misses.len().div_ceil(workers).max(1);
        let mut done: Vec<(String, String, Vec<PaletteColor>)> = Vec::new();

        std::thread::scope(|scope| {
            let handles: Vec<_> = misses
                .chunks(chunk)
                .map(|chunk| {
                    scope.spawn(move || {
                        let mut local = Vec::new();
                        for (id, src) in chunk {
                            if let Some(colors) = extract_palette(id, src) {
                                local.push((id.clone(), src.clone(), colors));
                            }
                        }
                        local
                    })
                })
                .collect();
            for handle in handles {
                if let Ok(mut local) = handle.join() {
                    done.append(&mut local);
                }
            }
        });

        for (id, src, colors) in done {
            cache.insert(
                id.clone(),
                PaletteEntry {
                    src,
                    colors: colors.clone(),
                },
            );
            out.insert(id, colors);
        }
    }

    out
}

/// Download a compressed preview, keep the first frame, and return its palette.
fn extract_palette(id: &str, preview: &str) -> Option<Vec<PaletteColor>> {
    if !preview.starts_with("http") {
        return None;
    }

    // Most previews are JPEGs of a few KB. Animated GIFFs stay GIF at the CDN,
    // so request only the first 16 KB (first frame) and fall back to a larger
    // range if the truncated frame cannot be decoded.
    let first = fetch_preview(preview, 16 * 1024)?;
    if let Some(palette) = palette_from_bytes(id, &first) {
        return Some(palette);
    }
    let whole = fetch_preview(preview, 1_500_000)?;
    palette_from_bytes(id, &whole)
}

fn http_agent() -> &'static ureq::Agent {
    static AGENT: OnceLock<ureq::Agent> = OnceLock::new();
    AGENT.get_or_init(|| {
        ureq::AgentBuilder::new()
            .timeout(Duration::from_secs(15))
            .user_agent("linux-wallpaperengine/0.4 color-search")
            .build()
    })
}

fn fetch_preview(src: &str, max_bytes: u64) -> Option<Vec<u8>> {
    let url = cdn_thumb_url(src);
    let response = http_agent()
        .get(&url)
        .set("Range", &format!("bytes=0-{}", max_bytes.saturating_sub(1)))
        .call()
        .ok()?;
    let mut bytes = Vec::new();
    response
        .into_reader()
        .take(max_bytes)
        .read_to_end(&mut bytes)
        .ok()?;
    if bytes.is_empty() {
        None
    } else {
        Some(bytes)
    }
}

/// Ask the Steam CDN for a 64x64 version. `imw/imh/ima/impolicy` are the
/// parameters Steam's own store pages use; for static images this drops
/// 0.5-1 MB previews to ~2-5 KB.
fn cdn_thumb_url(src: &str) -> String {
    let sep = if src.contains('?') { '&' } else { '?' };
    format!("{src}{sep}imw=64&imh=64&ima=fit&impolicy=Letterbox&imcolor=%23000000")
}

static TMP_SEQ: AtomicU64 = AtomicU64::new(0);

fn palette_from_bytes(id: &str, bytes: &[u8]) -> Option<Vec<PaletteColor>> {
    let ext = sniff_ext(bytes)?;
    let dir = tmp_dir();
    let _ = std::fs::create_dir_all(&dir);
    let seq = TMP_SEQ.fetch_add(1, Ordering::Relaxed);
    let tmp = dir.join(format!(
        "{id}-{}-{seq}.{ext}",
        std::process::id()
    ));
    if std::fs::write(&tmp, bytes).is_err() {
        return None;
    }
    let histogram = run_histogram(&tmp);
    let _ = std::fs::remove_file(&tmp);
    let out = histogram?;
    let palette = parse_histogram(&out);
    if palette.is_empty() {
        None
    } else {
        Some(palette)
    }
}

fn sniff_ext(bytes: &[u8]) -> Option<&'static str> {
    if bytes.starts_with(b"GIF8") {
        Some("gif")
    } else if bytes.starts_with(&[0xFF, 0xD8]) {
        Some("jpg")
    } else if bytes.starts_with(b"\x89PNG") {
        Some("png")
    } else if bytes.len() > 12 && &bytes[8..12] == b"WEBP" {
        Some("webp")
    } else {
        None
    }
}

fn run_histogram(path: &Path) -> Option<String> {
    // `[0]` selects the first frame for GIFs.
    let input = format!("{}[0]", path.display());
    for bin in ["magick", "convert"] {
        let output = Command::new(bin)
            .args([
                &input,
                "-resize",
                "32x32",
                "-colors",
                "6",
                "-depth",
                "8",
                "-format",
                "%c",
                "histogram:info:-",
            ])
            .output();
        if let Ok(output) = output {
            if output.status.success() {
                return Some(String::from_utf8_lossy(&output.stdout).into_owned());
            }
        }
    }
    None
}

fn parse_histogram(out: &str) -> Vec<PaletteColor> {
    let mut counts: Vec<(String, u64)> = Vec::new();
    for line in out.lines() {
        let Some((count, rest)) = line.trim().split_once(':') else {
            continue;
        };
        let Ok(count) = count.trim().parse::<u64>() else {
            continue;
        };
        let Some(hash) = rest.find('#') else {
            continue;
        };
        let hex = &rest[hash + 1..];
        if hex.len() < 6 || !hex[..6].chars().all(|c| c.is_ascii_hexdigit()) {
            continue;
        }
        counts.push((format!("#{}", hex[..6].to_uppercase()), count));
    }
    let total: u64 = counts.iter().map(|(_, c)| *c).sum();
    if total == 0 {
        return Vec::new();
    }
    counts.sort_by(|a, b| b.1.cmp(&a.1));
    counts
        .into_iter()
        .take(6)
        .map(|(hex, count)| PaletteColor {
            hex,
            weight: count as f64 / total as f64,
        })
        .collect()
}

/// Does any meaningful palette colour match `target` within `tolerance` (ΔE00)?
pub fn palette_matches(colors: &[PaletteColor], target: [f64; 3], tolerance: f64) -> bool {
    colors
        .iter()
        .filter(|c| c.weight >= 0.01)
        .any(|c| {
            hex_to_lab(&c.hex)
                .map(|lab| ciede2000(target, lab) <= tolerance)
                .unwrap_or(false)
        })
}

pub fn hex_to_lab(hex: &str) -> Option<[f64; 3]> {
    let hex = hex.trim().trim_start_matches('#');
    if hex.len() < 6 {
        return None;
    }
    let r = u8::from_str_radix(&hex[0..2], 16).ok()? as f64 / 255.0;
    let g = u8::from_str_radix(&hex[2..4], 16).ok()? as f64 / 255.0;
    let b = u8::from_str_radix(&hex[4..6], 16).ok()? as f64 / 255.0;
    Some(rgb_to_lab(r, g, b))
}

fn srgb_to_linear(c: f64) -> f64 {
    if c <= 0.04045 {
        c / 12.92
    } else {
        ((c + 0.055) / 1.055).powf(2.4)
    }
}

fn rgb_to_lab(r: f64, g: f64, b: f64) -> [f64; 3] {
    let r = srgb_to_linear(r);
    let g = srgb_to_linear(g);
    let b = srgb_to_linear(b);

    // sRGB D65 -> XYZ
    let x = r * 0.412_456_4 + g * 0.357_576_1 + b * 0.180_437_5;
    let y = r * 0.212_672_9 + g * 0.715_152_2 + b * 0.072_175_0;
    let z = r * 0.019_333_9 + g * 0.119_192_0 + b * 0.950_304_1;

    let xn = 0.950_47;
    let yn = 1.0;
    let zn = 1.088_83;
    let f = |t: f64| {
        if t > 216.0 / 24389.0 {
            t.cbrt()
        } else {
            (24389.0 / 27.0 * t + 16.0) / 116.0
        }
    };
    let fx = f(x / xn);
    let fy = f(y / yn);
    let fz = f(z / zn);

    [116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)]
}

/// CIEDE2000 colour difference (Sharma et al. formulation).
pub fn ciede2000(lab1: [f64; 3], lab2: [f64; 3]) -> f64 {
    let [l1, a1, b1] = lab1;
    let [l2, a2, b2] = lab2;

    let c1 = (a1 * a1 + b1 * b1).sqrt();
    let c2 = (a2 * a2 + b2 * b2).sqrt();
    let c_bar = (c1 + c2) / 2.0;
    let c_bar7 = c_bar.powi(7);
    let g = 0.5 * (1.0 - (c_bar7 / (c_bar7 + 25f64.powi(7))).sqrt());

    let a1p = (1.0 + g) * a1;
    let a2p = (1.0 + g) * a2;
    let c1p = (a1p * a1p + b1 * b1).sqrt();
    let c2p = (a2p * a2p + b2 * b2).sqrt();

    let h1p = if a1p.abs() < 1e-12 && b1.abs() < 1e-12 {
        0.0
    } else {
        b1.atan2(a1p).to_degrees().rem_euclid(360.0)
    };
    let h2p = if a2p.abs() < 1e-12 && b2.abs() < 1e-12 {
        0.0
    } else {
        b2.atan2(a2p).to_degrees().rem_euclid(360.0)
    };

    let d_lp = l2 - l1;
    let d_cp = c2p - c1p;
    let d_hp = if c1p * c2p < 1e-12 {
        0.0
    } else {
        let d = h2p - h1p;
        if d.abs() <= 180.0 {
            d
        } else if d > 180.0 {
            d - 360.0
        } else {
            d + 360.0
        }
    };
    let d_h_bar = 2.0 * (c1p * c2p).sqrt() * (d_hp.to_radians() / 2.0).sin();

    let l_bar = (l1 + l2) / 2.0;
    let c_bar_p = (c1p + c2p) / 2.0;
    let h_bar_p = if c1p * c2p < 1e-12 {
        h1p + h2p
    } else {
        let sum = h1p + h2p;
        if (h1p - h2p).abs() <= 180.0 {
            sum / 2.0
        } else if sum < 360.0 {
            (sum + 360.0) / 2.0
        } else {
            (sum - 360.0) / 2.0
        }
    };

    let t = 1.0 - 0.17 * (h_bar_p.to_radians() - 30.0_f64.to_radians()).cos()
        + 0.24 * (2.0 * h_bar_p).to_radians().cos()
        + 0.32 * (3.0 * h_bar_p + 6.0).to_radians().cos()
        - 0.20 * (4.0 * h_bar_p - 63.0).to_radians().cos();

    let delta_theta = 30.0 * (-((h_bar_p - 275.0) / 25.0).powi(2)).exp();
    let r_c = 2.0 * (c_bar_p.powi(7) / (c_bar_p.powi(7) + 25f64.powi(7))).sqrt();
    let s_l = 1.0 + (0.015 * (l_bar - 50.0).powi(2)) / (20.0 + (l_bar - 50.0).powi(2)).sqrt();
    let s_c = 1.0 + 0.045 * c_bar_p;
    let s_h = 1.0 + 0.015 * c_bar_p * t;
    let r_t = -(2.0 * delta_theta).to_radians().sin() * r_c;

    let t1 = d_lp / s_l;
    let t2 = d_cp / s_c;
    let t3 = d_h_bar / s_h;
    (t1 * t1 + t2 * t2 + t3 * t3 + r_t * t2 * t3).sqrt()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cie00_identical_is_zero() {
        let lab = hex_to_lab("#ff3366").unwrap();
        assert!(ciede2000(lab, lab) < 1e-9);
    }

    #[test]
    fn cie00_sharma_reference() {
        // Sharma et al. test pair #1 -> 2.0425
        let d = ciede2000([50.0, 2.6772, -79.7751], [50.0, 0.0, -82.7485]);
        assert!((d - 2.0425).abs() < 0.001, "got {d}");
    }

    #[test]
    fn red_green_far_apart() {
        let red = hex_to_lab("#ff0000").unwrap();
        let green = hex_to_lab("#00ff00").unwrap();
        assert!(ciede2000(red, green) > 50.0);
    }

    #[test]
    fn parses_histogram_colours() {
        let out = "  499: (37,34,35) #252223 srgb(37,34,35)\n  167: (69,61,57) #453D39 srgb(69,61,57)\n";
        let palette = parse_histogram(out);
        assert_eq!(palette.len(), 2);
        assert_eq!(palette[0].hex, "#252223");
        assert!(palette[0].weight > palette[1].weight);
    }

    #[test]
    #[ignore = "network"]
    fn extracts_palette_from_real_gif_preview() {
        // Video wallpaper preview: Steam CDN keeps GIF, URL is stable.
        let url = "https://images.steamusercontent.com/ugc/2468625490467861620/2936FB12954F5C4107CA819855951C31763440DF/";
        let palette = extract_palette("test-gif", url).expect("palette");
        assert!(!palette.is_empty());
        assert!(palette.iter().all(|c| c.hex.starts_with('#') && c.weight > 0.0));
        let first = &palette[0];
        let target = hex_to_lab(&first.hex).expect("lab");
        assert!(palette_matches(&palette, target, 0.0));
    }

    #[test]
    #[ignore = "network"]
    fn ensure_palettes_handles_jpeg_and_gif() {
        let mut cache = HashMap::new();
        let items = vec![
            (
                "test-jpeg".to_string(),
                "https://images.steamusercontent.com/ugc/897763649221801158/A99E49E5859B6FE0DD0ED17C6909AD776F118CFA/"
                    .to_string(),
            ),
            (
                "test-gif2".to_string(),
                "https://images.steamusercontent.com/ugc/2468625490467861620/2936FB12954F5C4107CA819855951C31763440DF/"
                    .to_string(),
            ),
        ];
        let palettes = ensure_palettes(&mut cache, &items, 2);
        assert_eq!(palettes.len(), 2);
        assert_eq!(cache.len(), 2);
        // Second pass is served from the cache.
        let again = ensure_palettes(&mut cache, &items, 2);
        assert_eq!(again.len(), 2);
    }
}

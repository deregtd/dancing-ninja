use rssp_core::step_parity::{annotate_timing_rows, timing_rows_scratch};
use rssp_core::timing::{TimingSegments, timing_data_from_segments};

#[repr(C)]
struct TimedRow {
    at: i64,
    panels: [u8; 8],
}

#[repr(C)]
struct Annotation {
    feet: [u8; 8],
    techniques: u8,
}

fn annotate<const LANES: usize>(input: &[TimedRow], output: &mut [Annotation]) {
    let mut rows = Vec::with_capacity(input.len());
    let mut beats = Vec::with_capacity(input.len());
    let mut ticks = Vec::with_capacity(input.len());
    let origin = input[0].at;
    let mut previous = -1i64;
    // RSSP consumes a StepMania beat grid. At 1250 BPM a grid row is 1 ms.
    // Use chart time on that grid so stops and warps already resolved by
    // Dancing Ninja's parser stay in the planner's elapsed times.
    for row in input {
        let tick = ((row.at - origin + 500) / 1000).max(previous + 1);
        let mut panels = [b'0'; LANES];
        for (panel, &event) in panels.iter_mut().zip(&row.panels) {
            if event != 0 {
                *panel = event;
            }
        }
        rows.push(panels);
        beats.push(tick as f32 / 48.0);
        ticks.push(tick);
        previous = tick;
    }
    let timing = timing_data_from_segments(
        0.0,
        0.0,
        &TimingSegments {
            bpms: vec![(0.0, 1250.0)],
            ..TimingSegments::default()
        },
    );
    let Some(mut scratch) = timing_rows_scratch::<LANES>() else {
        return;
    };
    let mut index = 0;
    for row in annotate_timing_rows(&rows, &beats, &timing, &mut scratch) {
        let tick = (row.beat * 48.0).round() as i64;
        while index < ticks.len() && ticks[index] < tick {
            index += 1;
        }
        if index == ticks.len() || ticks[index] != tick {
            continue;
        }
        for lane in 0..LANES {
            output[index].feet[lane] = row.foot(lane) as u8;
        }
        let tech = row.row_tech;
        output[index].techniques = u8::from(tech.crossovers != 0)
            | (u8::from(tech.footswitches != 0 || tech.sideswitches != 0) << 1)
            | (u8::from(tech.jacks != 0) << 2)
            | (u8::from(tech.brackets != 0) << 3)
            | (u8::from(tech.doublesteps != 0) << 4);
    }
}

// C++ supplies two initialized, nonoverlapping arrays of length count. A failed
// analysis leaves the C++ caller free to omit hints for that chart.
#[unsafe(no_mangle)]
unsafe extern "C" fn dancing_ninja_annotate_steps(
    rows: *const TimedRow,
    output: *mut Annotation,
    count: usize,
    lanes: u32,
) -> bool {
    if count == 0 {
        return true;
    }
    std::panic::catch_unwind(|| {
        // SAFETY: Both slices are valid for this call under the C++ contract.
        let input = unsafe { std::slice::from_raw_parts(rows, count) };
        let output = unsafe { std::slice::from_raw_parts_mut(output, count) };
        match lanes {
            4 => annotate::<4>(input, output),
            8 => annotate::<8>(input, output),
            _ => return false,
        }
        true
    })
    .unwrap_or(false)
}

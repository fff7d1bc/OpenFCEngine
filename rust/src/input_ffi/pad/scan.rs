//! A settings visit may preview a controller different from the one
//! playing. It holds a separate subsystem reference and never installs a
//! watcher, changes the live selection or routes input.
use super::*;

pub(super) struct Scanner {
    device: Option<Controller>,
    target: u32,
    _owner: Subsystem,
}
pub(crate) fn scan_begin() -> bool {
    with(|d| {
        if d.scanner.is_none() {
            let Some(owner) = Subsystem::acquire() else {
                return false;
            };
            d.scanner = Some(Scanner {
                device: None,
                target: 0,
                _owner: owner,
            });
        }
        true
    })
}
pub(crate) fn scan_end() {
    with(|d| d.scanner = None)
}

fn devices(target: u32, ordinal: i32) -> Devices {
    with(|d| {
        if d.active.is_none() && d.scanner.is_none() {
            Devices::default()
        } else {
            gamepad::enumerate(|ids| Devices::read(ids, target, ordinal))
        }
    })
}
#[cfg(feature = "module-tests")]
pub(crate) fn count() -> i32 {
    devices(0, 0).count
}
#[cfg(feature = "module-tests")]
pub(super) fn at(ordinal: i32) -> u32 {
    devices(0, ordinal).at
}
pub(crate) fn cycle(id: u32, direction: i32) -> u32 {
    if direction == 0 {
        return id;
    }
    let list = devices(id, 0);
    if direction < 0 {
        list.previous
    } else {
        list.next
    }
}
fn current(d: &mut Input, device: u32) -> Option<&Controller> {
    let choice = d.options.choice;
    if let Some(scan) = &mut d.scanner {
        gamepad::update();
        let target = if device == 0
            && choice == 0
            && let Some(pad) = d.active.as_ref().filter(|p| p.connected())
        {
            pad.id
        } else {
            device
        };
        if target != scan.target || scan.device.as_ref().is_some_and(|c| !c.connected()) {
            scan.device = None
        }
        if scan.device.is_none() {
            scan.device = Controller::select(target)
        }
        scan.target = target;
        scan.device.as_ref()
    } else {
        d.active
            .as_ref()
            .filter(|p| device == choice && p.connected())
            .and_then(|p| p.device.as_ref())
    }
}
pub(crate) fn monitor(device: u32, zone: i32, right_role: i32, meter: Option<&mut Meter>) -> Info {
    with(|d| {
        let observing = d.scanner.is_some() || d.active.is_some();
        let current = current(d, device);
        let id = current.map_or(0, Controller::id);
        let list = if observing {
            gamepad::enumerate(|ids| Devices::read(ids, id, 0))
        } else {
            Devices::default()
        };
        let mut info = Info::disconnected(list.count);
        let Some(pad) = current.filter(|p| list.ordinal != 0 && p.connected()) else {
            if let Some(m) = meter {
                *m = Meter::default()
            }
            return info;
        };
        info.connected = true;
        info.instance = id;
        info.ordinal = list.ordinal;
        info.start_held = pad.start();
        info.name = pad.name();
        info.sample(
            pad.preview(),
            zone,
            right_role,
            meter.unwrap_or(&mut Meter::default()),
        );
        info
    })
}
pub(crate) fn preview(device: u32, zone: i32) -> Info {
    monitor(
        device,
        zone,
        i32::from(if direct() { layout().right } else { OFF }),
        None,
    )
}
pub(super) fn describe(device: u32) -> Info {
    preview(
        device,
        if direct() {
            i32::from(layout().deadzone)
        } else {
            25
        },
    )
}

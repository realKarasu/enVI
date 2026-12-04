//! Extra trainer features: persistent quick garage (saved vehicles), auto-repair & clean,
//! vehicle flight, traffic ram, and player super jump.

use alloc::format;
use alloc::rc::Rc;
use alloc::string::String;
use core::cell::RefCell;

use viper::__private::rt::keys::{self, KeyState};
use viper::__private::rt::math;
use viper::{controls, Flow, Game, Key, Model, Result, TaskId, Vec3};

/// Number of persistent saved-vehicle garage slots.
pub const GARAGE_SLOTS: usize = 3;

#[derive(Default)]
pub struct ExtrasState {
    pub status: String,
    pub version: u32,
    pub auto_repair: bool,
    pub veh_flight: bool,
    pub traffic_ram: bool,
    pub super_jump: bool,
    pub last_menu_tick_ms: u64,
    last_repair_ms: u64,
    last_jump_ms: u64,
    jump_was_down: bool,
    flight_heading: Option<f32>,
    timer: Option<TaskId>,
}

pub type Shared = Rc<RefCell<ExtrasState>>;

impl ExtrasState {
    fn any_loop(&self) -> bool {
        self.auto_repair || self.veh_flight || self.traffic_ram || self.super_jump
    }
}

pub fn set_status(st: &Shared, text: String) {
    viper::log!("extras: {text}");
    let mut s = st.borrow_mut();
    s.status = text;
    s.version = s.version.wrapping_add(1);
}

fn garage_key(slot: usize) -> String {
    format!("garage.{}", slot + 1)
}

/// Reads a saved vehicle `(model, display_name)` from `g.store()`.
pub fn saved_vehicle(g: &Game<'_>, slot: usize) -> Option<(Model, String)> {
    let raw = g.store().get(&garage_key(slot))?;
    let (hex, name) = raw.split_once('|')?;
    let hash = u64::from_str_radix(hex.trim_start_matches("0x"), 16).ok()?;
    Some((Model::from_hash(hash), String::from(name)))
}

/// Saves the player's current vehicle into `slot`.
pub fn save_current_vehicle(g: &Game<'_>, slot: usize, name: &str) -> Result<String> {
    let me = g.player()?;
    let v = me.vehicle()?.ok_or(viper::Error::Refused("get in a vehicle first"))?;
    let model = v.model()?;
    let clean_name = name.replace('|', " ");
    let val = format!("{:016x}|{clean_name}", model.hash());
    let store = g.store();
    store.set(&garage_key(slot), val)?;
    store.save()?;
    Ok(format!("Saved {clean_name} to Garage {}", slot + 1))
}

/// Clears a saved vehicle slot.
pub fn clear_saved_vehicle(g: &Game<'_>, slot: usize) -> Result<String> {
    let store = g.store();
    store.remove(&garage_key(slot));
    store.save()?;
    Ok(format!("Garage {} cleared", slot + 1))
}

fn ensure_loop(g: &Game<'_>, st: &Shared) {
    let need = st.borrow().any_loop();
    if !need {
        if let Some(id) = st.borrow_mut().timer.take() {
            g.cancel(id);
        }
        return;
    }
    if st.borrow().timer.is_some() {
        return;
    }
    let st_c = st.clone();
    let id = g.every(35, move |g| {
        tick_loop(g, &st_c);
        if st_c.borrow().any_loop() {
            Ok(Flow::Continue)
        } else {
            st_c.borrow_mut().timer = None;
            Ok(Flow::Stop)
        }
    });
    st.borrow_mut().timer = Some(id);
}

pub fn set_auto_repair(g: &Game<'_>, st: &Shared, on: bool) {
    st.borrow_mut().auto_repair = on;
    ensure_loop(g, st);
    set_status(st, format!("Auto-repair & clean: {}", if on { "on" } else { "off" }));
}

pub fn set_veh_flight(g: &Game<'_>, st: &Shared, on: bool) {
    {
        let mut s = st.borrow_mut();
        s.veh_flight = on;
        s.flight_heading = None;
    }
    ensure_loop(g, st);
    set_status(
        st,
        if on {
            String::from("Vehicle flight: on (Drive/Steer, Space/Handbrake up, Ctrl down, Shift turbo)")
        } else {
            String::from("Vehicle flight: off")
        },
    );
}

pub fn set_traffic_ram(g: &Game<'_>, st: &Shared, on: bool) {
    st.borrow_mut().traffic_ram = on;
    ensure_loop(g, st);
    set_status(st, format!("Traffic ram: {}", if on { "on" } else { "off" }));
}

pub fn set_super_jump(g: &Game<'_>, st: &Shared, on: bool) {
    {
        let mut s = st.borrow_mut();
        s.super_jump = on;
        s.jump_was_down = false;
    }
    ensure_loop(g, st);
    set_status(st, format!("Super jump: {}", if on { "on" } else { "off" }));
}

fn tick_loop(g: &Game<'_>, st: &Shared) {
    let now = g.now_ms();
    let (auto_repair, veh_flight, traffic_ram, super_jump, menu_open) = {
        let s = st.borrow();
        let open = s.last_menu_tick_ms != 0 && now.saturating_sub(s.last_menu_tick_ms) < 200;
        (s.auto_repair, s.veh_flight, s.traffic_ram, s.super_jump, open)
    };
    let Ok(me) = g.player() else { return };
    let veh = me.vehicle().ok().flatten();

    if let Some(ref v) = veh {
        if auto_repair {
            let due = now.saturating_sub(st.borrow().last_repair_ms) >= 250;
            if due {
                let _ = v.repair();
                let _ = v.set_dirt(0.0);
                st.borrow_mut().last_repair_ms = now;
            }
        }

        if veh_flight {
            tick_vehicle_flight(g, v, st, menu_open);
        }

        if traffic_ram {
            tick_traffic_ram(g, v);
        }
    } else if veh_flight {
        st.borrow_mut().flight_heading = None;
    }

    if super_jump && veh.is_none() && !menu_open {
        tick_super_jump(g, &me, st, now);
    }
}

fn tick_vehicle_flight(g: &Game<'_>, v: &viper::Vehicle<'_>, st: &Shared, menu_open: bool) {
    let ent = v.entity();
    let mut heading = match st.borrow().flight_heading {
        Some(h) => h,
        None => v.heading().unwrap_or(0.0),
    };

    let (mut thrust, mut steer, mut vert, mut turbo) = (0.0f32, 0.0f32, 0.0f32, false);
    if !menu_open {
        let kb = keys::read_game_keyboard();
        let accel = controls::value(g, controls::VEH_ACCELERATE) - controls::value(g, controls::VEH_BRAKE);
        if accel.abs() > 0.08 {
            thrust = accel.clamp(-1.0, 1.0);
        } else {
            if kb.is_down(Key::W) || kb.is_down(Key::Z) {
                thrust += 1.0;
            }
            if kb.is_down(Key::S) {
                thrust -= 1.0;
            }
        }

        let lr = controls::value(g, controls::VEH_MOVE_LR);
        if lr.abs() > 0.08 {
            steer = lr.clamp(-1.0, 1.0);
        } else {
            if kb.is_down(Key::D) {
                steer += 1.0;
            }
            if kb.is_down(Key::A) || kb.is_down(Key::Q) {
                steer -= 1.0;
            }
        }

        if kb.is_down(Key::Space) || kb.is_down(Key::E) || controls::pressed(g, controls::VEH_HANDBRAKE) || controls::pressed(g, controls::JUMP) {
            vert += 1.0;
        }
        if kb.is_down(Key::Ctrl) || controls::pressed(g, controls::DUCK) {
            vert -= 1.0;
        }
        turbo = kb.is_down(Key::Shift) || controls::pressed(g, controls::SPRINT);
    }

    // Yaw rate ~2.2 rad/s at 35 ms tick (~0.077 rad/tick).
    heading = math::wrap_angle(heading - steer * 0.075);
    st.borrow_mut().flight_heading = Some(heading);

    let speed = if turbo { 68.0 } else { 32.0 };
    let v_speed = if turbo { 28.0 } else { 15.0 };
    let fwd = math::forward(heading);
    // Small +0.35 m/s hover bias keeps gravity from pulling the car down between ticks.
    let vel = Vec3::new(fwd.x * thrust * speed, fwd.y * thrust * speed, vert * v_speed + 0.35);

    let _ = ent.activate_physics();
    let _ = ent.set_basis(math::basis(heading));
    let _ = ent.set_velocity(vel);
}

fn tick_traffic_ram(g: &Game<'_>, v: &viper::Vehicle<'_>) {
    let ent = v.entity();
    let Ok(my_pos) = ent.position() else { return };
    let Ok(my_vel) = ent.velocity() else { return };
    if my_vel.length() < 4.0 {
        return;
    }
    let Ok(nearby) = g.nearby_vehicles(10.0) else { return };
    let my_addr = ent.address();
    let mut rammed = false;
    for other in nearby {
        let oe = other.entity();
        if oe.address() == my_addr {
            continue;
        }
        let Ok(opos) = oe.position() else { continue };
        let diff = opos - my_pos;
        let dist = diff.length();
        if dist > 0.1 && dist < 7.5 {
            let dir = diff * (1.0 / dist);
            let push = Vec3::new(dir.x * 38.0 + my_vel.x * 0.6, dir.y * 38.0 + my_vel.y * 0.6, 10.5);
            let _ = oe.activate_physics();
            let _ = oe.set_velocity(push);
            rammed = true;
        }
    }
    if rammed {
        // Keep our own car intact and rolling through traffic.
        let _ = v.repair();
    }
}

fn tick_super_jump(g: &Game<'_>, me: &viper::Player<'_>, st: &Shared, now: u64) {
    let kb = keys::read_game_keyboard();
    let down = kb.is_down(Key::Space) || controls::pressed(g, controls::JUMP);
    let rising = {
        let mut s = st.borrow_mut();
        let was = s.jump_was_down;
        s.jump_was_down = down;
        down && !was && now.saturating_sub(s.last_jump_ms) >= 450
    };
    if !rising {
        return;
    }
    let ent = me.entity();
    let Ok(vel) = ent.velocity() else { return };
    let fwd = math::forward(me.heading().unwrap_or(0.0));
    let boost = Vec3::new(vel.x + fwd.x * 4.5, vel.y + fwd.y * 4.5, vel.z.max(0.0) + 15.5);
    if ent.set_velocity(boost).is_ok() {
        st.borrow_mut().last_jump_ms = now;
    }
}

# Diesel engines

| Script | Engine |
| --- | --- |
| `01_i4_19_tdi.mr` | 1.9 L inline-4 car turbo diesel: 79.5 × 95.5 mm, 19.5:1, idle 850 rpm, governed at about 4700 rpm |
| `02_i6_59_truck.mr` | 5.9 L inline-6 truck turbo diesel: 102 × 120 mm, 17.5:1, idle 750 rpm, governed at about 2850 rpm |

To run one, import it in `assets/main.mr` instead of the default engine:

```
import "engines/diesel/02_i6_59_truck.mr"
```

## How a diesel differs here

- **Air-only intake, no throttle.** `intake(premix_fuel: false, idle_throttle_plate_position: 0.0, ...)`. The intake carries no fuel, and its plate is always open.
- **Injection pump instead of an ignition module.** `diesel_injection_pump(...)` is wired the way an ignition module is (ignition wires, `connect_wire` with the firing order). Each event starts an injection into the cylinder:
  - `timing_curve` is the start of injection (before TDC) against rpm.
  - `full_load_fuel` is the fuel mass per injection at full pedal against rpm, so it sets the torque curve.
  - The pedal sets the share of that fuel.
  - A low-idle governor (`idle_speed`, `idle_governor_gain`) holds idle with no pedal.
  - A high-idle governor (`governed_speed`, `governor_droop`) takes the fuel away at the top. A diesel has no spark limiter.
- **Compression ignition.** The injected fuel lights by itself once the ignition-delay integral reaches 1 (Livengood–Wu, with a Wolfer delay τ = a·(P/1 atm)^-n·exp(T_a/T)). Part of what was injected during the delay burns at once: that premixed spike is the diesel clatter. The rest burns as fast as it mixes with the air, at a rate scaled by the in-cylinder turbulence.
- **`diesel_fuel()`.** C12H23 with its own stoichiometry (71 O2 : 4 fuel) and ignition-delay constants. The delay constant `a` is calibrated to the simulator's compression temperatures, which run lower than a real engine's because its wall heat loss is large.

The AFR gauge shows the air/fuel ratio of each cylinder's last injection. That is very lean at idle and around 30:1 at full pedal.

The turbochargers are a sound model, as on the 2JZ-GTE: the engine breathes at atmospheric pressure. For that reason `full_load_fuel` is held to what unboosted air can burn.

`tools/engine_render` can run these without the UI:

- `--scenario free` takes the dynamometer off. The engine cranks, idles, revs to its governor and drops back to idle.
- `--scenario diesel` is a dynamometer pull through a diesel's rev range.

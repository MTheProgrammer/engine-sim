# Sports cars

| Script | Engine |
| --- | --- |
| `dodge_viper_gts.mr` | Dodge Viper GTS (1996-2002), 8.0 L 90° V10: 4.00 × 3.88 in, 9.6:1, shared crank pins, so it fires unevenly (54° / 90°); redline 6000 rpm |
| `lamborghini_diablo_vt.mr` | Lamborghini Diablo VT 6.0 (2000-01), 6.0 L 60° V12: 87 × 84 mm, 10.7:1, fires every 60°; redline 7500 rpm |
| `porsche_911_turbo.mr` | Porsche 911 Turbo (996, 2000-05), 3.6 L flat-six: 100 × 76.4 mm, 9.4:1, a turbocharger per bank; redline 6750 rpm |
| `subaru_ez30.mr` | Subaru EZ30 (2004-09, often called EZ30R; Legacy 3.0R spec.B), 3.0 L flat-six: 89.2 × 80 mm, 10.7:1; redline 7000 rpm |

To run one, name it on the command line (`engine-sim-app assets/engines/mcg-sports-cars/dodge_viper_gts.mr`), or import it
in `assets/main.mr` instead of the default engine.

The first three are made for their sound, not for their torque: at full throttle on the dynamometer the Viper reads up to about
950 Nm (the real engine makes 664 Nm) and the Diablo up to about 890 Nm (620 Nm). The 911's turbochargers are heard but
do not feed the engine, so it makes about 430 Nm (560 Nm).
The EZ30 is brought to its published torque by its burning efficiency: 304 Nm at 4200 rpm (297 Nm) and 248 Nm at 6600 rpm
(260 Nm).

## Where the numbers come from

Published or measured on the real parts:
- **Viper**: bore, stroke and compression ([Wikipedia](https://en.wikipedia.org/wiki/Viper_engine)); the cam, the port
  flow of the stock head, the primary and pipe diameters (measurements posted on the
  [Viper Club of America's forum](https://www.viperclub.org/)). The primaries' lengths are estimates.
- **Diablo**: bore, stroke and compression ([lambocars.com](https://www.lambocars.com/diablo-vt-6-0-specs-performance/)),
  firing order ([Wikipedia](https://en.wikipedia.org/wiki/Lamborghini_V12)).
- **911 Turbo**: compression and boost
  ([Supercar Nostalgia](https://supercarnostalgia.com/blog/porsche-911-turbo-996)), bore and stroke (those of the
  [GT2](https://www.ultimatecarpage.com/spec/1710/Porsche-996-GT2.html), the same block), rod length (vendors'
  catalogues). The firing order is the classic Porsche flat-six's.
- **EZ30**: bore, stroke, compression, power and torque
  ([Wikipedia](https://en.wikipedia.org/wiki/Subaru_six-cylinder_engines)), firing order and chains
  ([mymotorlist.com](https://mymotorlist.com/engines/subaru/ez30/)), cam durations and overlap
  ([australiancar.reviews](https://australiancar.reviews/?p=52490)), rod length
  ([an aftermarket rod's](https://www.possumbournemotorsport.com/ppm-subaru-ez30-h6-ultimate-i-beam-connecting-rod)),
  exhaust port and manifold ([stainlessheaders.com](https://stainlessheaders.com/subaru-ez30r-custom-header-kit-6148)),
  redline ([Motor-Fan](https://motor-fan.jp/article/1316105/)), gears
  ([J-Spec Auto](https://jspecauto.com/product/low-mileage-subaru-legacy-spec-b-ty856wbeaa-6-speed-transmission/)).

Estimates: masses, runners, ignition timing, the cams of the Diablo and the 911, and the lifts of the EZ30's. The port
flow of those three is that of `atg-video-2/10_lfa_v10.mr`.

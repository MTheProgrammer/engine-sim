# Engine Simulator

> **About this fork.** This is a fork of [ange-yaghi/engine-sim](https://github.com/ange-yaghi/engine-sim), the
> open-source release of Engine Simulator by **Ange Yaghi** (AngeTheGreat), Copyright 2022, MIT licensed (see
> [LICENSE](LICENSE)). All credit for the simulator goes to him; please support his work and the
> [Engine Simulator community edition](https://github.com/Engine-Simulator/engine-sim-community-edition).
>
> This fork starts from upstream `85f7c3b` and no longer tracks it. What it adds:
>
> - **More of the engine's sound**: combustion noise through the block (a diesel's clatter), its valves, pistons and
>   timing drive, the intake, an exhaust muffled by its turbine (an open wastegate lets more past), and an idle that is
>   quieter than full load. Each has a setting in the engine scripts (`block_volume`, `mechanical_volume`,
>   `intake_volume` and `leveling` of `engine`, `exhaust_muffling` of `turbocharger`) and a key in the application
>   (J, 6, K, L, O + scroll).
>   The timing drive has a level and a pitch of its own: `timing_volume` (8 + scroll) and `timing_teeth`, the teeth on
>   the crankshaft. A chain is faint (the default), a belt almost silent, gears whine.
> - **More of the engine drawn**: the timing drive (`timing_drive` of `engine`: `"belt"`, `"chain"` or `"gears"`, with its
>   `timing_teeth`), intake and exhaust pipes, turbochargers with their intercooler, and a diesel's injection pump and
>   injector. They move with the simulation (throttle, valves, pressures, shaft speed, fuel); where they are is schematic,
>   for the scripts don't say. 9 hides them.
> - **Separate sources**: a host can take the exhaust, the intake and the engine as three streams of the same moment
>   and place each where it is on the car (`readAudioOutput` with `Synthesizer::AudioSources`; `engine_render
>   --sources PREFIX`), or their mix as before.
> - **Exhaust pipes**: the pressure waves in the headers, collector and tailpipe are simulated for their sound: the
>   resonances of the pipes, the rhythm of unequal headers, the rasp and hiss under load (`pipe_volume` of `engine`,
>   `tailpipe_length` of `exhaust_system`; 7 + scroll).
>   The hiss follows from the speed of the gas and the size of the pipe (Lighthill's law of jet noise).
>   With `pipe_tuning: 1` of `exhaust_system` they also act back on the cylinders, so that the lengths of the pipes
>   shape the torque (off by default; it overstates the losses of engines with a long valve overlap, such as the LFA).
>   `engine_torque new.mr --stock old.mr` prints what a changed exhaust does to the torque curve, as a ratio by rpm.
> - **Cost**: 8 steps of the gas flow are made in each simulation step. `setFluidSimulationSteps` (`--gas-steps N` of
>   `engine-sim-app` and `engine_render`) sets fewer, also while an engine runs: 4 cost about a third
>   less, for engines that are heard from afar, and change the mean torque by up to 2%. An engine that is simulated at a
>   low rate has long gas steps already: the Ferrari 412 T2 (5000 Hz) loses 10 to 20% at low and middle speeds.
> - **Engine dimensions**: compression ratios, bores and pipe sizes of the bundled engines are those published for the
>   real ones where there are any; the scripts say which are estimates.
> - **The overrun**: with the throttle shut an air valve holds some pressure in the manifold (`overrun_pressure` of
>   `intake`), charges too thin to burn misfire, and their fuel crackles in hot headers (`afterburn` of
>   `exhaust_system`; P + scroll).
> - **Turbochargers**: a turbine and a compressor on one shaft, moving a conserved mass of gas; spool, wastegate or
>   variable geometry, blow-off valve or compressor surge, their sound, and real boost for an intake that draws
>   from one (`turbocharger` in scripts; `assets/engines/diesel/03_vw_passat_19_tdi_afn.mr`,
>   twin: `assets/engines/atg-video-2/03_2jz_gte.mr`).
> - **Diesel engines**: compression ignition, an injection pump with idle and high-idle governors
>   (`assets/engines/diesel/`).
> - **Sports cars**: a Dodge Viper GTS, a Lamborghini Diablo VT, a Porsche 911 Turbo and a Subaru EZ30
>   (`assets/engines/mcg-sports-cars/`).
> - **Headless use** as an embedded engine sound source: the simulator, synthesizer and script compiler build
>   without the GUI on macOS and Linux (`tools/engine_render` renders a script to a WAV file), the compiler needs no
>   working-directory change, and a run repeats exactly for a given seed.
> - **Faster audio**: partitioned FFT convolution (Accelerate on Apple platforms, vendored pocketfft elsewhere).
> - **Fixes** to upstream defects (leaks, an out-of-bounds write, data races in the synthesizer, the displacement
>   of radial engines, among others), four of them ported from
>   [danieljsinclair/engine-sim](https://github.com/danieljsinclair/engine-sim) (MIT).
> - **Tests that run**: unit tests and end-to-end runs of real engine scripts (`test/`, googletest), in CI in
>   release and under AddressSanitizer / UndefinedBehaviorSanitizer:
>   `cd tools/engine_render && cmake --preset release && cmake --build --preset release && ctest --preset release`
>
> - **The application on Windows, macOS and Linux**: the GUI runs on SDL2 and OpenGL 4.1 (a modified copy of
>   delta-studio in `dependencies/delta-studio/`, see its README), and takes an engine script on the command line:
>   `engine-sim-app assets/engines/diesel/03_vw_passat_19_tdi_afn.mr`. With a turbocharger the manifold
>   gauge becomes a boost gauge (`boost_units` in the script's settings: psi or kPa) and shaft speed, wastegate, exhaust
>   pressure and charge temperature join it; a diesel's ignition lamps and switch are labelled as its injection.
> - **A licence check** (`scripts/check_licenses.py`, a test): nothing that ships is GPL or LGPL, and every
>   third-party component is listed in `dependencies/licenses.toml`.
>
> The licence stays MIT.
>
> Third-party code: [pocketfft](https://github.com/mreineck/pocketfft) (BSD-3-Clause, Max-Planck-Society), vendored
> in `dependencies/pocketfft/` with its licence and one small local patch (see its README).
![Alt text](docs/public/screenshots/screenshot_v01.png?raw=true)
---
# Engine Simulator has moved!

To get the newest releases of the game, [click here](https://github.com/Engine-Simulator/engine-sim-community-edition).
---

## What is this?

This is a real-time internal combustion engine simulation **designed specifically to produce engine audio and simulate engine response characteristics.** It is NOT a scientific tool and cannot be expected to provide accurate figures for the purposes of engineering or engine tuning.

## How do I install it?

This is a code repository and might not look like other software that you're used to downloading and installing (if you're not familiar with programming). To download a ready-to-use version of the application, navigate to the [releases page](https://github.com/ange-yaghi/engine-sim/releases), find the most recent release (ex. `v0.1.5a`), click "Assets" and download the .zip file with a name that starts with `engine-sim-build`. Unzip this file, then run `bin/engine-sim-app.exe`. The simulator should then start normally.

Check out [our Frequently Asked Questions](https://github.com/ange-yaghi/engine-sim/wiki/Frequently-Asked-Questions) if you need more details.

## How do I use it?

The UI is extremely minimalistic and there are only a few controls used to interact with the engine:

| Key/Input | Action |
| :---: | :---: |
| A | Toggle ignition |
| S | Hold for starter |
| D | Enable dyno |
| H | Enable RPM hold (see below for instructions) |
| G + Scroll | Change hold speed |
| F | Enter fullscreen mode |
| I | Display dyno stats in the information panel |
| Shift | Clutch (hold spacebar at the same time to slowly engage/disengage) |
| Up Arrow | Up Gear | 
| Down Arrow | Down Gear | 
| Z + Scroll | Volume |
| X + Scroll | Convolution Level |
| C + Scroll | High frequency gain |
| V + Scroll | Low frequency noise |
| B + Scroll | High frequency noise |
| J + Scroll | Combustion noise (engine block) |
| K + Scroll | Intake sound |
| L + Scroll | Leveling (1: the exhaust is as loud at idle as at full load) |
| O + Scroll | Turbo muffling of the exhaust |
| 6 + Scroll | Mechanical noise: valves, pistons, timing drive |
| 7 + Scroll | Pressure waves in the exhaust pipes |
| 8 + Scroll | Timing drive alone (1: a chain; up to 20, for gears) |
| 9 | Show or hide the timing drive, pipes, turbochargers and injection pump |
| P + Scroll | Crackle on the overrun |
| N + Scroll | Simulation frequency |
| M | Increase view layer |
| , | Decrease view layer |
| Enter | Reload engine script |
| Escape | Exit the program |
| Q, W, E, R | Change throttle position |
| Space + Scroll | Fine throttle adjustment |
| 1, 2, 3, 4, 5 | Simulation time warp |
| Tab | Change screen |

### Using the RPM hold
The RPM hold feature will hold the engine at a specific RPM and also measure the engine's horsepower and torque at that RPM. You can enable RPM hold by pressing the `H` key. **You must then enable the dynomometer** (press the `D` key) in order for the RPM hold to take effect. To change the hold speed, hold the `G` key and scroll with the mouse wheel. The RPM hold will be shown on the `DYNO. SPEED` gauge in the lower left of the screen.

## Why is the code so sloppy?

I wrote this to demo in a [YouTube video](https://youtu.be/RKT-sKtR970), not as a real product. If you would like it to become a usable product please reach out to me or join my Discord (link can be found in the description of the aforementioned YouTube video). I use this codebase for my own purposes and so it might change frequently and without warning.

## How do I build it? (Ignore this section if you're not a developer!)
The application, the headless tools and the tests build on Windows, macOS and Linux.

### Step 1 - Clone the repository
```git clone --recurse-submodules https://github.com/MTheProgrammer/engine-sim```

### Step 2 - Install the dependencies
A C++17 compiler, CMake 3.25 or newer, Ninja, flex and Bison 3.2 or newer, SDL2, and OpenGL 4.1 at run time.
Boost and the DirectX SDK are no longer needed.

- **macOS**: `brew install cmake ninja bison flex sdl2`
- **Linux** (Debian, Ubuntu): `apt install cmake ninja-build clang bison flex libfl-dev libsdl2-dev libgl-dev`,
  and build with clang (`CXX=clang++ cmake --preset release`): the script compiler does not compile with GCC
- **Windows**: Visual Studio 2022, `vcpkg install sdl2 --triplet x64-windows`, `choco install winflexbison3`

### Step 3 - Build, test and run
```
cmake --preset release
cmake --build --preset release
ctest --preset release
build/app/release/engine-sim-app
```

On macOS the system's Bison and flex are too old: add
`-DBISON_EXECUTABLE=$(brew --prefix bison)/bin/bison -DFLEX_EXECUTABLE=$(brew --prefix flex)/bin/flex -DFLEX_INCLUDE_DIR=$(brew --prefix flex)/include`
to the first command. On Windows, configure with vcpkg's toolchain file instead of the preset:
`cmake -B build/app/msvc -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`, then
`cmake --build build/app/msvc --config Release`.

`engine-sim-app` loads `assets/main.mr`, or the engine script named on the command line; `--help` lists its
options. `-DENGINE_SIM_GUI=OFF` builds only the simulator library, `engine_render` and the tests (no SDL2, no
OpenGL). A build that is to be given to other people has to carry SDL2 with it (the development build links the
one installed on the machine).

## Patreon Supporters

This project was made possible by the generous donations of the following individuals!

### Grease Monkeys

|<!-- -->|<!-- -->|<!-- -->|<!-- -->|<!-- -->|
|-|-|-|-|-|
|Devin@Hondatuningsuite|nut|Devin C Martinez|WelcomeCat|Saints Sasha|
|Ida 8858|Emily|Steelorse |Kruddy|Sgt. Fluff|
|darcuter|FatFluffyFox|Benton1234|Jim C K Flaten|The Zuck|
|Blade Skydancer|Ye' old apple|Hayden Henderson|AlphaX|Lucas Martins Bündchen|
|Jay Dog|damo|IBS-IS-CRAP|Snowy|Noah Greenberg|
|Eisberg|Brendan M.|Alex Layton|Lukas Bartee|Thibaut Dubuisson|
|The Cheeze Ity|JoeJimTom|MichaelB450|Björn|Bartdavy|
|sasha bandelier|Caleb Black|COOKIES|Andrew Cooper|asimo3089|
|Vim Wizard|Kevin Arsenault|Carl Linden|Kele Tappi|Kroklethon|
|labourateur|viperfan7|SlimmyJimmy|Jason Becker|Sascha Kamp|
|ves|Supernalboot |BeamNG|Paul Harrison|Tyler Russell (Nytelife26)|
|nicholas jacobs|DrDotMadness|AVeryPlainTyler|Zach Perez|Paul Schaefer|
|Clay Bauer|CR33DYM0N14|julien nadeau|Patt313|Philip Edwards|
|RegularRuby670|Mateusz Ładosz|FémLol Stúdió|Crazy Yany|Elden|
|Tristan Walker|Matthew McDonald|Jan-Sander Huiting|Mitchell Almstedt|Dylan Lebiedz|
|Name Here|LoganBoi FNAF|Epic Randomness|MrPiThon|mike |
|dung|Alvaro ArroyoZamora|Skinna Godwin|BeppoBarone|レナVA|
|Sabata |Brady Fulham|Powerpuncher |NK10K|Gavin Osowski|
|Orbitstrider|Steven Doyle|Jaksu2696|Toni |Devin Abolins|
### Tuners

|<!-- -->|<!-- -->|<!-- -->|<!-- -->|<!-- -->|
|-|-|-|-|-|
|Boosted Media|Matthew McLennan|Venican|Lyan le Golmuth|Alberto R.|
|BetaToaster|Akira Takemoto|J Anderson|Apolly007|LexLuther|
|xilophor|Robert K|viktor lind|Adrian Kucinski|sarowie .|
|Chris Fischer|Marlod|Chase Hansen|Aidan Szalanski|Andrew Taylor|
|Jason Hwang|Juuso Natunen|Ian Moss|PickleRick |Beljim46|
|RSOFT92|UCD|Sped|OldManJenkins|James Hart|
|Kalle Nilsson|XxBrasta455xX |Colin Sandage|Dakota Mackinnon|Carter Kopp|
|Jakub Kozak|CJ Plessas|Loizeau|Charles Mills|YellowLight|
|Didrik Esbjug|Alessandro Dal Pino|Carter Williams|Robert D|Cadence Plume|
|BLANK|Provenance EMU|Dylan Engler|Nathan Rojas|Cornelius|
|Acid|larsloveslegos|Maxime Desages|GM|BreadForMen|
|Devin Freeman|Lieven RYCKEBOER|Amelia Taylor|Jelle Plukker|sodmo |
|Jimmy Briscoe|Cirithor|Martin .K|DMartland|Lucas Diem|
|Richard Budíček|Jack Sheppeard|Meemen|Anderson Huynh|NPException|
|Mattia Villa|C|AIDAN POWELL|Brenn_the_Otter|Lane Mosier|
|Ceze |oranjest1|Jw|ISON |Mathew Graham|
|MACHINA|John Crowell|Asher Blythe|Cronos Skies|Matt Amott|
|CpTKugelHagel|Simon Krayer|Caleb Bek|Monster Man25|GeneralMoineau|
|EsuKurimu|Caleb Sartin|Jared L.|Hunter Wood|Ben Poole|
|Steven Victoria|Jordan Zondlak|Agelessgod|Christopher Fahs|Jonathan Vincent|
|Dalton Guillot|Simon Stojanovic|Andrew Urbanczyk|deniaL|Tyler Hughes|
|vPam |Justin Kruithof|Curtis C Coomber|Sawyer Clark|Mike Hart|
|Ciro Rancourt|Miles Guo|Rewind |E=mc^2|Keaton Call|
|J.Es|Jeremy B|Chance Hall|Jack Tompkins|Race Sim Studio|
|Quentin ZAOUI|Floyd Henderson|James Haylow|Milkshiekh |Wyatt Todd|
|User 2820|Leon Schutte|CYBERBUG_JR|sebiii|Keegan|
|Victor Cosiuga|Rolly !|Elias Pettersson|Tyson Makovec|Bill McDermott|
|Phontonic|Simon Armstrong|avec |KidozyGAME (Dead)|Stephan Cote|
|Justin Biggerstaff|Jabba Jubba|notD34THNIGHT|Inventor|Wesley Bear|
|Supersonic2510|Pixel|Simon Bernhardt|Bas Vangermeersch|ToyotaCipra|
|kyle crawford|ApatheticWood|Ben Vaughn|Erich Westhoven|Zack Myers|
|Tbjoern|Vetle Høgås|Derek Thom|Aaron Beck||
### Junior Mechanics

|<!-- -->|<!-- -->|<!-- -->|<!-- -->|<!-- -->|
|-|-|-|-|-|
|Karol Szép|Leon Jordan|Nathan Higginson|Patrick F|Samuel Picard|
|Alexander Fritsch|Lucas Scarpi|Jack Humbert|G2Eneko|SweCreations|
|Marius Becker|Cedric Wille|infernap12 |Julian Dinges|Wamuthas|
|Alex Mason|Hawar Karem|Melonenstrauch|Jacek Dębski|Alex Eastman|
|Darren Taing|Po Wang|Giorgio Iannucci|Levis|Eden|
|Alin Chiparatu|Arjun Mandakath|A.M. |Dylan Ryan|Noah Entrekin|
|GT130|Josh D|generic|Henrik Cohrs|Nic Yetter|
|Dan Fredriksen|153AN1MJ|Rasmus|EpicEcho|Kaur Hendrikson|
|Maddox Partridge|L33TIFY_|Zack Fletcher|teiiio|Mike Zaite|
|Evan Sonin|Christopher Zimmerman|PrefacedVase |funtomr|Triton Alabaster|
|appelpie|Julien Ferluc|AnomalousFerret_|Miles Orozco|Spencer Teeter|
|ThatCanadian|Harry Prabowo|Dylan Rogerson|Jaedyn Allen|Zephyr Sefira|
|Alexander Stone|Mason Little|Wojciech Czop|ryzen5 |Kosta Diamantis|
|Karol Stodolak|Tim van der Linde|Loïc Ruttner|jonthefuzz|AsgarK|
|James Morgan|Elijah |1ntl|Tobias Johansson|Mome |
|P|SOPA_|Shingekuro|Sean King|Russell Marsh|
|Alyx Ranas|Naters305 |ChrisakaMrXD |Nic |sean|
|Zach Hagedorn|Jhon lenon|Everett Butts|Kyan|ranger Nation|
|Hiago Oliveira|Texi|MrRhody|Inglorious Bastard|Marty Mitchell|
|Justin Chao|ManuelS|Cornelius Rössing|Pedro Freire|Anthony Stuart|
|Hubba Nubba|Skychii|Joe Underwood|Xander_|Notbigdank|
|Sander D.|Lars Joosten|Danksa|Metrostation |Myles Wommack|
|Derrick Sampson|Corey Hannen|Matteo La Corte|Octothorp Obelus|David Baril|
|Soyuz Kafire|Ivan Coha|BigElbowski|Apolepth|Julian Krad|
|David Soulieres|Eric Huang|Léo Vias|Riccardo Mariani|Vic Viper|
|Shinkaaaa|Mumaransa |Michael Banovsky|Hendrik Voss|Inverted Blackhat|
|skipyC |Tobias Moor|jaky3 .|Clément LEGRAND|Ian C. Simpson|
|Challier|Jan Przemysław Drabik|Dsand23|Smooth DLX|The German Dude|
|CrazyEagle |Jordon Goodman|HenryWithaG .|Oscar Krula|Brayden Moore|
|Steven|Nall Wolfert|papajonk|Andrew|Ben Kingston|
|Julian Vogl|Maxime Lubrano|MrMekouil|Doudimme|Jacob Hultberg|
|Nolan Orloff|Mike|tobi9899 |Danila Frolkin|Xecotcovach|
|Aj|Carcar404|John Martin|Dominik Greinert|Lukas Stadler|
|Oliver Yang|sonax51|Marcel Kliment|Chris|David Rush|
|LethalVenom13|Dave Osterhoff|Anto1709|Ben|Morgan Munroe|
|Ivor Forrest|Sam Hopkins|Atte |Dax |William Bergström|
|homelessmeme|Thanleft|Zaxerg |Robeloox|Maximilian-Lukas Marz|
|Morgn|Seth Monteleone|playfulmean videos|Lanimations LA|Bram G|
|Benoit Fournier|Bernar Lepiller|Nicolas Baur|the |Snekers|
|Darkmount|Tobiasz Michalik|Aidas Ri|Daniel Postler|Skim_Beeblez|
|Impetus|Thunderbird324|Fred Joss|Krzysztof Radowski|Azerrty|
|Harrison Speck|Matt Baker|BigLynch|Markus Pelto|IMBIBE|
|James L Plummer|Rose Giles|Jonas Brekka|HASTRX|Lepoucehumain|
|Naomi Humin|qkrrudgks|Johann Gross|Janis Knappich|WhatTheDuck|
|테루|Glimple Bort|Jacob Tudisco|Tanner|Julian kaspi|
|nathan gould|Randal Rainis Kruus|Beppierre|Craig Martin|Thomas Bukovsky|
|Colaxe|Robert Oram|Matsuy15 L|Kacpe|Alex Sedlic|
|Mark Benson|Mhenn!|Anders Nelson|Dingus|Rustle|
|Marco Schulz|stratum |brochier gabriel|Thomas|brody of hillcountry|
|Thomas Afford|Brody Blaskie|Martien Gaming|Adrien MC|William A Grubbs|
|Trevo Ph.D.|Donovan Gibson|Polish R3t4rd|Keith Price|LAWL CAKE|
|Rhien Schultz|FireThrow13|Seraphim|Titus Standing|Matt Miklos|
|B Dub|Jonathan Ekman|Al Pomeroy|Vestii|Wil|
|adrian|Airatise|TJ Sinkoski|Shotts SilverStone|Reagan Carbaugh|
|WarAestheticsRebooted|Aidan Case|Casey Bryant Goodwin|Konrad|Adam Larcher|
|Kazar Xin Xiao|Riccardo Marcaccio|William S.|Francis Filion|Loïc |
|Kenny Deane|Blackspots|mike |MXT|Joshua Gibson|
|milky boi|Hagen|gunmaster929 |jgvan |Benny 282|
|Sean Wehner|Christian Poole|Ethan|Tsukiyama Shuu|Ooof_uhhh_haah|
|sano ken ch|Diego Martinez|Chuck|GalaxyFrogs|TheGeForce |
|Chriphost|Carthage|Greg L|Chipskate|Muhammed Mehmood|
|Hamilton Sjoberg|Amina Moh|vSiiFT|Jeremy Wren|Esteban Acosta|
|John A Ullenberg|Michael Morozov|Andrew Webberley|Nathaniel Lim|Aaron Ksicinski|
|Apocalypt|Josh batuzich|Ed|Hunter |Gene Brockoff|
|Redheadspellslinger.|Pablo Magariños|Nilz|Jose Manuel Silva Calvo|AJ|
|Ethan Wille |Aurora|Derek Shunia|Jan|Nope Mircea|
|Giancarlo Cestari|Tanner Edge|brad.|Connor Merrick|Martin Scholer|
|Deppy|Dan Smith|Tyson |Jac Comeau|Itemfinder |
|Tischer Games|Pedro Henrique|BeenWashedUp|martin wolff|Kurt Houben|
|Thomas Onslow|Brendan Puglisi|Kai Anquetil|Rudolph Ignatenko|CloudHackIX|
|Zach Carreau|Jonathan Vanderlyn|Krobivnov|ienergy|Leifster|
|Mikael Kaaronen|Glen|H.Helsing|ange|The Nobles|
|Johnathan Johnson|Juha Merentie|Jim Fares|Tom Marshall|Superferrariman|
|Zakary Zisa|JustTy|晟道 杜|Dnialibr Williams|Takumi Fujiwara|
|Koen van Hal|Jonathan Hill|Marco Siciliano|Kevindosenfutter|Angry Prawn|
|Natharic 67|Rafael Monteiro|Jacob Ashline|ChironTheFloof|Caleb Dauphinee|
|Tony |Zac L|AlainMoto FPV|eirik johan johnsen|Elderet|
|Miles Longmore|lemon head|Viccy|Casey|Kajetan Cupa|
|Conejero00|Bill Gricko|A cow wearing a turban|Danni Nowicki|Udo Schmidt|
|Tyler Swords|Constellation Gaming|Manimo|valentine|Jules Schattenberg|
|Brandon Crotts|Philipp Popetschnigg|Tiziano Della Fazia|goodgamer1109|Joshua Thomas|
|Jeff Testa|Avery Snyder|Josh Kern|Triptagram|Bayon Antoine|
|Iván Juárez Núñez|Amery Martinat|ElArGee|Cory Green|lucas Di lorenzo|
|Caleb Sandersier|||||

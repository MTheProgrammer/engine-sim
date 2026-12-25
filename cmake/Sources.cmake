# The simulator core (no UI, no application): the one list of its sources, for the root build and the headless
# build (tools/headless). Include it after setting ENGINE_SIM_ROOT to the repository root.
#
#   ENGINE_SIM_CORE_SOURCES   src/*.cpp of the core, absolute paths
#   ENGINE_SIM_CORE_HEADERS   include/*.h of the core, absolute paths (for IDE projects)

set(ENGINE_SIM_CORE_NAMES
    audio_buffer camshaft combustion_chamber connecting_rod convolution_filter crankshaft cylinder_bank
    cylinder_head delay_filter derivative_filter direct_throttle_linkage dynamometer engine engine_layout engine_noise exhaust_pipes
    exhaust_system feedback_comb_filter filter fuel function gas_system gaussian_filter governor ignition_module
    impulse_response injection_pump intake jitter_filter leveling_filter low_pass_filter part piston
    piston_engine_simulator simulator sparse_sle_solver standard_valvetrain starter_motor synthesizer throttle transmission
    turbo_sound turbocharger utilities valvetrain vehicle vehicle_drag_constraint vtec_valvetrain)

set(ENGINE_SIM_CORE_HEADER_NAMES
    adaptive_volume_filter application_settings audio_buffer butterworth_low_pass_filter camshaft
    combustion_chamber connecting_rod constants convolution_filter crankshaft csv_io cylinder_bank
    cylinder_head delay_filter derivative_filter direct_throttle_linkage dynamometer engine engine_layout engine_noise exhaust_pipes
    exhaust_system feedback_comb_filter filter fuel function gas_system gaussian_filter governor ignition_module
    impulse_response injection_pump intake jitter_filter leveling_filter low_pass_filter part piston
    piston_engine_simulator preemphasis_filter random ring_buffer scs simulator sparse_sle_solver standard_valvetrain
    starter_motor synthesizer throttle transmission turbo_sound turbocharger units utilities valvetrain
    vehicle vehicle_drag_constraint vtec_valvetrain)

set(ENGINE_SIM_CORE_SOURCES)
foreach (name ${ENGINE_SIM_CORE_NAMES})
    list(APPEND ENGINE_SIM_CORE_SOURCES ${ENGINE_SIM_ROOT}/src/${name}.cpp)
endforeach ()

set(ENGINE_SIM_CORE_HEADERS)
foreach (name ${ENGINE_SIM_CORE_HEADER_NAMES})
    list(APPEND ENGINE_SIM_CORE_HEADERS ${ENGINE_SIM_ROOT}/include/${name}.h)
endforeach ()

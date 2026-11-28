# Автотесты АРМ-ШН (Qt, offscreen). Собираются из главного проекта:
#   cmake -S . -B build-tests -DARM_SHN_BUILD_TESTS=ON
#   cmake --build build-tests -j4
#   cd build-tests && QT_QPA_PLATFORM=offscreen ctest --output-on-failure
# Исходники приложения — библиотека armshn_core (главный CMakeLists.txt),
# у каждого теста — только свой файл.

set(ARM_SHN_TESTS
    r38_probe:test_r38_probe.cpp
    r40_probe:test_r40_probe.cpp
    p4_diag:test_p4_diag.cpp
    r47_seekperf:test_r47_seekperf.cpp
    r49_perf:test_r49_perf.cpp
    r54_probe:test_r54_probe.cpp
    r54_hang:test_r54_hang.cpp
    v104_bench:test_v104_bench.cpp
    mp709_relay_test:test_mp709_relay.cpp
    v105_umrec_ux:test_v105_umrec_ux.cpp
    v104_transition:test_v104_transition.cpp
    r55_probe:test_r55_probe.cpp
    r56_probe:test_r56_probe.cpp
    r57_measure:test_r57_measure.cpp
    r57_probe:test_r57_probe.cpp
    r56_diag:test_r56_diag.cpp
    r55_diag:test_r55_diag.cpp
    r53_probe:test_r53_probe.cpp
    r52_probe:test_r52_probe.cpp
    r51_probe:test_r51_probe.cpp
    r50_probe:test_r50_probe.cpp
    r49_probe:test_r49_probe.cpp
    r48_probe:test_r48_probe.cpp
    r47_probe:test_r47_probe.cpp
    r46_probe:test_r46_probe.cpp
    r45_probe:test_r45_probe.cpp
    r44_probe:test_r44_probe.cpp
    p3_diag:test_p3_diag.cpp
    r41_probe:test_r41_probe.cpp
    r39_probe:test_r39_probe.cpp
    panel_test:test_panel.cpp
    jump_test:test_jump.cpp
    channel_graph_test:test_channel_graph.cpp
    indicator_test:test_indicator.cpp
    recording_test:test_recording.cpp
    ttl_test:test_ttl.cpp
    layout_test:test_layout.cpp
    legend_shot:test_legend.cpp
    scheme_geom_test:test_scheme_geom.cpp
    viewstate_test:test_viewstate.cpp
    menu_test:test_menu.cpp
    pb_reset_test:test_playback_reset.cpp
    pb_anchor_test:test_pb_anchor.cpp
    pb_switch_test:test_pb_switch.cpp
    journal_test:test_journal.cpp
    udiag_test:test_udiag.cpp
    relay_test:test_relay.cpp
    umrec_test:test_umrec.cpp
    umrec_pb_test:test_umrec_pb.cpp
    umrec_marks_test:test_umrec_marks.cpp
    umrec_engine_test:test_umrec_engine.cpp
    round36_test:test_round36.cpp
    safety_test:test_safety.cpp
    linear_layout_test:test_linear_layout.cpp
)

foreach(entry ${ARM_SHN_TESTS})
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 file)
    add_executable(${name} ${file})
    target_link_libraries(${name} PRIVATE armshn_core)
endforeach()

# Логика обрыва кольца ВОЛС (без GUI)
add_executable(fiber_diag_test ../fiber_diag/test_fiber_diag.cpp)
target_link_libraries(fiber_diag_test PRIVATE armshn_core)

# Тесты без аргументов — в ctest; layout/recording/panel требуют
# конфиги и каталог архива (запускаются вручную)
# + замеры производительности на больших архивах (r47_seekperf,
# v104_bench, v104_transition): нужны сгенерированные архивы, в общий
# прогон не входят
set(ARM_SHN_TESTS_WITH_ARGS layout_test panel_test recording_test
    r47_seekperf v104_bench v104_transition)
foreach(entry ${ARM_SHN_TESTS})
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 name)
    if (NOT name IN_LIST ARM_SHN_TESTS_WITH_ARGS)
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 300
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endforeach()
add_test(NAME fiber_diag_test COMMAND fiber_diag_test)

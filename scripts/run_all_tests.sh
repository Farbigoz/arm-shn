#!/bin/bash
# Прогон всех автотестов АРМ-ШН (локальный Qt 5.15, offscreen).
# layout/recording/panel требуют аргументы (конфиги / каталог архива).
export LD_LIBRARY_PATH="/home/z/my-project/qtlocal/root5/usr/lib/x86_64-linux-gnu:/home/z/my-project/qtlocal/root5/usr/lib/x86_64-linux-gnu/qt5/libexec"
export QT_PLUGIN_PATH=/home/z/my-project/qtlocal/root5/usr/lib/x86_64-linux-gnu/qt5/plugins
export QT_QPA_PLATFORM=offscreen
cd /home/z/my-project/arm-shn/tests/panel_test/build_qt5 || exit 2

CFG=/home/z/my-project/test_config_v9.json
CFG_PB=/home/z/my-project/test_config_pb.json
# Свежий каталог записи для recording_test: фикстура не должна копить
# live-записи прошлых прогонов (иначе воспроизведение «видит» их и тест
# ложно считает живые данные попавшими в отображение)
RECROOT=$(mktemp -d /tmp/armshn_rec.XXXXXX)

fail=0
run() { # run <test> [args...]
    local t=$1; shift
    echo "=== $t ==="
    timeout 300 "./$t" "$@" >"/tmp/$t.log" 2>&1
    local rc=$?
    grep -v "XDG_RUNTIME_DIR\|propagateSizeHints" "/tmp/$t.log" | tail -4
    echo "rc=$rc"
    [ $rc -ne 0 ] && fail=1
}

run ttl_test
run relay_test
run r44_probe
run r45_probe
run r46_probe
run r47_probe
run r47_seekperf
run r48_probe
run r49_probe
run r49_perf
run r50_probe
run r51_probe
run r52_probe
run r53_probe
run r54_hang
run r54_probe
run r55_probe
run r56_probe
run r57_probe
run udiag_test
run umrec_test
run umrec_marks_test
run umrec_engine_test
run round36_test
run umrec_pb_test
run pb_reset_test
run pb_anchor_test
run pb_switch_test
run journal_test
run legend_shot
run scheme_geom_test
run layout_test "$CFG" "$CFG_PB"
run viewstate_test
run menu_test
run jump_test
run recording_test "$RECROOT"
run indicator_test
run channel_graph_test
run panel_test /home/z/my-project/test_pb_qt5

echo
[ $fail -eq 0 ] && echo "ALL TESTS: OK" || echo "SOME TESTS FAILED"
exit $fail

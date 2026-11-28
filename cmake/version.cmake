# Генерация arm_shn_version.h при КАЖДОЙ сборке (цель arm_shn_version):
# версия проекта + коммит git (с пометкой -dirty, если есть незакоммиченные
# правки) + дата коммита. Файл перезаписывается только при изменении —
# лишней пересборки нет.
#   cmake -DSRC=<корень> -DOUT=<файл> -DVERSION=<x.y.z> -P version.cmake
set(GIT_DESC "нет git")
set(GIT_DATE "")
find_package(Git QUIET)
if (GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --always --dirty --abbrev=7
                    WORKING_DIRECTORY "${SRC}" OUTPUT_VARIABLE _d
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _r)
    if (_r EQUAL 0 AND _d)
        set(GIT_DESC "${_d}")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" log -1 --format=%cd --date=format:%d.%m.%Y
                    WORKING_DIRECTORY "${SRC}" OUTPUT_VARIABLE _t
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    set(GIT_DATE "${_t}")
endif()
set(_content "#pragma once\n// Сгенерировано cmake/version.cmake — не редактировать\n#define ARM_SHN_VERSION \"${VERSION}\"\n#define ARM_SHN_GIT \"${GIT_DESC}\"\n#define ARM_SHN_GIT_DATE \"${GIT_DATE}\"\n")
set(_old "")
if (EXISTS "${OUT}")
    file(READ "${OUT}" _old)
endif()
if (NOT _old STREQUAL _content)
    file(WRITE "${OUT}" "${_content}")
endif()

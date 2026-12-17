cmake_minimum_required(VERSION 3.25)

project(2048 VERSION 1.0.0 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TIDE_BUILD_DESKTOP "build the QT desktop app" OFF)

add_library(game_core
    src/core/game_rules.cpp
    src/core/random_spawn.cpp
)

target_include_directories(game_core
    PUBLIC
        src/core
)

add_library(game_ai
    src/ai/board_evaluation.cpp
    src/ai/search.cpp
)

target_include_directories(game_ai
    PUBLIC
        src/ai
        src/core
)

target_link_libraries(game_ai
    PUBLIC
        game_core
)

add_executable(bench
    tools/bench/main.cpp
)

target_link_libraries(bench
    PRIVATE
        game_ai
        game_core
)

if(BUILD_TESTING)
    add_executable(rules_tests
        tests/rules_tests.cpp
    )

    target_link_libraries(rules_tests
        PRIVATE
            game_core
    )

    add_test(
        NAME rules_tests
        COMMAND rules_tests
    )

    add_executable(ai_tests
        tests/ai_tests.cpp
    )

    target_link_libraries(ai_tests
        PRIVATE
            game_ai
            game_core
    )

    add_test(
        NAME ai_tests
        COMMAND ai_tests
    )

    add_executable(bench_tests
        tests/bench_tests.cpp
    )

    target_link_libraries(bench_tests
        PRIVATE
            game_core
    )

    add_test(
        NAME bench_tests
        COMMAND bench_tests
    )
endif()

if(TIDE_BUILD_DESKTOP)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent)

    add_library(tide_desktop_components
        src/app/ai_worker.cpp
        src/app/game_controller.cpp
        src/storage/game_store.cpp
        src/ui/board_widget.cpp
        src/ui/main_window.cpp
    )

    target_include_directories(tide_desktop_components
        PUBLIC
            src
    )

    target_link_libraries(tide_desktop_components
        PUBLIC
            game_ai
            game_core
            Qt6::Widgets
            Qt6::Concurrent
    )

    add_executable(desktop
        src/main.cpp
    )

    target_link_libraries(desktop
        PRIVATE
            tide_desktop_components
    )

    if(BUILD_TESTING)
        find_package(Qt6 REQUIRED COMPONENTS Test)

        add_executable(qt_integration_tests
            tests/qt_integration_tests.cpp
        )

        target_include_directories(qt_integration_tests
            PRIVATE
                src
        )

        target_link_libraries(qt_integration_tests
            PRIVATE
                tide_desktop_components
                Qt6::Test
        )

        add_test(
            NAME qt_integration_tests
            COMMAND qt_integration_tests
        )

        set_tests_properties(qt_integration_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
    endif()
endif()

cmake_minimum_required(VERSION 3.16)
project(MoodleIntegrationTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Network Test)
enable_testing()
add_executable(tst_moodle
    tst_moodle.cpp
    ../assignmentmanager.cpp ../assignmentmanager.h
    ../moodleassignment.cpp ../moodleassignment.h
    ../moodleclient.cpp ../moodleclient.h
    ../moodlecredentials.h)
target_include_directories(tst_moodle PRIVATE ..)
target_link_libraries(tst_moodle PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Network Qt6::Test)
add_test(NAME moodle-integration COMMAND tst_moodle)

add_executable(tst_moodleui
    tst_moodleui.cpp
    ../assignmentmanager.cpp ../assignmentmanager.h
    ../moodleassignment.cpp ../moodleassignment.h
    ../moodleclient.cpp ../moodleclient.h
    ../moodlecredentials.h)
target_include_directories(tst_moodleui PRIVATE ..)
target_compile_definitions(tst_moodleui PRIVATE MOODLE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(tst_moodleui PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network Qt6::Test)
add_test(NAME moodle-ui COMMAND tst_moodleui)

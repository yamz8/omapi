cmake_minimum_required(VERSION 3.21)
project(omapi LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omapi_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omapi_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(omapi_core STATIC ${omapi_sources})
target_include_directories(omapi_core PUBLIC src)
target_link_libraries(omapi_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(omapi_core PUBLIC -Wall -Wextra)

add_executable(omapi src/main.cpp src/resources.qrc)
target_link_libraries(omapi PRIVATE omapi_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(omapi_tests tests/omapi_tests.cpp src/resources.qrc)
target_link_libraries(omapi_tests PRIVATE omapi_core Qt6::Test)
add_test(NAME omapi_tests COMMAND omapi_tests)
set_tests_properties(omapi_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# Each parallel module ships tests/module_<name>.cpp with its own main.
# A new file there needs no edit here; src/*.cpp is already picked up above.
file(GLOB module_tests CONFIGURE_DEPENDS tests/module_*.cpp)
foreach(test_src ${module_tests})
  get_filename_component(test_name ${test_src} NAME_WE)
  add_executable(${test_name} ${test_src})
  target_link_libraries(${test_name} PRIVATE omapi_core Qt6::Test)
  add_test(NAME ${test_name} COMMAND ${test_name})
  set_tests_properties(${test_name} PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endforeach()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omapi RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omapi.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omapi.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omapi)

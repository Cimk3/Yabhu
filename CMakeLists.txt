cmake_minimum_required(VERSION 3.22)
project(Yabhu VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(YABHU_BUILD_GUI "Build the Qt 6 desktop GUI" ON)
set(YABHU_HARDCODED_KEY "" CACHE STRING "Optional compile-time hardcoded key for EncryptionMode::Hardcoded")

add_library(yabhu_core src/crypto.cpp src/storage.cpp src/sql.cpp src/persistence.cpp src/yabhu.cpp)
target_include_directories(yabhu_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(NOT "${YABHU_HARDCODED_KEY}" STREQUAL "")
  target_compile_definitions(yabhu_core PRIVATE YABHU_HARDCODED_KEY="${YABHU_HARDCODED_KEY}")
endif()
if(WIN32)
  target_link_libraries(yabhu_core PRIVATE bcrypt)
endif()
if(MSVC)
  target_compile_options(yabhu_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(yabhu_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(yabhu_cli apps/cli/main.cpp)
target_link_libraries(yabhu_cli PRIVATE yabhu_core)
if(WIN32)
  target_link_libraries(yabhu_cli PRIVATE shell32)
endif()

if(YABHU_BUILD_GUI)
  find_package(Qt6 QUIET COMPONENTS Widgets)
  if(Qt6_FOUND)
    qt_standard_project_setup()
    qt_add_executable(yabhu_gui apps/gui/main.cpp)
    target_link_libraries(yabhu_gui PRIVATE yabhu_core Qt6::Widgets)
    set_target_properties(yabhu_gui PROPERTIES WIN32_EXECUTABLE TRUE)
  else()
    message(WARNING "Qt6 Widgets was not found. yabhu_gui source is provided but will not be built.")
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(yabhu_tests
    tests/unit/test_main.cpp
    tests/integration/test_engine.cpp
  )
  target_include_directories(yabhu_tests PRIVATE tests src)
  target_link_libraries(yabhu_tests PRIVATE yabhu_core)
  add_test(NAME yabhu_tests COMMAND yabhu_tests)

  add_executable(yabhu_review_tests tests/review/regression.cpp)
  target_link_libraries(yabhu_review_tests PRIVATE yabhu_core)
  add_test(NAME yabhu_review_tests COMMAND yabhu_review_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/review/data)

  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME yabhu_cli_review COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/review/cli_regression.py $<TARGET_FILE:yabhu_cli>)
  endif()

  if(TARGET yabhu_gui)
    qt_add_executable(yabhu_gui_review tests/review/gui_regression.cpp)
    target_link_libraries(yabhu_gui_review PRIVATE yabhu_core Qt6::Widgets)
    add_test(NAME yabhu_gui_review COMMAND yabhu_gui_review ${CMAKE_CURRENT_SOURCE_DIR}/tests/review/data/gui)
    set_tests_properties(yabhu_gui_review PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins"
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
      TIMEOUT 60)
  endif()

  if(MINGW)
    get_filename_component(YABHU_COMPILER_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set_property(TEST yabhu_tests yabhu_review_tests APPEND PROPERTY
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${YABHU_COMPILER_BIN}")
    if(Python3_Interpreter_FOUND)
      set_property(TEST yabhu_cli_review APPEND PROPERTY
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${YABHU_COMPILER_BIN}")
    endif()
    if(TARGET yabhu_gui_review)
      set_property(TEST yabhu_gui_review APPEND PROPERTY
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${YABHU_COMPILER_BIN}")
    endif()
  endif()
endif()

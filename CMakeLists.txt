cmake_minimum_required(VERSION 3.20)
project(StepifyLoudness LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4 /permissive- /DUNICODE /D_UNICODE)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
  # Link the MSVC runtime statically so the APO can load on systems without
  # the matching VC++ runtime installed (the audio engine must be able to
  # load this DLL inside audiodg).
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(STEPIFY_ENABLE_LOG "Enable APO debug logging to C:/ProgramData/Stepify/StepifyApo.log" ON)


add_library(StepifyApo SHARED
  src/apo/dllmain.cpp
  src/apo/StepifyApo.cpp
  src/apo/ClassFactory.cpp
  src/apo/registration.cpp
  src/apo/StepifyApo.def
)

if(STEPIFY_ENABLE_LOG)
  target_compile_definitions(StepifyApo PRIVATE STEPIFY_ENABLE_LOG)
endif()

target_include_directories(StepifyApo PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(StepifyApo PRIVATE
  ole32
  oleaut32
  uuid
  ksuser
  avrt
)

set_target_properties(StepifyApo PROPERTIES
  OUTPUT_NAME "StepifyApo"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

add_executable(StepifyTray WIN32
  src/tray/main.cpp
  src/tray/StepifyTray.rc
)

target_include_directories(StepifyTray PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(StepifyTray PRIVATE
  comctl32
  shell32
  ole32
  uuid
  shlwapi
)

set_target_properties(StepifyTray PROPERTIES
  OUTPUT_NAME "StepifyTray"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# Convenience target
add_custom_target(package_dir ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:StepifyApo>" "${CMAKE_BINARY_DIR}/dist/" 
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:StepifyTray>" "${CMAKE_BINARY_DIR}/dist/"
  DEPENDS StepifyApo StepifyTray
)

cmake_minimum_required(VERSION 3.16)
project(booknotes LANGUAGES C CXX)

if(NOT nappgui_DIR AND EXISTS "/usr/local/nappgui/cmake/nappgui-config.cmake")
  set(nappgui_DIR "/usr/local/nappgui/cmake" CACHE PATH "NAppGUI CMake package")
endif()

find_package(nappgui REQUIRED)
find_package(CURL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)

find_library(IROH_LIBRARY NAMES libiroh_c_ffi.a iroh_c_ffi PATHS "${CMAKE_CURRENT_SOURCE_DIR}/iroh" NO_DEFAULT_PATH)
if(NOT IROH_LIBRARY)
  message(FATAL_ERROR "The iroh library is missing. Run ./ask.sh and choose task 12.")
endif()

include("${NAPPGUI_ROOT_PATH}/prj/NAppProject.cmake")
include("${NAPPGUI_ROOT_PATH}/prj/NAppCompilers.cmake")

nap_config_compiler()
nap_project_desktop_app(booknotes src)

cmake_minimum_required(VERSION 3.16)

# Everything this app builds is in components/ (found by ESP-IDF without listing) and main/.
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# dependencies.lock is solved for ESP-IDF 6.1 (releases); 5.x builds use their own lock.
if(IDF_VERSION_MAJOR LESS 6)
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.idf5.lock")
endif()
# The project name is what Sentinel matches when a newer build is installed ("Update"); keep it.
project(sentinel-retro-plus)

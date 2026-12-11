cmake_minimum_required(VERSION 3.16)

include(cmake/CheckoutPaths.cmake)
check_checkout_path("${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" build
  "Configure from the repository root with 'cmake -S . -B build'.")

project(Geant4_SIMC LANGUAGES CXX)
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX "${PROJECT_SOURCE_DIR}/install" CACHE PATH "Install prefix" FORCE)
endif()
check_checkout_path("${PROJECT_SOURCE_DIR}" "${CMAKE_INSTALL_PREFIX}" install
  "Install inside the checkout only at the repository root install directory.")
# Also check --prefix overrides, honoring the actual destination when staging
# an installation with DESTDIR.
install(CODE "
  include([==[${PROJECT_SOURCE_DIR}/cmake/CheckoutPaths.cmake]==])
  check_checkout_path([==[${PROJECT_SOURCE_DIR}]==]
    \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\" install
    \"Install inside the checkout only at the repository root install directory.\")
")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(GEANT4_SIMC_BUILD_STUDIES "Build the auxiliary detector studies" OFF)
find_package(Geant4 REQUIRED ui_all vis_all)
include(${Geant4_USE_FILE})
find_package(ROOT REQUIRED COMPONENTS Core RIO Tree Hist Physics)
find_package(Threads REQUIRED)

add_subdirectory(HallC_NPS/simulation)

if(GEANT4_SIMC_BUILD_STUDIES)
  include(cmake/DetectorStudy.cmake)
  foreach(study IN ITEMS glass_prototype pbwo4 energy_resolution)
    add_subdirectory("HallC_NPS/studies/${study}/source" "studies/${study}")
  endforeach()
endif()

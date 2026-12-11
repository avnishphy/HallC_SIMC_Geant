if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  message(FATAL_ERROR "Configure from the repository root with 'cmake -S . -B build'.")
endif()

include("${PROJECT_SOURCE_DIR}/cmake/NpsSoft.cmake")
find_package(PkgConfig REQUIRED)
pkg_check_modules(CairoPdf REQUIRED IMPORTED_TARGET cairo-pdf>=1.16)

file(GLOB _dvcs_sources CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cxx"
)
add_executable(DVCS ${_dvcs_sources})
target_compile_features(DVCS PRIVATE cxx_std_17)
target_include_directories(DVCS PRIVATE include "${NPS_SOFT_ROOT}" ${Geant4_INCLUDE_DIRS})
target_link_libraries(DVCS PRIVATE
  ${Geant4_LIBRARIES}
  ROOT::Core ROOT::RIO ROOT::Tree ROOT::Hist ROOT::Physics
  NPS_SOFT::DVCS NPS_SOFT::TDVCSGlobal2
  Threads::Threads PkgConfig::CairoPdf ${CMAKE_DL_LIBS}
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # Let the SWIF worker's LD_LIBRARY_PATH take precedence over the build path
  # when it bundles the real build-tree executable and NPS_SOFT libraries.
  target_link_options(DVCS PRIVATE "LINKER:--enable-new-dtags")
endif()

# Keep the real build-tree executable at <build>/DVCS for existing callers.
# Installed DVCS starts through a launcher so NPS_SOFT is set before ROOT
# and NPS_SOFT static initializers run.
set_target_properties(DVCS PROPERTIES
  CXX_EXTENSIONS OFF
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  INSTALL_RPATH "$ORIGIN/../lib/geant4_simc"
)

set(_dvcs_runtime_macros
  vis.mac vis_setup.mac vis_overview.mac vis_face.mac vis_single.mac
  vis_sequential.mac vis_gpt.mac test.mac run_batch.mac
)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/macros")
foreach(_macro IN LISTS _dvcs_runtime_macros)
  set(_macro_source "${CMAKE_CURRENT_SOURCE_DIR}/macros/${_macro}")
  list(APPEND _dvcs_runtime_macro_files "${_macro_source}")
  configure_file("${_macro_source}" "${CMAKE_BINARY_DIR}/macros/${_macro}" COPYONLY)
endforeach()

install(TARGETS DVCS RUNTIME DESTINATION libexec)
install(PROGRAMS "${CMAKE_CURRENT_SOURCE_DIR}/scripts/dvcs-launcher.sh" DESTINATION bin RENAME DVCS)
install(FILES ${_dvcs_runtime_macro_files} DESTINATION share/geant4_simc/macros)

# These regression fixtures are built explicitly and take a scratch directory.
add_executable(test_db_credentials EXCLUDE_FROM_ALL tests/test_db_credentials.cpp)
target_compile_features(test_db_credentials PRIVATE cxx_std_17)
target_include_directories(test_db_credentials PRIVATE "${NPS_SOFT_ROOT}")

add_executable(test_output_publication EXCLUDE_FROM_ALL
  tests/test_output_publication.cpp
  src/NpsSimulationReport.cc src/NpsDetectorDisplay.cc src/dvcsGlobals.cc
)
target_compile_features(test_output_publication PRIVATE cxx_std_17)
target_include_directories(test_output_publication PRIVATE include ${Geant4_INCLUDE_DIRS})
target_link_libraries(test_output_publication PRIVATE
  ${Geant4_LIBRARIES} ROOT::Core ROOT::RIO ROOT::Tree Threads::Threads PkgConfig::CairoPdf
)
set_target_properties(test_db_credentials test_output_publication PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

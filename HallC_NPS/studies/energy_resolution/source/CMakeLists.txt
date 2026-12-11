if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  message(FATAL_ERROR
    "Configure at the repository root with 'cmake -S . -B build -DGEANT4_SIMC_BUILD_STUDIES=ON'.")
endif()

add_detector_study(NPS_Energy_Resolution energy_resolution
  macros/vis.mac macros/vis_setup.mac macros/vis_single.mac macros/vis_sequential.mac
  macros/test.mac
)

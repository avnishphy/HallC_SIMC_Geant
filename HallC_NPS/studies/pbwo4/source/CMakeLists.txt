if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  message(FATAL_ERROR
    "Configure at the repository root with 'cmake -S . -B build -DGEANT4_SIMC_BUILD_STUDIES=ON'.")
endif()

add_detector_study(NPS pbwo4
  macros/vis.mac macros/vis_setup.mac macros/vis_single.mac macros/vis_sequential.mac
  macros/v.mac macros/viss.mac macros/run.mac macros/opt.mac
  ../macros/test.mac ../macros/test2.mac ../macros/mono_11GeV.mac ../macros/mono_11GeV2.mac
)

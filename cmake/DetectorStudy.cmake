# Keep each study's macros separate. Identically named macros can have
# different physics settings, even when they look like the same test.
function(add_detector_study target study)
  file(GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc")
  add_executable(${target} "${target}.cc" ${sources})
  target_compile_features(${target} PRIVATE cxx_std_17)
  target_include_directories(${target} PRIVATE include ${Geant4_INCLUDE_DIRS})
  target_link_libraries(${target} PRIVATE
    ${Geant4_LIBRARIES} ROOT::Core ROOT::RIO ROOT::Tree ROOT::Hist
  )
  set_target_properties(${target} PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
  )

  foreach(macro IN LISTS ARGN)
    get_filename_component(name "${macro}" NAME)
    configure_file("${macro}" "macros/${name}" COPYONLY)
  endforeach()
  install(TARGETS ${target} RUNTIME DESTINATION bin)
  install(FILES ${ARGN} DESTINATION "share/geant4_simc/studies/${study}/macros")
endfunction()

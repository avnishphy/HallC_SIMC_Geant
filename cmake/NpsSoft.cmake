set(_nps_soft_default "${PROJECT_SOURCE_DIR}/NPS_SOFT")
if(DEFINED ENV{NPS_SOFT_ROOT} AND NOT "$ENV{NPS_SOFT_ROOT}" STREQUAL "")
  set(_nps_soft_default "$ENV{NPS_SOFT_ROOT}")
endif()
set(NPS_SOFT_ROOT "${_nps_soft_default}" CACHE PATH "Path to the prebuilt NPS_SOFT tree")

# Resolve both legacy Makefile libraries from the same NPS_SOFT tree.
foreach(_dir IN ITEMS "${NPS_SOFT_ROOT}" "${NPS_SOFT_ROOT}/lib")
  if(EXISTS "${_dir}/libDVCS.so" AND EXISTS "${_dir}/libTDVCSGlobal2.so")
    set(_nps_soft_library_dir "${_dir}")
    break()
  endif()
endforeach()
if(NOT _nps_soft_library_dir OR NOT EXISTS "${NPS_SOFT_ROOT}/TDVCSEvent.h")
  message(FATAL_ERROR
    "NPS_SOFT headers or libraries (libDVCS.so and libTDVCSGlobal2.so) missing under "
    "'${NPS_SOFT_ROOT}'. Run 'make -C NPS_SOFT biglib' and set -DNPS_SOFT_ROOT if needed.")
endif()

file(GLOB _nps_soft_pcms CONFIGURE_DEPENDS "${_nps_soft_library_dir}/*_rdict.pcm")
if(NOT _nps_soft_pcms OR NOT EXISTS "${_nps_soft_library_dir}/TDVCSGlobal2Dict_rdict.pcm")
  message(FATAL_ERROR
    "NPS_SOFT ROOT dictionaries missing under '${_nps_soft_library_dir}'. "
    "Build NPS_SOFT with the same ROOT environment as DVCS.")
endif()
file(STRINGS "${PROJECT_SOURCE_DIR}/NPS_SOFT/runtime-initdata.txt" _nps_soft_data_names)
set(_nps_soft_data)
foreach(_file IN LISTS _nps_soft_data_names)
  set(_path "${NPS_SOFT_ROOT}/initdata/${_file}")
  if(NOT _file MATCHES "^[A-Za-z0-9_.-]+$" OR NOT EXISTS "${_path}" OR IS_DIRECTORY "${_path}" OR IS_SYMLINK "${_path}")
    message(FATAL_ERROR "Invalid NPS_SOFT runtime data file: '${_path}'.")
  endif()
  list(APPEND _nps_soft_data "${_path}")
endforeach()

foreach(_lib IN ITEMS DVCS TDVCSGlobal2)
  add_library(NPS_SOFT::${_lib} SHARED IMPORTED)
  set_target_properties(NPS_SOFT::${_lib} PROPERTIES
    IMPORTED_LOCATION "${_nps_soft_library_dir}/lib${_lib}.so"
    IMPORTED_NO_SONAME TRUE
  )
endforeach()

install(FILES
  "${_nps_soft_library_dir}/libDVCS.so"
  "${_nps_soft_library_dir}/libTDVCSGlobal2.so"
  ${_nps_soft_pcms}
  DESTINATION lib/geant4_simc
)
install(FILES ${_nps_soft_data} DESTINATION share/geant4_simc/initdata)

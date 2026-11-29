target_sources(skeet_core PRIVATE src/rage/resolver_diagnostics.cpp)
# Identify the compiled source snapshot without rebuilding unrelated translation units.
file(GLOB_RECURSE _diagnostic_identity_inputs CONFIGURE_DEPENDS
  RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "src/*.cpp" "src/*.inc" "include/*.hpp")
list(SORT _diagnostic_identity_inputs)
set(_diagnostic_manifest "")
foreach(_source IN LISTS _diagnostic_identity_inputs)
  set(_path "${CMAKE_CURRENT_SOURCE_DIR}/${_source}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_path}")
  file(SHA256 "${_path}" _source_hash)
  string(APPEND _diagnostic_manifest "${_source} ${_source_hash}\n")
endforeach()
string(SHA256 _diagnostic_source_id "${_diagnostic_manifest}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/resolver-source-id.txt" "${_diagnostic_source_id}\n")
set_source_files_properties(src/rage/resolver_diagnostics.cpp PROPERTIES
  COMPILE_DEFINITIONS "SKEET_DIAGNOSTIC_BUILD_ID=\"${_diagnostic_source_id}\"")

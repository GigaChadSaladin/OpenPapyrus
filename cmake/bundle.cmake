# Lays the mod out the way it is installed, then zips it. Run as a script from the build (`cmake -P`), see the "Bundle the mod" section of CMakeLists.txt
#
# Inputs (-D):
#   BUNDLE_DIR         folder to fill, recreated from scratch every run
#   BUNDLE_ZIP         zip to write
#   PLUGIN_DLL         the built plugin
#   PLUGIN_PDB         its PDB. Skipped when empty (toolchains without a PDB)
#   SCRIPT_PEX         compiled script
#   SCRIPT_PSC         script source

foreach (_required BUNDLE_DIR BUNDLE_ZIP PLUGIN_DLL SCRIPT_PEX SCRIPT_PSC)
	if ("${${_required}}" STREQUAL "")
		message(FATAL_ERROR "bundle.cmake: ${_required} is not set")
	endif ()
endforeach ()

file(REMOVE_RECURSE "${BUNDLE_DIR}")
file(COPY "${PLUGIN_DLL}" DESTINATION "${BUNDLE_DIR}/SKSE/Plugins")
if (NOT "${PLUGIN_PDB}" STREQUAL "")
	file(COPY "${PLUGIN_PDB}" DESTINATION "${BUNDLE_DIR}/SKSE/Plugins")
endif ()
file(COPY "${SCRIPT_PEX}" DESTINATION "${BUNDLE_DIR}/Scripts")
file(COPY "${SCRIPT_PSC}" DESTINATION "${BUNDLE_DIR}/Scripts/Source")

# `SKSE` and `Scripts` sit at the archive root (what mod managers expect). `cmake -E tar --format=zip` writes the same standard zip, with
# forward-slash paths, on Windows and Linux. Running from the bundle folder keeps the archive paths relative
execute_process(
	COMMAND ${CMAKE_COMMAND} -E tar cf "${BUNDLE_ZIP}" --format=zip -- SKSE Scripts
	WORKING_DIRECTORY "${BUNDLE_DIR}"
	COMMAND_ERROR_IS_FATAL ANY
)
message(STATUS "Bundled ${BUNDLE_DIR} -> ${BUNDLE_ZIP}")

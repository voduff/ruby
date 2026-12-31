# Packs the mod for the version of Geode and the game that the SDK is for. A mod.json can only name one of each, so the one
# in the repository is for 2.2081, and the others are made from it.
set(package "${CMAKE_CURRENT_BINARY_DIR}/package")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/mod.json" MOD_JSON)
string(REGEX REPLACE "(\"geode\": )\"[^\"]*\"" "\\1\"${GEODE_VERSION_FULL}\"" MOD_JSON "${MOD_JSON}")
string(REGEX REPLACE "(\"win\": )\"[^\"]*\"" "\\1\"${GEODE_GD_VERSION}\"" MOD_JSON "${MOD_JSON}")
file(CONFIGURE OUTPUT "${package}/mod.json" CONTENT "${MOD_JSON}" @ONLY)
foreach(file logo.png about.md)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
        configure_file("${CMAKE_CURRENT_SOURCE_DIR}/${file}" "${package}/${file}" COPYONLY)
    endif()
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/mod.json")

# Geode looks for mod.json in the current source folder.
set(source "${CMAKE_CURRENT_SOURCE_DIR}")
set(CMAKE_CURRENT_SOURCE_DIR "${package}")
setup_geode_mod(${PROJECT_NAME})
set(CMAKE_CURRENT_SOURCE_DIR "${source}")

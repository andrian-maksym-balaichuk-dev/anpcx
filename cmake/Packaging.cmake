# What is installed beside the executable, and `cpack` for an archive with its checksum.
include_guard(GLOBAL)
include(GNUInstallDirs)

set(json_purl "pkg:github/nlohmann/json@v${nlohmann_json_VERSION}")
set(toml_purl "pkg:github/marzer/tomlplusplus@v${tomlplusplus_VERSION}")
configure_file("${PROJECT_SOURCE_DIR}/cmake/sbom.cdx.json.in" "${PROJECT_BINARY_DIR}/sbom.cdx.json" @ONLY)
install(
    FILES LICENSE THIRD_PARTY_NOTICES.txt "${PROJECT_BINARY_DIR}/sbom.cdx.json"
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" package_platform)
set(CPACK_PACKAGE_FILE_NAME "anpcx-${PROJECT_VERSION}-${package_platform}")
set(CPACK_GENERATOR TGZ)
if(WIN32)
    set(CPACK_GENERATOR ZIP)
endif()
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_VERBATIM_VARIABLES ON)
include(CPack)

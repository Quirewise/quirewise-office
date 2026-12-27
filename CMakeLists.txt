cmake_minimum_required(VERSION 3.21)
project(QuirewiseOffice VERSION 0.9.0 LANGUAGES C)

option(QUIREWISE_BUILD_SHARED "Build Quirewise libraries as shared libraries" OFF)
option(QUIREWISE_OFFICE_ABSORBED "Build the absorbed XLS/CSV/TSV and EML/HWPX providers" ON)

if(QUIREWISE_BUILD_SHARED)
    set(QW_LIBRARY_TYPE SHARED)
else()
    set(QW_LIBRARY_TYPE STATIC)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

if(NOT TARGET Quirewise::Types)
    if(QUIREWISE_TYPES_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_TYPES_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/quirewise-types")
    else()
        find_package(QuirewiseTypes CONFIG REQUIRED)
    endif()
endif()
if(QUIREWISE_OFFICE_ABSORBED)
if(NOT TARGET Quirewise::Archive)
    if(QUIREWISE_ARCHIVE_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_ARCHIVE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/quirewise-archive")
    else()
        find_package(QuirewiseArchive CONFIG REQUIRED)
    endif()
endif()
if(NOT TARGET Quirewise::Data)
    if(QUIREWISE_DATA_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_DATA_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/quirewise-data")
    else()
        find_package(QuirewiseData CONFIG REQUIRED)
    endif()
endif()

if(NOT TARGET Quirewise::Image)
    if(QUIREWISE_IMAGE_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_IMAGE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/quirewise-image")
    else()
        find_package(QuirewiseImage CONFIG REQUIRED)
    endif()
endif()
endif()
if(NOT TARGET Quirewise::Core)
    if(QUIREWISE_CORE_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_CORE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/quirewise-core")
    else()
        find_package(QuirewiseCore CONFIG REQUIRED)
    endif()
endif()

set(QW_OFFICE_EXTRAS_SOURCES)
set(QW_OFFICE_ABSORBED)
set(QW_OFFICE_SHEET_SOURCES)
if(QUIREWISE_OFFICE_ABSORBED)
    file(GLOB QW_OFFICE_EXTRAS_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/extras/*.c")
    file(GLOB_RECURSE QW_OFFICE_ABSORBED CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/v03/*.c")
    set(QW_OFFICE_SHEET_SOURCES
        src/spreadsheet_provider.c
        src/spreadsheet_reader.c
        ${QW_OFFICE_ABSORBED})
endif()

add_library(quirewise_office ${QW_LIBRARY_TYPE}
    src/office_family.c
    src/office_salvage.c
    src/docx.c
    src/docx_write.c
    src/odt.c
    src/pptx.c
    src/xlsx.c
    src/ods.c
    src/odp.c
    ${QW_OFFICE_SHEET_SOURCES})
add_library(Quirewise::Office ALIAS quirewise_office)
set_target_properties(quirewise_office PROPERTIES
    EXPORT_NAME Office
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON)
target_compile_features(quirewise_office PUBLIC c_std_11)
target_include_directories(quirewise_office
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(QUIREWISE_OFFICE_ABSORBED)
    target_include_directories(quirewise_office PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/v03/spreadsheet/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/v03/spreadsheet/src/core"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/v03/spreadsheet/src/formats/archive"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/v03/spreadsheet/src/formats/spreadsheet"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/v03/spreadsheet/src/formats/text"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/extras")
    add_library(quirewise_office_extras_impl OBJECT
        src/office_extras_provider.c
        src/office_extras_reader.c
        ${QW_OFFICE_EXTRAS_SOURCES})
    target_compile_features(quirewise_office_extras_impl PRIVATE c_std_11)
    target_include_directories(quirewise_office_extras_impl PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/extras"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(quirewise_office_extras_impl PRIVATE
        Quirewise::Core Quirewise::Types Quirewise::Archive Quirewise::Data Quirewise::Image)
    target_sources(quirewise_office PRIVATE
        $<TARGET_OBJECTS:quirewise_office_extras_impl>)
endif()

target_link_libraries(quirewise_office
    PUBLIC Quirewise::Core Quirewise::Types)
if(QUIREWISE_OFFICE_ABSORBED)
    target_link_libraries(quirewise_office PRIVATE
        Quirewise::Archive Quirewise::Data Quirewise::Image)
endif()
target_compile_definitions(quirewise_office PRIVATE QUIREWISE_OFFICE_BUILD=1)

if(MSVC)
    target_compile_options(quirewise_office PRIVATE /W4)
else()
    target_compile_options(quirewise_office PRIVATE -Wall -Wextra -Wpedantic
        -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
endif()


install(TARGETS quirewise_office EXPORT QuirewiseOfficeTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    PATTERN "internal" EXCLUDE)
install(FILES LICENSE THIRD_PARTY_NOTICES.md
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/QuirewiseOffice")
install(DIRECTORY LICENSES/ DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/QuirewiseOffice/LICENSES")
install(EXPORT QuirewiseOfficeTargets
    FILE QuirewiseOfficeTargets.cmake
    NAMESPACE Quirewise::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseOffice")

configure_package_config_file(
    cmake/QuirewiseOfficeConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseOfficeConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseOffice")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseOfficeConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseOfficeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseOfficeConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseOffice")

if(BUILD_TESTING)
    add_executable(quirewise_office_write_test tests/office_write_test.c)
    target_compile_features(quirewise_office_write_test PRIVATE c_std_11)
    target_link_libraries(quirewise_office_write_test PRIVATE Quirewise::Office)
    add_test(NAME quirewise_office_write COMMAND quirewise_office_write_test)

    add_executable(quirewise_office_test tests/office_test.c)
    target_compile_features(quirewise_office_test PRIVATE c_std_11)
    target_link_libraries(quirewise_office_test PRIVATE Quirewise::Office)
    add_test(NAME quirewise_office COMMAND quirewise_office_test)

    if(QUIREWISE_OFFICE_ABSORBED)
    add_executable(quirewise_office_extras_test tests/office_extras_test.c)
    target_compile_features(quirewise_office_extras_test PRIVATE c_std_11)
    target_compile_definitions(quirewise_office_extras_test PRIVATE
        QW_EXTRA_EML_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ci/office/attachments.eml"
        QW_EXTRA_HWPX_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ci/office/align.hwpx")
    target_link_libraries(quirewise_office_extras_test PRIVATE Quirewise::Office Quirewise::Archive Quirewise::Image)
    add_test(NAME quirewise_office_extras COMMAND quirewise_office_extras_test)
    # Existing spreadsheet tests were not registered by the released build.
    foreach(_qw_office_reg_test IN ITEMS csv_parse_test csv_write_test m5_csv_edges_test)
        add_executable(quirewise_office_${_qw_office_reg_test} tests/${_qw_office_reg_test}.c)
        target_compile_features(quirewise_office_${_qw_office_reg_test} PRIVATE c_std_11)
        target_link_libraries(quirewise_office_${_qw_office_reg_test} PRIVATE Quirewise::Office)
        add_test(NAME quirewise_office_${_qw_office_reg_test} COMMAND quirewise_office_${_qw_office_reg_test})
    endforeach()
    add_executable(quirewise_office_m5_spreadsheet_roundtrip_test tests/m5_spreadsheet_roundtrip_test.c)
    target_compile_features(quirewise_office_m5_spreadsheet_roundtrip_test PRIVATE c_std_11)
    target_link_libraries(quirewise_office_m5_spreadsheet_roundtrip_test PRIVATE Quirewise::Office)
    target_compile_definitions(quirewise_office_m5_spreadsheet_roundtrip_test PRIVATE
        QW_M5_OFFICE_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    add_test(NAME quirewise_office_m5_spreadsheet_roundtrip_test
        COMMAND quirewise_office_m5_spreadsheet_roundtrip_test)
    endif()
endif()

if(QUIREWISE_BUILD_SHARED AND WIN32)
    set_target_properties(quirewise_office PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

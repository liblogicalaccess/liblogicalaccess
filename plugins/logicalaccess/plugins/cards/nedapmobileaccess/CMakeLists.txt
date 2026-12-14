cmake_minimum_required(VERSION 3.10)
project(nedapmobileaccesscards)

if(MSVC)
    set(VERSION_PRODUCTNAME_VALUE "nedapmobileaccesscards")
    add_definitions(-DVERSION_PRODUCTNAME_VALUE="${VERSION_PRODUCTNAME_VALUE}")
endif()

set(HEADER_RELATIVE_INSTALL_DIR "include/logicalaccess/plugins/cards/nedapmobileaccess")

# Automatically discover all implementation files
file(GLOB_RECURSE NEDAP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
# Automatically discover all public headers
file(GLOB_RECURSE NEDAP_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp")

add_library(nedapmobileaccesscards SHARED
    ${NEDAP_SOURCES}
    ${NEDAP_HEADERS}
    ${LLA_RESOURCE_RC}
)

set_target_properties(nedapmobileaccesscards PROPERTIES
    VERSION ${LIBLOGICALACCESS_VERSION_STRING}
)

target_link_libraries(nedapmobileaccesscards
    iso7816cards
    logicalaccess-cryptolib
    logicalaccess
)

LLA_GENERATE_EXPORTS(LLA_CARDS_NEDAPMOBILEACCESS)

# Install headers while preserving apple/ and google/ directories
install(
    DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/"
    DESTINATION "${HEADER_RELATIVE_INSTALL_DIR}"
    FILES_MATCHING
    PATTERN "*.hpp"
)

install(
    TARGETS nedapmobileaccesscards
    RUNTIME DESTINATION bin/${LIB_SUFFIX}
    ARCHIVE DESTINATION lib/${LIB_SUFFIX}
    LIBRARY DESTINATION lib/${LIB_SUFFIX}
)

if (MSVC)
    install(FILES $<TARGET_PDB_FILE:${PROJECT_NAME}> DESTINATION pdb/${LIB_SUFFIX} OPTIONAL)
endif ()
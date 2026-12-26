cmake_minimum_required(VERSION 3.10)
project(globalplatformcards)

if (MSVC)
    SET(VERSION_PRODUCTNAME_VALUE "globalplatformcards")
    add_definitions(-DVERSION_PRODUCTNAME_VALUE="${VERSION_PRODUCTNAME_VALUE}")
endif ()

set(HEADER_RELATIVE_INSTALL_DIR "include/logicalaccess/plugins/cards/globalplatform")

# The CAP files are ZIP files.
find_package(ZLIB REQUIRED)

file(GLOB_RECURSE SRCS *.cpp)
file(GLOB_RECURSE INCLUDE *.hpp)

add_library(globalplatformcards
        SHARED
        ${SRCS}
        ${INCLUDE}
        ${LLA_RESOURCE_RC})

SET_TARGET_PROPERTIES(globalplatformcards PROPERTIES VERSION ${LIBLOGICALACCESS_VERSION_STRING})

target_link_libraries(globalplatformcards PUBLIC
        iso7816cards
        logicalaccess-cryptolib
        logicalaccess)

target_link_libraries(globalplatformcards PRIVATE ZLIB::ZLIB)

LLA_GENERATE_EXPORTS(LLA_CARDS_GLOBALPLATFORM)

install(FILES ${INCLUDE} DESTINATION ${HEADER_RELATIVE_INSTALL_DIR})
install(TARGETS globalplatformcards RUNTIME DESTINATION bin/${LIB_SUFFIX} ARCHIVE DESTINATION lib/${LIB_SUFFIX} LIBRARY DESTINATION lib/${LIB_SUFFIX})
if (MSVC)
    install(FILES $<TARGET_PDB_FILE:${PROJECT_NAME}> DESTINATION pdb/${LIB_SUFFIX} OPTIONAL)
endif ()

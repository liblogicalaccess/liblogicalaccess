cmake_minimum_required(VERSION 3.10)
project(desfirecards)

if (MSVC)
    SET(VERSION_PRODUCTNAME_VALUE "desfirecards")
    add_definitions(-DVERSION_PRODUCTNAME_VALUE="${VERSION_PRODUCTNAME_VALUE}")
endif ()

set(HEADER_RELATIVE_INSTALL_DIR "include/logicalaccess/plugins/cards/desfire")
set(DUOX_HEADER_INSTALL_DIR "include/logicalaccess/plugins/cards/duox")
set(NTAGDNA_HEADER_INSTALL_DIR "include/logicalaccess/plugins/cards/ntagdna")

file(GLOB_RECURSE SRCS *.cpp)
file(GLOB_RECURSE INCLUDE *.hpp)

file(GLOB_RECURSE DUOX_SRCS ../duox/*.cpp)
file(GLOB_RECURSE DUOX_INCLUDE ../duox/*.hpp)

file(GLOB_RECURSE NTAGDNA_SRCS ../ntagdna/*.cpp)
file(GLOB_RECURSE NTAGDNA_INCLUDE ../ntagdna/*.hpp)

add_library(desfirecards
        SHARED
        ${SRCS}
        ${INCLUDE}
        ${DUOX_SRCS}
        ${DUOX_INCLUDE}
        ${NTAGDNA_SRCS}
        ${NTAGDNA_INCLUDE}
        ${LLA_RESOURCE_RC})

SET_TARGET_PROPERTIES(desfirecards PROPERTIES VERSION ${LIBLOGICALACCESS_VERSION_STRING})

target_link_libraries(desfirecards PUBLIC
        logicalaccess-cryptolib
        iso7816cards
        logicalaccess)
LLA_GENERATE_EXPORTS(LLA_CARDS_DESFIRE)

if (MSVC)
    SET_TARGET_PROPERTIES(desfirecards PROPERTIES LINK_FLAGS_DEBUG "/NODEFAULTLIB:msvcrt.lib")
endif ()

# Install public headers
install(FILES ${INCLUDE} DESTINATION ${HEADER_RELATIVE_INSTALL_DIR})
install(FILES ${DUOX_INCLUDE} DESTINATION ${DUOX_HEADER_INSTALL_DIR})
install(FILES ${NTAGDNA_INCLUDE} DESTINATION ${NTAGDNA_HEADER_INSTALL_DIR})

# Install library
install(TARGETS desfirecards
        RUNTIME DESTINATION bin/${LIB_SUFFIX}
        ARCHIVE DESTINATION lib/${LIB_SUFFIX}
        LIBRARY DESTINATION lib/${LIB_SUFFIX})

if (MSVC)
    install(FILES $<TARGET_PDB_FILE:${PROJECT_NAME}> DESTINATION pdb/${LIB_SUFFIX} OPTIONAL)
endif ()

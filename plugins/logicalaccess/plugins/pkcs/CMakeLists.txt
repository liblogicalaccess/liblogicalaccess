cmake_minimum_required(VERSION 3.10)
project(pkcscryptounified)

if (MSVC)
    SET(VERSION_PRODUCTNAME_VALUE "pkcscryptounified")
    add_definitions(-DVERSION_PRODUCTNAME_VALUE="${VERSION_PRODUCTNAME_VALUE}")
endif ()

# pkcs11.h is the public domain header of https://github.com/latchset/pkcs11-headers
# (public-domain/2.40).
set(SRCS libraryentry.cpp pkcs11client.cpp sessionpool.cpp)

add_library(
        pkcscryptounified
        SHARED
        ${SRCS}
        ${LLA_RESOURCE_RC}
)

SET_TARGET_PROPERTIES(pkcscryptounified PROPERTIES VERSION ${LIBLOGICALACCESS_VERSION_STRING})

target_link_libraries(
        pkcscryptounified
        logicalaccess
        logicalaccess-cryptolib
        ${CMAKE_DL_LIBS}
)

install(FILES ${INCLUDE} DESTINATION include/logicalaccess/plugins/pkcs)
install(TARGETS pkcscryptounified RUNTIME DESTINATION bin/${LIB_SUFFIX} ARCHIVE DESTINATION lib/${LIB_SUFFIX} LIBRARY DESTINATION lib/${LIB_SUFFIX})
if (MSVC)
    install(FILES $<TARGET_PDB_FILE:${PROJECT_NAME}> DESTINATION pdb/${LIB_SUFFIX} OPTIONAL)
endif ()

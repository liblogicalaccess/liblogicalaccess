cmake_minimum_required(VERSION 3.21)
project(basic LANGUAGES CXX)

# ========================================
# Common libraries
# ========================================

set(LIBLOGICALACCESS_COMMON_LIBRARIES
    logicalaccess
    iso7816cards
    desfirecards
    iso7816readers
    pcscreaders
)

# ========================================
# Executable creation helper
# ========================================

function(collect_runtime_targets directory result)
    set(runtime_targets)
    get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(type ${target} TYPE)
        if(type STREQUAL "SHARED_LIBRARY" OR type STREQUAL "MODULE_LIBRARY")
            list(APPEND runtime_targets ${target})
        endif()
    endforeach()

    get_property(subdirectories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
    foreach(subdirectory IN LISTS subdirectories)
        collect_runtime_targets("${subdirectory}" child_targets)
        list(APPEND runtime_targets ${child_targets})
    endforeach()
    set(${result} "${runtime_targets}" PARENT_SCOPE)
endfunction()

if(WIN32)
    collect_runtime_targets("${CMAKE_SOURCE_DIR}" LLA_RUNTIME_TARGETS)
    foreach(target IN LISTS LLA_RUNTIME_TARGETS)
        list(APPEND LLA_RUNTIME_FILES
            "$<TARGET_FILE:${target}>"
            "$<TARGET_RUNTIME_DLLS:${target}>"
        )
    endforeach()

    # Some CMakeDeps imports expose only import libraries, not runtime DLL locations.
    get_cmake_property(variables VARIABLES)
    foreach(variable IN LISTS variables)
        if(variable MATCHES "_BIN_DIRS_([A-Za-z]+)$")
            set(configuration "${CMAKE_MATCH_1}")
            foreach(directory IN LISTS ${variable})
                file(GLOB dependency_dlls "${directory}/*.dll")
                list(APPEND LLA_RUNTIME_FILES
                    "$<$<CONFIG:${configuration}>:${dependency_dlls}>"
                )
            endforeach()
        endif()
    endforeach()

    # All samples share an output directory; stage once to avoid concurrent copies.
    add_custom_target(basic_runtime
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:basic>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<REMOVE_DUPLICATES:${LLA_RUNTIME_FILES}>"
            "$<TARGET_FILE_DIR:basic>"
        DEPENDS ${LLA_RUNTIME_TARGETS}
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
endif()

# ========================================
# Shared test infrastructure (logging, runner, assertions, reader selection)
# ========================================

add_library(basic_test_common STATIC
    common/test_log.cpp
    common/test_runner.cpp
    common/test_reader.cpp
    common/test_card_safety.cpp
)

target_include_directories(basic_test_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(basic_test_common PUBLIC ${LIBLOGICALACCESS_COMMON_LIBRARIES})

# Shared Transaction Management test cases (DESFire EV2 / EV3 and DUOX suites)
add_library(basic_test_transaction STATIC
    common/transaction_test_cases.cpp
)

target_link_libraries(basic_test_transaction
    PUBLIC
        basic_test_common
        ${LIBLOGICALACCESS_COMMON_LIBRARIES}
)

# Shared DESFire EV2 / EV3 card management (detection, preparation, cleanup)
add_library(basic_test_desfire STATIC
    common/desfire_test_card.cpp
)

target_link_libraries(basic_test_desfire
    PUBLIC
        basic_test_common
        ${LIBLOGICALACCESS_COMMON_LIBRARIES}
)

# Shared DUOX card management (reader / card detection, preparation, cleanup)
add_library(basic_test_duox STATIC
    common/duox_test_card.cpp
)

target_link_libraries(basic_test_duox
    PUBLIC
        basic_test_common
        ${LIBLOGICALACCESS_COMMON_LIBRARIES}
)

function(add_basic_test name)
    add_executable(${name} ${name}.cpp)

    target_link_libraries(${name}
        PRIVATE
            ${LIBLOGICALACCESS_COMMON_LIBRARIES}
            basic_test_common
            ${ARGN}
    )

    if(WIN32)
        add_dependencies(${name} basic_runtime)
    endif()
endfunction()

# ========================================
# Test suites
# ========================================

add_basic_test(basic)
add_basic_test(basic_guide mifarecards)
add_basic_test(basic_nedap nedapmobileaccesscards)
add_basic_test(basic_sam_pki)
add_basic_test(basic_desfire_sam samavcards)
add_basic_test(basic_samkeyentry samavcards)

add_basic_test(basic_duox basic_test_duox)
add_basic_test(basic_duox_aes_authentication basic_test_duox)
add_basic_test(basic_duox_transaction_management basic_test_duox basic_test_transaction)
add_basic_test(basic_desfire_transaction_management basic_test_desfire basic_test_transaction)
add_basic_test(basic_duox_crypto_api basic_test_duox)
add_basic_test(basic_duox_ev_charging basic_test_duox)

add_basic_test(basic_certificate)
add_basic_test(basic_duoxecc)
add_basic_test(basic_authenticate basic_test_duox)

# Factory application is expected on MIFARE DUOX for EV Charging but not on Standard MIFARE DUOX
# add_basic_test(basic_duox_ev_charging_readonly)

# ========================================
# Installation
# ========================================

install(
    TARGETS
        basic
        basic_guide
        basic_nedap
        basic_sam_pki
        basic_desfire_sam
        basic_samkeyentry
        basic_duox
        basic_duox_aes_authentication
        basic_duox_transaction_management
        basic_desfire_transaction_management
        basic_duox_crypto_api
        basic_duox_ev_charging
        # basic_duox_ev_charging_readonly
        basic_certificate
        basic_duoxecc
        basic_authenticate

    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib${LIB_SUFFIX}
    ARCHIVE DESTINATION lib${LIB_SUFFIX}
)
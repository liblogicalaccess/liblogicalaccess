function(create_test file)
    get_filename_component(test_name ${file} NAME_WE)
    add_executable(${test_name} ${file})

    find_package(Boost)
    find_package(GTest)

    target_include_directories(${test_name} PRIVATE
            ${CMAKE_SOURCE_DIR}/plugins)

    if (MSVC)
        target_link_libraries(${test_name} PUBLIC
                GTest::gtest_main
                Boost::boost
                pcscreaders
                epasscards
                nedapmobileaccesscards
                logicalaccess)
    else ()
        target_link_libraries(${test_name} PUBLIC
                GTest::gtest_main
                Boost::boost
                pthread
                pcscreaders
                epasscards
                nedapmobileaccesscards
                logicalaccess)
    endif ()
endfunction()

function(add_gtest_test file)
    get_filename_component(test_name ${file} NAME_WE)
    create_test(${file})
    if (CMAKE_LIBRARY_OUTPUT_DIRECTORY AND NOT WIN32)
        # Default plugin folder on these systems: the current directory.
        set(working_directory ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
    else ()
        set(working_directory ${CMAKE_CURRENT_SOURCE_DIR})
    endif ()
    add_test(NAME ${test_name} COMMAND ${test_name} WORKING_DIRECTORY ${working_directory})
endfunction()

add_gtest_test(test_atrparser.cpp)
add_gtest_test(test_elapsed_time_counter.cpp)
add_gtest_test(test_epass_utils.cpp)
add_gtest_test(test_epass_security_object.cpp)
add_gtest_test(test_epass_pace.cpp)
target_link_libraries(test_epass_pace PUBLIC iso7816cards iso7816readers)
add_gtest_test(test_manchester.cpp)
add_gtest_test(test_key_storage.cpp)
add_gtest_test(test_cl1356plus_utils.cpp)
add_gtest_test(test_format.cpp)
add_gtest_test(test_bitsetstream.cpp)
add_gtest_test(test_diversification.cpp)
add_gtest_test(test_nedapmobileaccess.cpp)
add_gtest_test(test_regex.cpp)
add_gtest_test(test_epass_verification_and_parsing.cpp)
add_gtest_test(test_json_dump.cpp)
add_gtest_test(test_signature.cpp)
add_gtest_test(test_tlv.cpp)
add_gtest_test(test_asn1.cpp)
add_gtest_test(test_nfc_data_management.cpp)
add_gtest_test(test_nfctag2cardservice.cpp)
target_link_libraries(test_nfctag2cardservice PUBLIC mifareultralightcards)
# A regression of the endless loop must end the test, not the build job.
set_tests_properties(test_nfctag2cardservice PROPERTIES TIMEOUT 120)
add_gtest_test(test_osdp.cpp)
target_link_libraries(test_osdp PUBLIC osdpreaders)
add_gtest_test(test_piv.cpp)
target_link_libraries(test_piv PUBLIC twiccards iso7816cards iso7816readers)
add_gtest_test(test_piv_verifier.cpp)
target_link_libraries(test_piv_verifier PUBLIC twiccards iso7816cards iso7816readers)
add_gtest_test(test_cps.cpp)
target_link_libraries(test_cps PUBLIC cps3cards desfirecards iso7816cards iso7816readers)
add_gtest_test(test_sscp.cpp)
target_link_libraries(test_sscp PUBLIC stidstrreaders)
add_gtest_test(test_desfirecrypto.cpp)
add_gtest_test(test_desfireauthentication.cpp)
add_gtest_test(test_desfirestorage.cpp)
target_link_libraries(test_desfirestorage PUBLIC desfirecards iso7816cards iso7816readers)
add_gtest_test(test_samauthentication.cpp)
add_gtest_test(test_duoxauthentication.cpp)
add_gtest_test(test_keystoragecontext.cpp)
add_gtest_test(test_transactionmaccrypto.cpp)
add_gtest_test(test_transactionmacinput.cpp)
add_gtest_test(test_transactionmanagement.cpp)
target_link_libraries(test_transactionmanagement PUBLIC desfirecards iso7816cards iso7816readers)
add_gtest_test(test_duoxeccauthentication.cpp)
target_link_libraries(test_duoxeccauthentication PUBLIC desfirecards iso7816cards iso7816readers)
add_gtest_test(test_ntagdna.cpp)
target_link_libraries(test_ntagdna PUBLIC desfirecards iso7816cards iso7816readers)
add_gtest_test(test_sigmai.cpp)
target_link_libraries(test_sigmai PUBLIC desfirecards iso7816cards iso7816readers)
add_gtest_test(test_globalplatform.cpp)
target_link_libraries(test_globalplatform PUBLIC globalplatformcards iso7816cards iso7816readers samavcards)
add_gtest_test(test_aliro.cpp)
target_link_libraries(test_aliro PUBLIC alirocards iso7816cards iso7816readers)
add_gtest_test(test_calypso.cpp)
target_link_libraries(test_calypso PUBLIC calypsocards iso7816cards iso7816readers)
add_gtest_test(test_sdm.cpp)
target_link_libraries(test_sdm PUBLIC desfirecards iso7816cards iso7816readers)
add_gtest_test(test_nfctag2capabilitycontainer.cpp)
target_link_libraries(test_nfctag2capabilitycontainer PUBLIC mifareultralightcards)
add_gtest_test(test_key.cpp)
add_gtest_test(test_felica.cpp)
target_link_libraries(test_felica PUBLIC felicacards iso7816readers)
add_gtest_test(test_mifareclassic.cpp)
target_link_libraries(test_mifareclassic PUBLIC mifarecards iso7816readers)
target_compile_definitions(test_mifareclassic PRIVATE
    MIFARECARDS_LIBRARY="$<TARGET_FILE_NAME:mifarecards>")
add_gtest_test(test_mifareultralightaes.cpp)
target_link_libraries(test_mifareultralightaes PUBLIC mifareultralightcards iso7816readers)
add_gtest_test(test_mifareultralight.cpp)
target_link_libraries(test_mifareultralight PUBLIC mifareultralightcards iso7816readers)
add_gtest_test(test_mifareplus.cpp)
target_link_libraries(test_mifareplus PUBLIC mifarepluscards mifarecards iso7816readers)
add_gtest_test(test_iso15693.cpp)
target_link_libraries(test_iso15693 PUBLIC icode2cards stmlri512cards tagitcards iso15693cards iso7816readers)
# These tests read sample files.
set_tests_properties(test_epass_security_object test_epass_pace test_epass_verification_and_parsing
    PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_gtest_test(test_elatec.cpp)
target_link_libraries(test_elatec PUBLIC elatecreaders mifarecards desfirecards legicprimecards legicadvantcards iso7816cards iso7816readers)
add_gtest_test(test_legic.cpp)
target_link_libraries(test_legic PUBLIC legicprimecards legicadvantcards)
add_gtest_test(test_topaz.cpp)
target_link_libraries(test_topaz PUBLIC topazcards iso7816readers)
add_gtest_test(test_librarymanager.cpp)
# Logs and copied plugins go to the build tree, never to a publicly writable temp directory
# (the test loads libraries from there).
set(LIBRARYMANAGER_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}/librarymanager_work")
file(MAKE_DIRECTORY "${LIBRARYMANAGER_WORK_DIR}")
target_compile_definitions(test_librarymanager PRIVATE LLA_LIBRARYMANAGER_WORK_DIR="${LIBRARYMANAGER_WORK_DIR}")
add_gtest_test(test_pcscreaderunit.cpp)
# Reports go to the build tree (ignored by git), whatever the directory the test is run from.
set(PCSCREADERUNIT_REPORT_DIR "${CMAKE_CURRENT_BINARY_DIR}/pcscreaderunit_reports")
file(MAKE_DIRECTORY "${PCSCREADERUNIT_REPORT_DIR}")
target_compile_definitions(test_pcscreaderunit PRIVATE LLA_PCSCREADERUNIT_REPORT_DIR="${PCSCREADERUNIT_REPORT_DIR}")

# ========================================
# Windows: stage plugin and dependency DLLs next to the test executables.
# LibraryManager loads plugins from the LLA dll folder, so tests that exercise
# plugins (test_librarymanager) need every plugin and its dependencies here.
# ========================================

function(lla_unittest_collect_runtime_targets directory result)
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
        lla_unittest_collect_runtime_targets("${subdirectory}" child_targets)
        list(APPEND runtime_targets ${child_targets})
    endforeach()
    set(${result} "${runtime_targets}" PARENT_SCOPE)
endfunction()

if(WIN32)
    lla_unittest_collect_runtime_targets("${CMAKE_SOURCE_DIR}" LLA_UNITTEST_RUNTIME_TARGETS)
    set(LLA_UNITTEST_RUNTIME_FILES)
    foreach(target IN LISTS LLA_UNITTEST_RUNTIME_TARGETS)
        list(APPEND LLA_UNITTEST_RUNTIME_FILES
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
                list(APPEND LLA_UNITTEST_RUNTIME_FILES
                    "$<$<CONFIG:${configuration}>:${dependency_dlls}>"
                )
            endforeach()
        endif()
    endforeach()

    # Not $<TARGET_FILE_DIR:...> of a test: it would make the staging target depend on it (cycle).
    get_property(lla_unittest_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(lla_unittest_multi_config)
        set(LLA_UNITTEST_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
    else()
        set(LLA_UNITTEST_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    endif()

    add_custom_target(unittest_runtime
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LLA_UNITTEST_OUTPUT_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<REMOVE_DUPLICATES:${LLA_UNITTEST_RUNTIME_FILES}>"
            "${LLA_UNITTEST_OUTPUT_DIR}"
        DEPENDS ${LLA_UNITTEST_RUNTIME_TARGETS}
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
    add_dependencies(test_nfctag2cardservice unittest_runtime)
    add_dependencies(test_felica unittest_runtime)
    add_dependencies(test_mifareclassic unittest_runtime)
    add_dependencies(test_mifareultralight unittest_runtime)
    add_dependencies(test_mifareultralightaes unittest_runtime)
    add_dependencies(test_mifareplus unittest_runtime)
    add_dependencies(test_iso15693 unittest_runtime)
    add_dependencies(test_elatec unittest_runtime)
    add_dependencies(test_legic unittest_runtime)
    add_dependencies(test_globalplatform unittest_runtime)
    add_dependencies(test_topaz unittest_runtime)
    add_dependencies(test_librarymanager unittest_runtime)
    add_dependencies(test_pcscreaderunit unittest_runtime)
    add_dependencies(test_epass_pace unittest_runtime)
    add_dependencies(test_osdp unittest_runtime)
    add_dependencies(test_piv unittest_runtime)
    add_dependencies(test_piv_verifier unittest_runtime)
    add_dependencies(test_sscp unittest_runtime)
    add_dependencies(test_transactionmanagement unittest_runtime)
    add_dependencies(test_duoxeccauthentication unittest_runtime)
    add_dependencies(test_sdm unittest_runtime)
    add_dependencies(test_ntagdna unittest_runtime)
    add_dependencies(test_sigmai unittest_runtime)
    add_dependencies(test_nfctag2capabilitycontainer unittest_runtime)
endif()

if (LLA_BUILD_PKCS)
    # PKCS#11 library stubs, loaded at runtime by the PKCS plugin. Declared after the staging
    # above on purpose: they are not runtime dependencies of the other tests.
    foreach (library fakepkcs11 fakepkcs11_other)
        add_library(${library} SHARED fakepkcs11.cpp)
        set_target_properties(${library} PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
        target_include_directories(${library} PRIVATE
            ${CMAKE_SOURCE_DIR}/plugins/logicalaccess/plugins/pkcs)
        target_link_libraries(${library} PRIVATE logicalaccess)
        if (UNIX AND NOT APPLE)
            # Both libraries have the same functions: each one must use its own, not those of
            # the library that the tests are linked to.
            target_link_libraries(${library} PRIVATE -Wl,-Bsymbolic-functions)
        endif ()
    endforeach ()
    target_compile_definitions(fakepkcs11 PRIVATE FAKE_PKCS11_MASK=0x00)
    target_compile_definitions(fakepkcs11_other PRIVATE FAKE_PKCS11_MASK=0xFF)

    add_gtest_test(test_pkcskeystorage.cpp)
    # Linked too, so that the tests can look at the state of the library.
    target_link_libraries(test_pkcskeystorage PUBLIC fakepkcs11)
    target_compile_definitions(test_pkcskeystorage PRIVATE
        LLA_FAKE_PKCS11_LIBRARY="$<TARGET_FILE:fakepkcs11>"
        LLA_OTHER_FAKE_PKCS11_LIBRARY="$<TARGET_FILE:fakepkcs11_other>"
        LLA_NOT_PKCS11_LIBRARY="$<TARGET_FILE:llacommon>"
        LLA_PKCS_PLUGIN_DIR="$<TARGET_FILE_DIR:pkcscryptounified>")
    add_dependencies(test_pkcskeystorage fakepkcs11_other pkcscryptounified)
    if (WIN32)
        add_dependencies(test_pkcskeystorage unittest_runtime)
    endif ()
endif ()

if (LLA_BUILD_TPM)
    # Includes the source file to test, and simulates the TPM library it needs: only its
    # headers are used.
    add_gtest_test(test_tpmconnection.cpp)
    target_include_directories(test_tpmconnection PRIVATE
        ${CMAKE_SOURCE_DIR}/src/cards
        $<TARGET_PROPERTY:tpm2-tss::tpm2-tss,INTERFACE_INCLUDE_DIRECTORIES>)
endif ()

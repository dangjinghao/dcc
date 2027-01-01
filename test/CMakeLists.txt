file(GLOB DCC_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/dcc/*.c")
file(GLOB DCC_CHIBICC_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/chibicc/*.c")
set(DCC_CHIBICC_COMMON_LIB "${CMAKE_CURRENT_SOURCE_DIR}/chibicc/common.lib")

function(_dcc_add_test_suite label compiler_target)
    set(build_dir "${CMAKE_CURRENT_BINARY_DIR}/${label}")

    file(MAKE_DIRECTORY "${build_dir}/dcc")
    file(MAKE_DIRECTORY "${build_dir}/chibicc")

    foreach(src IN LISTS DCC_TEST_SOURCES)
        get_filename_component(name "${src}" NAME_WE)
        set(exe "${build_dir}/dcc/${name}")
        if(name STREQUAL "atomic-long-double")
            set(extra_flags "-latomic")
        else()
            set(extra_flags "")
        endif()

        add_custom_command(
            OUTPUT "${exe}"
            COMMAND "$<TARGET_FILE:${compiler_target}>"
                "${src}" ${extra_flags} -o "${exe}"
            DEPENDS ${compiler_target} "${src}"
            COMMENT "[${label}] dcc/${name}.c"
        )
        list(APPEND all_exes "${exe}")

        add_test(
            NAME "${label}/dcc/${name}"
            COMMAND "${exe}"
        )
        set_tests_properties("${label}/dcc/${name}" PROPERTIES
            LABELS "${label}"
        )
    endforeach()

    foreach(src IN LISTS DCC_CHIBICC_TEST_SOURCES)
        get_filename_component(name "${src}" NAME_WE)
        set(exe "${build_dir}/chibicc/${name}")

        if(name STREQUAL "commonsym")
            set(extra_flags "-fcommon")
        else()
            set(extra_flags "")
        endif()

        add_custom_command(
            OUTPUT "${exe}"
            COMMAND "$<TARGET_FILE:${compiler_target}>"
                ${extra_flags}
                "${src}"
                -x c "${DCC_CHIBICC_COMMON_LIB}" -x none
                -o "${exe}"
            DEPENDS ${compiler_target} "${src}" "${DCC_CHIBICC_COMMON_LIB}"
            COMMENT "[${label}] chibicc/${name}.c"
        )
        list(APPEND all_exes "${exe}")

        add_test(
            NAME "${label}/chibicc/${name}"
            COMMAND "${exe}"
        )
        set_tests_properties("${label}/chibicc/${name}" PROPERTIES
            LABELS "${label}"
        )
    endforeach()

    add_custom_target("test_${label}_exes" DEPENDS ${all_exes})

    add_custom_target("test_${label}"
        COMMAND ${CMAKE_CTEST_COMMAND} --test-dir "${CMAKE_BINARY_DIR}"
            -L "${label}" --output-on-failure
        DEPENDS "test_${label}_exes"
    )
endfunction()

_dcc_add_test_suite(stage1 dcc)
_dcc_add_test_suite(stage2 dcc_stage2)
_dcc_add_test_suite(stage3 dcc_stage3)

add_executable(lexer_test tokenizer.c)
target_link_libraries(lexer_test PRIVATE dcc_core)

add_test(
    NAME stage1/lexer
    COMMAND "$<TARGET_FILE:lexer_test>"
        "${CMAKE_CURRENT_SOURCE_DIR}/lexer-input.txt"
)
set_tests_properties(stage1/lexer PROPERTIES LABELS stage1)
add_dependencies(test_stage1 lexer_test)

add_executable(parser_test parser.c)
target_link_libraries(parser_test PRIVATE dcc_core)

add_test(
    NAME stage1/parser
    COMMAND "$<TARGET_FILE:parser_test>"
        "${CMAKE_CURRENT_SOURCE_DIR}/astrepr.c"
)
set_tests_properties(stage1/parser PROPERTIES LABELS stage1)
add_dependencies(test_stage1 parser_test)

add_test(
    NAME stage1/astrepr
    COMMAND "$<TARGET_FILE:astrepr>"
        "${CMAKE_CURRENT_SOURCE_DIR}/astrepr.c"
)
set_tests_properties(stage1/astrepr PROPERTIES
    LABELS stage1
    PASS_REGULAR_EXPRESSION
        "\"name\":\"ND__SEQ\",\"children\":..*\"name\":\"ND_MEMZERO"
)
add_dependencies(test_stage1 astrepr)

add_test(
    NAME stage1/visibility-ir
    COMMAND "$<TARGET_FILE:dcc>" -S -emit-llvm -o -
        "${CMAKE_CURRENT_SOURCE_DIR}/dcc/visibility.c"
)
set_tests_properties(stage1/visibility-ir PROPERTIES
    LABELS stage1
    PASS_REGULAR_EXPRESSION
        "@merge_var = hidden global .*define hidden i32 @hidden_func"
    FAIL_REGULAR_EXPRESSION
        "@isolated_b = hidden|hidden i32 @default_func"
)
add_dependencies(test_stage1 dcc)

add_test(
    NAME stage1/gnu-noreturn-ir
    COMMAND "$<TARGET_FILE:dcc>" -S -emit-llvm -o -
        "${CMAKE_CURRENT_SOURCE_DIR}/dcc/gnu-noreturn.c"
)
set_tests_properties(stage1/gnu-noreturn-ir PROPERTIES
    LABELS stage1
    PASS_REGULAR_EXPRESSION
        "define void @gnu_marked[(][)] #[0-9]+.*attributes #[0-9]+ = [{] noreturn [}]"
    FAIL_REGULAR_EXPRESSION
        "define void @gnu_postfix_plain[(][)] #|define i32 @gnu_plain_params[(][^)]*[)] #|define void @gnu_(late_decl|block|prefix_a|prefix_b|postfix_marked|repeated)[(][)] [{]"
)
add_dependencies(test_stage1 dcc)

add_test(
    NAME stage1/inline-attributes-ir
    COMMAND "$<TARGET_FILE:dcc>" -S -emit-llvm -o -
        "${CMAKE_CURRENT_SOURCE_DIR}/dcc/inline-attributes.c"
)
set_tests_properties(stage1/inline-attributes-ir PROPERTIES
    LABELS stage1
    PASS_REGULAR_EXPRESSION
        "call i32 @never_sub[(].*call i32 @conflict_first[(].*call i32 @conflict_second[(].*attributes #[0-9]+ = [{] alwaysinline [}].*attributes #[0-9]+ = [{] noinline [}]"
    FAIL_REGULAR_EXPRESSION
        "call i32 @(always_add|always_alias|redecl_always|prefix_a|prefix_b|pure_inline_always)[(]|@(plain_function|postfix_b)[(][^)]*[)] #[0-9]+"
)
add_dependencies(test_stage1 dcc)

function(_dcc_add_parser_error_test name pattern)
    add_test(
        NAME stage1/astrepr-${name}
        COMMAND "$<TARGET_FILE:astrepr>"
            "${CMAKE_CURRENT_SOURCE_DIR}/${name}.c"
    )
    set_tests_properties(stage1/astrepr-${name} PROPERTIES
        LABELS stage1
        PASS_REGULAR_EXPRESSION "${pattern}"
    )
endfunction()

file(GLOB DCC_PARSER_ERROR_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
)
# Track every candidate so first-line-only edits retrigger configuration.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${DCC_PARSER_ERROR_TEST_SOURCES})

foreach(src IN LISTS DCC_PARSER_ERROR_TEST_SOURCES)
    # Read the true first line only; the marker opts a file into parser error tests.
    file(STRINGS "${src}" first_line LIMIT_COUNT 1 ENCODING UTF-8)
    if(first_line MATCHES "^// expected-error:(.*)$")
        string(STRIP "${CMAKE_MATCH_1}" pattern)
        if(pattern STREQUAL "")
            message(FATAL_ERROR "Empty expected-error pattern in ${src}")
        endif()
        get_filename_component(name "${src}" NAME_WLE)
        _dcc_add_parser_error_test("${name}" "${pattern}")
    endif()
endforeach()

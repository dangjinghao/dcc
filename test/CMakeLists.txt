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

        add_custom_command(
            OUTPUT "${exe}"
            COMMAND "$<TARGET_FILE:${compiler_target}>" "${src}" -o "${exe}"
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

_dcc_add_parser_error_test(block-extern-leak "undefined variable")
_dcc_add_parser_error_test(conflicting-function-types "conflicting types for f")
_dcc_add_parser_error_test(conflicting-variable-types "conflicting types for x")
_dcc_add_parser_error_test(conflicting-array-types "conflicting types for a")
_dcc_add_parser_error_test(extern-initializer-in-block "initialized and declared 'extern'")
_dcc_add_parser_error_test(duplicate-initialization "redefinition of x")
_dcc_add_parser_error_test(incomplete-internal-tentative "tentative definition of a has incomplete type")
_dcc_add_parser_error_test(incomplete-external-tentative "tentative definition of s has incomplete type")
_dcc_add_parser_error_test(invalid-atomic-exchange "pointer expected")
_dcc_add_parser_error_test(unnamed-array-param "parameter name omitted")
_dcc_add_parser_error_test(tag-redefinition-struct "redefinition of struct S")
_dcc_add_parser_error_test(tag-redefinition-enum "redefinition of enum E")
_dcc_add_parser_error_test(tag-kind-conflict "not a struct tag")
_dcc_add_parser_error_test(tag-enum-conflict "not an enum tag")
_dcc_add_parser_error_test(tag-define-inside-definition "redefinition of struct S")
_dcc_add_parser_error_test(tag-enum-undeclared "unknown enum type")
_dcc_add_parser_error_test(tag-incomplete-member "field has incomplete type")
_dcc_add_parser_error_test(tag-incomplete-enum "incomplete enum type")
_dcc_add_parser_error_test(qual-conflict "conflicting types for x")
_dcc_add_parser_error_test(atomic-conflict "conflicting types for x")
_dcc_add_parser_error_test(qual-param-conflict "conflicting types for f")
_dcc_add_parser_error_test(atomic-invalid-specifier "invalid atomic type")
_dcc_add_parser_error_test(conflicting-composite-type "conflicting types for a")
_dcc_add_parser_error_test(invalid-pointer-offset "integer offset")
_dcc_add_parser_error_test(invalid-pointer-comparison "invalid pointer comparison")
_dcc_add_parser_error_test(invalid-pointer-difference "incompatible pointer")
_dcc_add_parser_error_test(assign-const-member "not a modifiable lvalue")
_dcc_add_parser_error_test(assign-non-lvalue "not a modifiable lvalue")
_dcc_add_parser_error_test(assign-incompatible-arg "incompatible assignment")
_dcc_add_parser_error_test(assign-incompatible-return "incompatible assignment")
_dcc_add_parser_error_test(invalid-compound-operand "invalid operands")
_dcc_add_parser_error_test(invalid-conditional-pointer "incompatible pointer types in conditional expression")
_dcc_add_parser_error_test(invalid-static-init-runtime "not a compile-time constant")
_dcc_add_parser_error_test(invalid-static-init-local "not a compile-time constant")
_dcc_add_parser_error_test(invalid-static-init-divzero "not a compile-time constant")
_dcc_add_parser_error_test(invalid-static-init-shift "not a compile-time constant")
_dcc_add_parser_error_test(invalid-static-init-comma "not a compile-time constant")
_dcc_add_parser_error_test(invalid-ice-float-op "not a compile-time constant")
_dcc_add_parser_error_test(invalid-ice-array-divzero "not a compile-time constant")
_dcc_add_parser_error_test(invalid-ice-bitfield "not a compile-time constant")
_dcc_add_parser_error_test(invalid-ice-short-circuit-call "not a compile-time constant")
_dcc_add_parser_error_test(invalid-ice-vla-storage "variable-sized object")

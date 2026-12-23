set(MLIR_TOY_TEST_RUNNER "${CMAKE_CURRENT_SOURCE_DIR}/RunAndCompare.cmake")

function(add_mlir_golden_test test_name)
    cmake_parse_arguments(TEST "" "" "OPTIONS" ${ARGN})

    set(test_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/${test_name}")
    set(test_binary_dir "${CMAKE_CURRENT_BINARY_DIR}/${test_name}")

    add_test(NAME "${test_name}"
            COMMAND "${CMAKE_COMMAND}"
            "-DCOMPILER=$<TARGET_FILE:mlir-toyc>"
            "-DINPUT=${test_source_dir}/${test_name}.mt"
            "-DEXPECTED=${test_source_dir}/${test_name}.mlir"
            "-DOUTPUT=${test_binary_dir}/${test_name}.mlir"
            "-DOPTIONS=${TEST_OPTIONS}"
            -P "${MLIR_TOY_TEST_RUNNER}"
    )
endfunction()

add_mlir_golden_test(return-add OPTIONS -O)
add_mlir_golden_test(return-mul OPTIONS -O)
add_mlir_golden_test(multiply-transpose OPTIONS -O)
add_mlir_golden_test(transpose-transpose OPTIONS -O)
add_mlir_golden_test(var-decl)
add_mlir_golden_test(print)
add_mlir_golden_test(reshape-optimize OPTIONS -O)
add_mlir_golden_test(generic-call OPTIONS --shape-inference=no)
add_mlir_golden_test(inline-optimize OPTIONS -O --shape-inference=no)
add_mlir_golden_test(shape-inference OPTIONS -O)
add_mlir_golden_test(shape-inference-cse OPTIONS -O)
add_mlir_golden_test(affine-simple OPTIONS --affine-lowering=yes)
add_mlir_golden_test(affine-transpose OPTIONS --affine-lowering=yes)
add_mlir_golden_test(affine-mul OPTIONS --affine-lowering=yes)
add_mlir_golden_test(affine-add OPTIONS -O --affine-lowering=yes)
add_mlir_golden_test(affine-fusion OPTIONS -O --affine-lowering=yes)

# Compile a .mt file down to the LLVM dialect, translate it to LLVM IR and
# execute it with lli, checking stdout against the EXPECT regular expression.
# Each step is its own test, chained with fixtures (like the kaleidoscope tests).
function(add_mlir_llvm_lowering_test name)
    cmake_parse_arguments(TOY "" "" "EXPECT;OPTIONS" ${ARGN})

    file(GLOB mt_files "${CMAKE_CURRENT_SOURCE_DIR}/*.mt")
    list(LENGTH mt_files mt_file_count)
    if(NOT mt_file_count EQUAL 1)
        message(FATAL_ERROR "${CMAKE_CURRENT_SOURCE_DIR} must contain exactly one .mt file")
    endif()
    list(GET mt_files 0 mt_file)
    get_filename_component(mt_stem "${mt_file}" NAME_WE)

    # Default to the full optimizing pipeline unless the test overrides it.
    if(TOY_OPTIONS)
        set(compiler_args ${TOY_OPTIONS})
    else()
        set(compiler_args -O)
    endif()
    list(APPEND compiler_args --llvm-lowering=yes)

    # 1. mlir-toyc: .mt -> LLVM dialect MLIR (written to <stem>.mlir in the test's binary dir)
    add_test(NAME ${name}
            COMMAND $<TARGET_FILE:mlir-toyc> ${compiler_args} ${mt_file}
    )
    set_tests_properties(${name} PROPERTIES
            FAIL_REGULAR_EXPRESSION "[Ee]rror"
            FIXTURES_SETUP "${name}-compiled"
    )

    # 2. mlir-translate: LLVM dialect MLIR -> LLVM IR
    add_test(NAME ${name}-translate
            COMMAND ${LLVM_BUILD_BIN}/mlir-translate --mlir-to-llvmir ${mt_stem}.mlir -o ${mt_stem}.ll
    )
    set_tests_properties(${name}-translate PROPERTIES
            FIXTURES_REQUIRED "${name}-compiled"
            FIXTURES_SETUP "${name}-translated"
    )

    # 3. lli: execute the LLVM IR
    add_test(NAME ${name}-execute
            COMMAND ${LLVM_BUILD_BIN}/lli ${mt_stem}.ll
    )
    set_tests_properties(${name}-execute PROPERTIES
            FIXTURES_REQUIRED "${name}-translated"
    )

    if(TOY_EXPECT)
        set_tests_properties(${name}-execute PROPERTIES
                PASS_REGULAR_EXPRESSION "${TOY_EXPECT}"
        )
    endif()
endfunction()

add_subdirectory(llvm-fusion)
add_subdirectory(llvm-print)

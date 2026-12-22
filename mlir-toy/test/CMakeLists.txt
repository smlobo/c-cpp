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

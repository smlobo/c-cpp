# Expected lli output, anchored to match the whole of stdout. Built as one
# string: multiple EXPECT values would be alternatives (any one matching passes).
string(CONCAT llvm_print_expected
        # rank 0: var a = 111
        "^111\\.000000 \n"
        # rank 1: var b<4>
        "1\\.000000 2\\.000000 3\\.000000 4\\.000000 \n"
        # rank 2: var c<2,3>
        "1\\.000000 2\\.000000 3\\.000000 \n"
        "4\\.000000 5\\.000000 6\\.000000 \n"
        "\n"
        # rank 3: var d<2,3,2>
        "0\\.000000 1\\.000000 \n"
        "2\\.000000 3\\.000000 \n"
        "4\\.000000 5\\.000000 \n"
        "\n"
        "6\\.000000 7\\.000000 \n"
        "8\\.000000 9\\.000000 \n"
        "0\\.000000 1\\.000000 \n"
        "\n"
        "\n$"
)

add_mlir_llvm_lowering_test(llvm-print
        EXPECT
        "${llvm_print_expected}"
)

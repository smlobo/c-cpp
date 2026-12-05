module {
  func.func @main() {
    %alloc = memref.alloc() : memref<6xf64>
    %c0 = arith.constant 0 : index
    %c1 = arith.constant 1 : index
    %c2 = arith.constant 2 : index
    %c3 = arith.constant 3 : index
    %c4 = arith.constant 4 : index
    %c5 = arith.constant 5 : index
    %cst = arith.constant 1.000000e+00 : f64
    affine.store %cst, %alloc[%c0] : memref<6xf64>
    %cst_0 = arith.constant 2.000000e+00 : f64
    affine.store %cst_0, %alloc[%c1] : memref<6xf64>
    %cst_1 = arith.constant 3.000000e+00 : f64
    affine.store %cst_1, %alloc[%c2] : memref<6xf64>
    %cst_2 = arith.constant 4.000000e+00 : f64
    affine.store %cst_2, %alloc[%c3] : memref<6xf64>
    %cst_3 = arith.constant 5.000000e+00 : f64
    affine.store %cst_3, %alloc[%c4] : memref<6xf64>
    %cst_4 = arith.constant 6.000000e+00 : f64
    affine.store %cst_4, %alloc[%c5] : memref<6xf64>
    toy.print %alloc : memref<6xf64>
    memref.dealloc %alloc : memref<6xf64>
    return
  }
}


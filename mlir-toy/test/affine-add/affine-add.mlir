module {
  func.func @main() {
    %alloc = memref.alloc() : memref<3xf64>
    %alloc_0 = memref.alloc() : memref<3xf64>
    %alloc_1 = memref.alloc() : memref<3xf64>
    %c0 = arith.constant 0 : index
    %c1 = arith.constant 1 : index
    %c2 = arith.constant 2 : index
    %cst = arith.constant 1.000000e+00 : f64
    affine.store %cst, %alloc_1[%c0] : memref<3xf64>
    %cst_2 = arith.constant 2.000000e+00 : f64
    affine.store %cst_2, %alloc_1[%c1] : memref<3xf64>
    %cst_3 = arith.constant 3.000000e+00 : f64
    affine.store %cst_3, %alloc_1[%c2] : memref<3xf64>
    %cst_4 = arith.constant 4.000000e+00 : f64
    affine.store %cst_4, %alloc_0[%c0] : memref<3xf64>
    %cst_5 = arith.constant 5.000000e+00 : f64
    affine.store %cst_5, %alloc_0[%c1] : memref<3xf64>
    %cst_6 = arith.constant 6.000000e+00 : f64
    affine.store %cst_6, %alloc_0[%c2] : memref<3xf64>
    affine.for %arg0 = 0 to 3 {
      %0 = affine.load %alloc_1[%arg0] : memref<3xf64>
      %1 = affine.load %alloc_0[%arg0] : memref<3xf64>
      %2 = arith.addf %0, %1 : f64
      affine.store %2, %alloc[%arg0] : memref<3xf64>
    }
    toy.print %alloc : memref<3xf64>
    memref.dealloc %alloc_1 : memref<3xf64>
    memref.dealloc %alloc_0 : memref<3xf64>
    memref.dealloc %alloc : memref<3xf64>
    return
  }
}


module {
  toy.func private @return_mul(%arg0: tensor<*xf64>) -> tensor<*xf64> {
    %0 = toy.mul %arg0, %arg0 : tensor<*xf64>
    toy.return %0 : tensor<*xf64>
  }
}


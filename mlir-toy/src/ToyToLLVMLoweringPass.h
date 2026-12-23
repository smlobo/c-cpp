//
// Created by Sheldon Lobo on 12/22/26.
//

#ifndef MLIR_TOY_TOYTOLLVMLOWERINGPASS_H
#define MLIR_TOY_TOYTOLLVMLOWERINGPASS_H

#include "MLIRGen.h"

#include <mlir/Pass/Pass.h>

class ToyToLLVMLoweringPass : public mlir::PassWrapper<ToyToLLVMLoweringPass, mlir::OperationPass<mlir::ModuleOp>> {
protected:
    void runOnOperation() override;

public:
    void getDependentDialects(mlir::DialectRegistry& registry) const override;
};

#endif //MLIR_TOY_TOYTOLLVMLOWERINGPASS_H

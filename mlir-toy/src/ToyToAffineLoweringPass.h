//
// Created by Sheldon Lobo on 12/4/26.
//

#ifndef MLIR_TOY_TOYTOAFFINELOWERINGPASS_H
#define MLIR_TOY_TOYTOAFFINELOWERINGPASS_H

#include "MLIRGen.h"

#include <mlir/Pass/Pass.h>

class ToyToAffineLoweringPass : public mlir::PassWrapper<ToyToAffineLoweringPass, mlir::OperationPass<mlir::ModuleOp>> {
protected:
    void runOnOperation() override;

public:
    void getDependentDialects(mlir::DialectRegistry& registry) const override;
};

#endif //MLIR_TOY_TOYTOAFFINELOWERINGPASS_H

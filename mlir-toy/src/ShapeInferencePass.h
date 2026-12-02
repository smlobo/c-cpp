//
// Created by Sheldon Lobo on 12/2/26.
//

#ifndef MLIR_TOY_SRC_SHAPEINFERENCEPASS_H
#define MLIR_TOY_SRC_SHAPEINFERENCEPASS_H

#include "Dialect.h"

#include <mlir/Pass/Pass.h>

class ShapeInferencePass : public mlir::PassWrapper<ShapeInferencePass, mlir::OperationPass<mlir::toy::FuncOp>> {
protected:
    void runOnOperation() override;
};

#endif // MLIR_TOY_SRC_SHAPEINFERENCEPASS_H

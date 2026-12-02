//
// Created by Sheldon Lobo on 12/1/26.
//

#include "Dialect.h"

#include <mlir/Pass/Pass.h>

class ShapeInferencePass : public mlir::PassWrapper<ShapeInferencePass, mlir::OperationPass<mlir::toy::FuncOp>> {
protected:
    void runOnOperation() override {
        mlir::toy::FuncOp function = getOperation();

        // llvm::errs() << "Shape inference for:" << function->getName() << "; " << function.getSymName() << "; " <<
        //     function->getNumOperands() << "\n";

        // function->dumpPretty();
        function.walk([&](mlir::Operation *op) {
            // Skip non dynamic tensor shape result ops
            bool dynamicShapeResult = false;
            for (mlir::Value result : op->getResults()) {
                auto tensorType = llvm::dyn_cast<mlir::TensorType>(result.getType());
                if (tensorType && tensorType.hasStaticShape()) {
                    break;
                }
                dynamicShapeResult = true;
            }
            if (!dynamicShapeResult) {
                return;
            }

            // Ask the operation to infer its output shapes.
            // llvm::errs() << "Inferring shape for: " << *op << "\n";

            /// We check if an operation has a particular interface by casting.
            if (mlir::toy::ShapeInference shapeOp = llvm::dyn_cast<mlir::toy::ShapeInference>(op)) {
                shapeOp.inferShapes();
            } else {
                op->emitError("unable to infer shape of operation without shape "
                              "inference interface");
                return signalPassFailure();
            }
        });
      }
};

std::unique_ptr<mlir::Pass> mlir::toy::createShapeInferencePass() {
    return std::make_unique<ShapeInferencePass>();
}
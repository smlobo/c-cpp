//
// Created by Sheldon Lobo on 12/1/26.
//

#include "ShapeInferencePass.h"

#include "main.h"

void ShapeInferencePass::runOnOperation() {
    mlir::toy::FuncOp function = getOperation();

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

        if (debug) {
            llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_BLUE, true);
            llvm::errs() << "[ShapeInferencePass] ";
            llvm::errs().resetColor();
            llvm::errs() << "shape of: ";
            llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_RED, true);
            llvm::errs() << *op;
            llvm::errs().resetColor();
            llvm::errs() << " ~> ";
        }

        // Ask the operation to infer its output shapes.
        /// We check if an operation has a particular interface by casting.
        if (mlir::toy::ShapeInference shapeOp = llvm::dyn_cast<mlir::toy::ShapeInference>(op)) {
            shapeOp.inferShapes();
        } else {
            op->emitError("unable to infer shape of operation without shape "
                          "inference interface");
            return signalPassFailure();
        }

        if (debug) {
            llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_GREEN, true);
            llvm::errs() << *op << "\n";
            llvm::errs().resetColor();
        }
    });
}

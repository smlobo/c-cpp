//
// Created by Sheldon Lobo on 12/2/26.
//

#ifndef MLIR_TOY_SRC_DUMPFUNCTIONPASS_H
#define MLIR_TOY_SRC_DUMPFUNCTIONPASS_H

#include "Dialect.h"

#include <mlir/Pass/Pass.h>

class DumpFunctionPass : public mlir::PassWrapper<DumpFunctionPass, mlir::OperationPass<mlir::toy::FuncOp>> {
private:
    const char *label;
    std::mutex& mutex;

public:
    explicit DumpFunctionPass(const char *label, std::mutex& mutex) : label(label), mutex(mutex) {}

protected:
    void runOnOperation() override;
};

#endif // MLIR_TOY_SRC_DUMPFUNCTIONPASS_H

//
// Created by Sheldon Lobo on 12/2/26.
//

#include "DumpFunctionPass.h"

void DumpFunctionPass::runOnOperation() {
    std::lock_guard<std::mutex> lock(mutex);
    llvm::errs() << "\n--- " << label << " ---\n";
    getOperation().dump();
}

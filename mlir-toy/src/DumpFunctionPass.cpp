//
// Created by Sheldon Lobo on 12/2/26.
//

#include "DumpFunctionPass.h"

#include "main.h"

void DumpFunctionPass::runOnOperation() {
    std::lock_guard<std::mutex> lock(functionDumpMutex);
    llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_YELLOW, true);
    llvm::errs() << "\n--- " << label << " ---\n";
    llvm::errs().resetColor();
    getOperation()->dump();
}

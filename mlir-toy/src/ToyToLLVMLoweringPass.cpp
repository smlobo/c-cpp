//
// Created by Sheldon Lobo on 12/22/26.
//

#include "ToyToLLVMLoweringPass.h"

#include <mlir/Conversion/AffineToStandard/AffineToStandard.h>
#include <mlir/Conversion/ArithToLLVM/ArithToLLVM.h>
#include <mlir/Conversion/ControlFlowToLLVM/ControlFlowToLLVM.h>
#include <mlir/Conversion/FuncToLLVM/ConvertFuncToLLVM.h>
#include <mlir/Conversion/LLVMCommon/ConversionTarget.h>
#include <mlir/Conversion/LLVMCommon/TypeConverter.h>
#include <mlir/Conversion/MemRefToLLVM/MemRefToLLVM.h>
#include <mlir/Conversion/SCFToControlFlow/SCFToControlFlow.h>
#include <mlir/Dialect/ControlFlow/IR/ControlFlow.h>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <mlir/Dialect/MemRef/IR/MemRef.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/Transforms/DialectConversion.h>

#include "main.h"

/// Create a function declaration for printf, the signature is:
///   * `i32 (i8*, ...)`
static mlir::LLVM::LLVMFunctionType getPrintfType(mlir::MLIRContext *context) {
    auto llvmI32Ty = mlir::IntegerType::get(context, 32);
    auto llvmPtrTy = mlir::LLVM::LLVMPointerType::get(context);
    auto llvmFnType = mlir::LLVM::LLVMFunctionType::get(llvmI32Ty, llvmPtrTy, true);
    return llvmFnType;
}

/// Return a symbol reference to the printf function, inserting it into the module if necessary.
static mlir::FlatSymbolRefAttr getOrInsertPrintf(mlir::PatternRewriter &rewriter, mlir::ModuleOp module) {
    auto *context = module.getContext();
    if (module.lookupSymbol<mlir::LLVM::LLVMFuncOp>("printf"))
        return mlir::SymbolRefAttr::get(context, "printf");

    // Insert the printf function into the body of the parent module.
    mlir::PatternRewriter::InsertionGuard insertGuard(rewriter);
    rewriter.setInsertionPointToStart(module.getBody());
    mlir::LLVM::LLVMFuncOp::create(rewriter, module.getLoc(), "printf", getPrintfType(context));
    return mlir::SymbolRefAttr::get(context, "printf");
}

/// Return a value representing an access into a global string with the given name, creating the string if necessary.
static mlir::Value getOrCreateGlobalString(mlir::Location loc, mlir::OpBuilder &builder,
                                           mlir::StringRef name, mlir::StringRef value,
                                           mlir::ModuleOp module) {
    // Create the global at the entry of the module.
    mlir::LLVM::GlobalOp global;
    if (!(global = module.lookupSymbol<mlir::LLVM::GlobalOp>(name))) {
        mlir::OpBuilder::InsertionGuard insertGuard(builder);
        builder.setInsertionPointToStart(module.getBody());
        auto type = mlir::LLVM::LLVMArrayType::get(
            mlir::IntegerType::get(builder.getContext(), 8), value.size());
        global = mlir::LLVM::GlobalOp::create(builder, loc, type, true, mlir::LLVM::Linkage::Internal,
                                                name, builder.getStringAttr(value), 0);
    }

    // Get the pointer to the first character in the global string.
    mlir::Value globalPtr = mlir::LLVM::AddressOfOp::create(builder, loc, global);
    mlir::Value cst0 = mlir::LLVM::ConstantOp::create(builder, loc, builder.getI64Type(),
                                                      builder.getI64IntegerAttr(0));
    return mlir::LLVM::GEPOp::create(
        builder, loc, mlir::LLVM::LLVMPointerType::get(builder.getContext()),
        global.getType(), globalPtr, mlir::ArrayRef<mlir::Value>({cst0, cst0}));
}

/// Lower the `toy.print` operation to a `llvm.call @printf`
struct PrintOpLoweringToLLVM : public mlir::OpConversionPattern<mlir::toy::PrintOp> {
    using OpConversionPattern<mlir::toy::PrintOp>::OpConversionPattern;

    llvm::LogicalResult matchAndRewrite(mlir::toy::PrintOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {

        auto *context = rewriter.getContext();
        auto memRefType = llvm::cast<mlir::MemRefType>(op.getInput().getType());
        auto memRefShape = memRefType.getShape();
        auto loc = op->getLoc();

        mlir::ModuleOp parentModule = op->getParentOfType<mlir::ModuleOp>();

        // Get a symbol reference to the printf function, inserting it if necessary.
        auto printfRef = getOrInsertPrintf(rewriter, parentModule);
        mlir::Value formatSpecifierCst = getOrCreateGlobalString(
            loc, rewriter, "frmt_spec", mlir::StringRef("%f \0", 4), parentModule);
        mlir::Value newLineCst = getOrCreateGlobalString(
            loc, rewriter, "nl", mlir::StringRef("\n\0", 2), parentModule);

        // outer loop
        mlir::scf::ForOp outerLoop;

        // Create a loop for each of the dimensions within the shape.
        mlir::SmallVector<mlir::Value, 4> loopIvs;
        for (unsigned i = 0; i < memRefShape.size(); ++i) {
            auto lowerBound = mlir::arith::ConstantIndexOp::create(rewriter, loc, 0);
            auto upperBound = mlir::arith::ConstantIndexOp::create(rewriter, loc, memRefShape[i]);
            auto step = mlir::arith::ConstantIndexOp::create(rewriter, loc, 1);
            auto loop = mlir::scf::ForOp::create(rewriter, loc, lowerBound, upperBound, step);

            // Save a pointer to the outer loop for the outermost newline
            if (i == 0)
                outerLoop = loop;

            loopIvs.push_back(loop.getInductionVar());

            // Terminate the loop body.
            // Remove the auto inserted YieldOp (due to the SingleBlockImplicitTerminator<"scf::YieldOp"> trait)
            rewriter.eraseOp(loop.getBody()->getTerminator());
            rewriter.setInsertionPointToEnd(loop.getBody());
            // Insert a newline after each of the inner dimensions of the shape.
            if (i < memRefShape.size() - 1)
                mlir::LLVM::CallOp::create(rewriter, loc, getPrintfType(context), printfRef, newLineCst);
            mlir::scf::YieldOp::create(rewriter, loc);

            // Set to start for the next inner loop *or* load & printf
            rewriter.setInsertionPointToStart(loop.getBody());
        }

        // Generate a call to printf for the current element of the loop.
        auto elementLoad = mlir::memref::LoadOp::create(rewriter, loc, op.getInput(), loopIvs);
        auto callPrintf = mlir::LLVM::CallOp::create(rewriter, loc, getPrintfType(context), printfRef,
                             mlir::ArrayRef<mlir::Value>({formatSpecifierCst, elementLoad}));

        // newline after outermost loop
        if (outerLoop)
            rewriter.setInsertionPointAfter(outerLoop);
        mlir::LLVM::CallOp::create(rewriter, loc, getPrintfType(context), printfRef, newLineCst);

        // Notify the rewriter that this operation has been removed.
        rewriter.eraseOp(op);

        if (debug) {
            llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_BLUE);
            llvm::errs() << "  [PrintOpLoweringToLLVM] ";
            llvm::errs().resetColor();
            llvm::errs() << "replace: " << op << "; with: " << callPrintf << ")\n";
            if (outerLoop)
                llvm::errs() << "  Nested scf.for: " << outerLoop << ")\n";
        }

        return llvm::success();
    }
};

void ToyToLLVMLoweringPass::runOnOperation() {
    if (debug) {
        llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_MAGENTA);
        llvm::errs() << "[ToyToLLVMLoweringPass]\n";
        llvm::errs().resetColor();
    }

    // Define the conversion target
    mlir::LLVMConversionTarget target(getContext());

    target.addLegalOp<mlir::ModuleOp>();

    // Map types since converting MemRef types to LLVM
    mlir::LLVMTypeConverter typeConverter(&getContext());

    // Pattern set
    mlir::RewritePatternSet patterns(&getContext());
    mlir::populateAffineToStdConversionPatterns(patterns);
    mlir::populateSCFToControlFlowConversionPatterns(patterns);
    mlir::arith::populateArithToLLVMConversionPatterns(typeConverter, patterns);
    mlir::populateFinalizeMemRefToLLVMConversionPatterns(typeConverter, patterns);
    mlir::cf::populateControlFlowToLLVMConversionPatterns(typeConverter, patterns);
    mlir::populateFuncToLLVMConversionPatterns(typeConverter, patterns);

    // Remaining toy op
    patterns.add<PrintOpLoweringToLLVM>(&getContext());

    // Apply the patterns
    if (mlir::failed(mlir::applyFullConversion(getOperation(), target, std::move(patterns))))
        signalPassFailure();
}

void ToyToLLVMLoweringPass::getDependentDialects(mlir::DialectRegistry& registry) const {
    registry.insert<mlir::LLVM::LLVMDialect>();
    registry.insert<mlir::scf::SCFDialect>();
    registry.insert<mlir::cf::ControlFlowDialect>();
}

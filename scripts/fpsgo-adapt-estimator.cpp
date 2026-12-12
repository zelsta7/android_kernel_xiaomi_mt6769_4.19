// SPDX-License-Identifier: GPL-2.0
/* Adapt the pinned Rock strict-CFI estimator before any code generation. */
#include "llvm/Analysis/ModuleSummaryAnalysis.h"
#include "llvm/Analysis/ProfileSummaryInfo.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Local.h"

using namespace llvm;

static int fail(const Twine &message)
{
	errs() << "FPSGO estimator: " << message << '\n';
	return 1;
}

static void remove_donor_code_model(Module &module)
{
	NamedMDNode *flags = module.getNamedMetadata("llvm.module.flags");
	SmallVector<MDNode *, 16> keep;

	if (!flags)
		return;
	for (MDNode *flag : flags->operands()) {
		if (flag->getNumOperands() > 1) {
			auto *key = dyn_cast<MDString>(flag->getOperand(1));
			if (key && key->getString() == "Code Model")
				continue;
		}
		keep.push_back(flag);
	}
	flags->clearOperands();
	for (MDNode *flag : keep)
		flags->addOperand(flag);
}

int main(int argc, char **argv)
{
	if (argc != 3)
		return fail("expected input bitcode and output bitcode");
	auto input = MemoryBuffer::getFile(argv[1]);
	if (!input)
		return fail(input.getError().message());
	auto contents = getBitcodeModuleList((*input)->getMemBufferRef());
	if (!contents)
		return fail(toString(contents.takeError()));
	if (contents->size() != 2)
		return fail("expected the two original split-LTO modules");

	LLVMContext context;
	std::vector<std::unique_ptr<Module>> modules;
	std::vector<bool> hasSummary;
	unsigned int allocations = 0, definitions = 0;
	for (auto &part : *contents) {
		auto info = part.getLTOInfo();
		if (!info)
			return fail(toString(info.takeError()));
		hasSummary.push_back(info->HasSummary);
		auto parsed = part.parseModule(context);
		if (!parsed)
			return fail(toString(parsed.takeError()));
		Module &module = **parsed;
		if (module.getTargetTriple().getArch() != Triple::aarch64 ||
		    !module.getModuleInlineAsm().empty())
			return fail("unexpected target or module assembly");

		Function *allocator = module.getFunction("kmem_cache_alloc_trace");
		SmallVector<CallInst *, 2> calls;
		for (Function &function : module) {
			if (function.isIntrinsic())
				continue;
			function.addFnAttr("target-cpu", "generic");
			function.addFnAttr("target-features",
					  "+v8a,+reserve-x18,-fp-armv8,-neon");
			function.addFnAttr(Attribute::NoImplicitFloat);
			if (function.isDeclaration())
				continue;
			function.addFnAttr(Attribute::ShadowCallStack);
			definitions++;
			for (Instruction &instruction : instructions(function)) {
				if (instruction.getType()->isVectorTy() ||
				    instruction.getType()->isFloatingPointTy())
					return fail("unexpected floating point or vector IR");
				for (Value *operand : instruction.operands())
					if (operand->getType()->isVectorTy() ||
					    operand->getType()->isFloatingPointTy())
						return fail("unexpected floating point or vector operand");
				auto *call = dyn_cast<CallInst>(&instruction);
				if (!call)
					continue;
				if (call->isInlineAsm())
					return fail("unexpected inline assembly");
				if (allocator && call->getCalledFunction() == allocator)
					calls.push_back(call);
			}
		}
		/* The donor was compiled with a standalone code model.  Let the
		 * kernel's own AArch64 relocatable-link settings choose the model;
		 * retaining the donor flag makes ThinLTO emit absolute MOVW relocs
		 * for unrelated kernel objects. */
		remove_donor_code_model(module);
		for (CallInst *call : calls) {
			if (call->arg_size() != 3)
				return fail("unexpected allocator signature");
			auto *flags = dyn_cast<ConstantInt>(call->getArgOperand(1));
			auto *size = dyn_cast<ConstantInt>(call->getArgOperand(2));
			if (!flags || flags->getZExtValue() != 0x014080c0 || !size ||
			    (size->getZExtValue() != 672 && size->getZExtValue() != 472))
				return fail("unexpected embedded allocation");
			IRBuilder<> builder(call);
			auto helper = module.getOrInsertFunction("fpsgo_estimator_zalloc",
				FunctionType::get(builder.getPtrTy(),
						  {builder.getInt64Ty()}, false));
			auto *replacement = builder.CreateCall(helper, {size});
			replacement->setDebugLoc(call->getDebugLoc());
			call->replaceAllUsesWith(replacement);
			Value *cache = call->getArgOperand(0);
			call->eraseFromParent();
			RecursivelyDeleteTriviallyDeadInstructions(cache);
			allocations++;
		}
		if (allocator) {
			if (!allocator->use_empty())
				return fail("remaining donor allocator use");
			allocator->eraseFromParent();
		}
		if (GlobalVariable *cache = module.getGlobalVariable("kmalloc_caches")) {
			cache->removeDeadConstantUsers();
			if (!cache->use_empty())
				return fail("remaining donor slab-cache access");
			cache->eraseFromParent();
		}
		if (verifyModule(module, &errs()))
			return fail("adapted module failed verification");
		modules.push_back(std::move(*parsed));
	}
	if (allocations != 2 || definitions != 16 ||
	    !modules[1]->getNamedMetadata("cfi.functions"))
		return fail("unexpected allocation, function or CFI inventory");

	std::error_code error;
	raw_fd_ostream output(argv[2], error, sys::fs::OF_None);
	if (error)
		return fail(error.message());
	BitcodeWriter writer(output);
	for (unsigned int i = 0; i < modules.size(); i++) {
		const auto &module = modules[i];
		// Recompute summaries and hashes after changing calls and attributes.
		ProfileSummaryInfo profile(*module);
		auto summary = buildModuleSummaryIndex(*module,
			[](const Function &) -> BlockFrequencyInfo * { return nullptr; },
			&profile);
		writer.writeModule(*module, true, hasSummary[i] ? &summary : nullptr, true);
	}
	writer.writeSymtab();
	writer.writeStrtab();
	outs() << "Adapted " << definitions << " functions and " << allocations
	       << " allocations; preserved both CFI/LTO modules\n";
	return 0;
}

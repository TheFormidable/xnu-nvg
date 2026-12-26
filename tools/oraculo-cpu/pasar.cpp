// SPDX-License-Identifier: GPL-3.0-only
// pasar <in.bc> <out.bc> <nombre>: deja el NVVM de air2nvvm (kernel) ejecutable en x86: cadenas/cargas/almacenes nv.glv
// -> GEP/load/store, intrinsecos de hilo -> runtime.cpp; tabla y push quedan en o_table_<nombre> / o_push_<nombre>.
#include "llvm/IR/Module.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Triple.h"
using namespace llvm;
int main(int argc,char**argv){ LLVMContext C; SMDiagnostic E; auto M=parseIRFile(argv[1],E,C);
 M->setTargetTriple("x86_64-unknown-linux-gnu"); M->setDataLayout("");
 std::vector<CallInst*> calls; for(Function&F:*M) for(auto&B:F) for(auto&I:B) if(auto*c=dyn_cast<CallInst>(&I)) if(c->getCalledFunction()) calls.push_back(c);
 auto*I32=Type::getInt32Ty(C); auto*V=Type::getVoidTy(C);
 for(CallInst*c:calls){ StringRef n=c->getCalledFunction()->getName(); IRBuilder<> B(c); Value*r=nullptr; bool done=true;
  if(n.starts_with("nv.glv.accesschain")){ std::vector<Value*> ix; for(unsigned i=2;i<c->arg_size();i++) ix.push_back(c->getArgOperand(i)); r=B.CreateGEP(c->getArgOperand(1)->getType(),c->getArgOperand(0),ix); }
  else if(n.starts_with("nv.glv.load")) r=B.CreateLoad(c->getType(),c->getArgOperand(0));
  else if(n.starts_with("nv.glv.store")) B.CreateStore(c->getArgOperand(1),c->getArgOperand(0));
  else if(n.starts_with("nv.glv.adjust")) r=c->getArgOperand(0);
  else if(n=="llvm.nvvm.read.sreg.i32") r=B.CreateCall(M->getOrInsertFunction("o_sreg",I32,I32),{c->getArgOperand(0)});
  else if(n=="llvm.nvvm.barrier0") B.CreateCall(M->getOrInsertFunction("o_barrier",V));
  else if(n=="llvm.nvvm.membar") {}
  else if(n.starts_with("llvm.nvvm.shfl")||n.starts_with("llvm.nvvm.vote")){
    bool vote=n.contains("vote"); int kind= n.contains("idx")?0:n.contains("up")?1:n.contains("down")?2:n.contains("bfly")?3:vote?4:-1;
    Value*a=c->getArgOperand(0),*b=c->getArgOperand(1); Value*v;
    if(vote){ v=B.CreateCall(M->getOrInsertFunction("o_vote",I32,I32,I32),{a,B.CreateZExt(b,I32)}); }
    else v=B.CreateCall(M->getOrInsertFunction("o_shfl",I32,I32,I32,I32),{B.getInt32(kind),a,b});
    Value*s=UndefValue::get(c->getType()); s=B.CreateInsertValue(s,v,0); r=B.CreateInsertValue(s,B.getTrue(),1); }
  else done=false;
  if(done){ if(r) c->replaceAllUsesWith(r); c->eraseFromParent(); } }
 for(GlobalVariable&g:M->globals()){ if(g.getName().starts_with("nvmtl.")){ g.setConstant(false); g.setLinkage(GlobalValue::ExternalLinkage); g.setInitializer(Constant::getNullValue(g.getValueType())); g.setName(Twine(g.getName()=="nvmtl.table"?"o_table_":"o_push_")+argv[3]); } }
 M->getFunction("main_4")->setName(argv[3]);
 for(Function&F:*M) if(!F.isDeclaration()) F.removeFnAttr(Attribute::NoInline);
 if(auto*nmd=M->getNamedMetadata("glvc.bindings")) nmd->eraseFromParent();
 std::error_code ec; raw_fd_ostream o(argv[2],ec); WriteBitcodeToFile(*M,o); }

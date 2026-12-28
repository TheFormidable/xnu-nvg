#include "lower.h"

namespace a2n {
Lower::RqOpts Lower::rqOpts(CallInst *ci, unsigned c0, unsigned anyIdx, bool inst) {
  for (unsigned k : {6u, 7u, 8u}) {
    auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(c0 + k));
    if (!c || c->getSExtValue() != (k == 8 ? 0 : -1))
      fail("unsupported", "ray tracing call with operand " + std::to_string(c0 + k) + " not at its measured value");
  }
  if (inst) {
    auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(c0 + 9));
    if (!c || !c->isZero()) fail("unsupported", "ray tracing call with operand " + std::to_string(c0 + 9) + " set (not measured)");
  }
  const int64_t top[6] = {1, 2, 2, 2, 2, 7};  // largest of c0..c5 (c5: assumed geometry types, triangle 1, box 2, curve 4; a hint)
  for (unsigned k = 0; k < 6; ++k)
    if (auto *c = dyn_cast<ConstantInt>(ci->getArgOperand(c0 + k)); c && (c->getSExtValue() < 0 || c->getSExtValue() > top[k]))
      fail("unsupported", "ray tracing call with option operand " + std::to_string(c0 + k) + " = " + std::to_string(c->getSExtValue()) + " (not measured)");
  Type *i32 = B.getInt32Ty();
  auto op = [&](unsigned k) { return B.CreateZExtOrTrunc(ci->getArgOperand(c0 + k), i32); };
  auto eq = [&](Value *v, unsigned x) { return B.CreateICmpEQ(v, B.getInt32(x)); };
  auto bit = [&](Value *cond, unsigned f) { return B.CreateSelect(cond, B.getInt32(f), B.getInt32(0)); };
  Value *ccw = eq(op(0), 1), *tc = op(1), *gc = op(2), *oc = op(3), *fo = op(4);
  Value *front = B.CreateSelect(ccw, eq(tc, 2), eq(tc, 1)), *back = B.CreateSelect(ccw, eq(tc, 1), eq(tc, 2));
  Value *f = B.getInt32(0);
  f = B.CreateOr(f, bit(eq(fo, 1), 0x1));      // OpaqueKHR
  f = B.CreateOr(f, bit(eq(fo, 2), 0x2));      // NoOpaqueKHR
  f = B.CreateOr(f, bit(B.CreateICmpNE(B.CreateZExt(ci->getArgOperand(anyIdx), i32), B.getInt32(0)), 0x4));  // TerminateOnFirstHit
  f = B.CreateOr(f, bit(back, 0x10));          // CullBackFacingTriangles
  f = B.CreateOr(f, bit(front, 0x20));         // CullFrontFacingTriangles
  f = B.CreateOr(f, bit(eq(oc, 1), 0x40));     // CullOpaque
  f = B.CreateOr(f, bit(eq(oc, 2), 0x80));     // CullNoOpaque
  f = B.CreateOr(f, bit(eq(gc, 1), 0x100));    // SkipTriangles
  f = B.CreateOr(f, bit(eq(gc, 2), 0x200));    // SkipAABBs
  return {B.CreateTrunc(f, B.getInt16Ty()), ccw};
}
Value *Lower::rqQuery() {
  auto *st = StructType::getTypeByName(X.C, "struct.RTCRayQuery");
  if (!st) {
    Type *i8 = B.getInt8Ty(), *i16 = B.getInt16Ty(), *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy();
    Type *f3 = ArrayType::get(f, 3);
    // the layout NVIDIA's frontend gives the query (results/620.70.06-sm120/ir/rq_*.comp.ll)
    st = StructType::create(X.C, {i64, ArrayType::get(i32, 12), f3, f, f3, f, i16, i8, i8, i8, i8, i8, i8, f, i32, i32, i32,
                                  i32, i32, i32, i32, i32, f3, f3, f3, f3, f, f, f, f, i32, i64, ArrayType::get(i32, 2),
                                  ArrayType::get(i32, 2)}, "struct.RTCRayQuery");
  }
  auto *g = new GlobalVariable(X.M, st, false, GlobalValue::InternalLinkage, UndefValue::get(st), "nvmtl.rq", nullptr,
                               GlobalValue::NotThreadLocal, 5);
  std::string cast = "nv.glv.globalvaraddrspacecast" + g->getName().str();
  return B.CreateCall(X.decl(cast, B.getPtrTy(), {g->getType()}), {g});
}
// tags of an intersect / intersection_query family: [instancing.][triangle_data] only
void Lower::rqTags(StringRef tags, const std::string &what, bool &inst, bool &tri, bool &cd, bool *ws, bool *pm, bool *im) {
  inst = tri = cd = false; if (ws) *ws = false; if (pm) *pm = false; if (im) *im = false;
  if (tags.empty()) return;
  SmallVector<StringRef, 4> tok; tags.split(tok, '.');
  for (StringRef t : tok) {
    if (t == "instancing" && !inst) inst = true;
    else if (t == "triangle_data" && !tri) tri = true;
    else if (t == "curve_data" && !cd) cd = true;
    else if (t == "primitive_motion" && pm && !*pm) *pm = true;
    else if (t == "instance_motion" && im && !*im) *im = true;
    else if (t == "world_space_data" && ws && inst && !*ws) *ws = true;
    else fail("unsupported", what + " with " + t.str() + " (only [instancing,] triangle_data[, world_space_data] is lowered)");
  }
}
void Lower::rqTrace(Value *q, CallInst *ci, unsigned base, bool inst, Value *flags) {
  // base: origin, direction, tmin, tmax, structure, [mask]
  Value *as = B.CreatePtrToInt(ci->getArgOperand(base + 4), B.getInt64Ty());
  Value *mask = inst ? B.CreateTrunc(ci->getArgOperand(base + 5), B.getInt8Ty()) : (Value *)B.getInt8(0xff);
  Value *org = ci->getArgOperand(base), *dir = ci->getArgOperand(base + 1);
  auto e = [&](Value *v, unsigned i) { return B.CreateExtractElement(v, i); };
  Type *pt = B.getPtrTy(), *i16 = B.getInt16Ty(), *f = B.getFloatTy();
  B.CreateCall(X.decl("nv_rq_trace", B.getVoidTy(), {pt, i16, i16, B.getInt64Ty(), i16, B.getInt8Ty(), f, f, f, f, f, f, f, f}),
               {q, B.getInt16(0), B.getInt16(2), as, flags, mask, e(org, 0), e(org, 1), e(org, 2), ci->getArgOperand(base + 2),
                e(dir, 0), e(dir, 1), e(dir, 2), ci->getArgOperand(base + 3)});
}
Value *Lower::mi(unsigned offset, Type *t) {
  return B.CreateAlignedLoad(t, B.CreateConstInBoundsGEP1_32(B.getInt8Ty(), movingInstance, offset), Align(offset % 8 ? 4 : 8));
}
Value *Lower::rqRead(Value *q, const std::string &fn, Type *t) {
  return B.CreateCall(X.decl("nv_rq_" + fn, t, {B.getPtrTy(), B.getInt16Ty()}), {q, B.getInt16(0)});
}
Lower::CurveState Lower::curveState(Function *F) {
  IRBuilder<> A(&*F->getEntryBlock().getFirstInsertionPt());
  CurveState s = {A.CreateAlloca(A.getFloatTy()), A.CreateAlloca(A.getInt32Ty()), A.CreateAlloca(A.getInt32Ty()),
                  A.CreateAlloca(A.getInt32Ty()), A.CreateAlloca(A.getInt64Ty()), A.CreateAlloca(A.getInt32Ty()),
                  A.CreateAlloca(A.getFloatTy())};
  return s;
}
void Lower::curveReset(const CurveState &s, Value *structure, Value *flags) {
  B.CreateStore(B.CreatePtrToInt(structure, B.getInt64Ty()), s.as);
  B.CreateStore(B.CreateZExt(flags, B.getInt32Ty()), s.flags);
  B.CreateStore(ConstantFP::get(B.getFloatTy(), 0.0), s.u);
  B.CreateStore(B.getInt32(-1), s.prim);
}
// at a box candidate: branches to other (not a curve), or to head (the curve was committed or missed)
void Lower::curveCandidate(Value *q, const CurveState &s, BasicBlock *head, BasicBlock *other, Value *time) {
  Type *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy(), *pt = B.getPtrTy();
  Function *F = head->getParent();
  Value *inst = rqRead(q, "read_candidate_instance_idx", i32), *geom = rqRead(q, "read_candidate_geometry_idx", i32),
        *prim = rqRead(q, "read_candidate_primitive_idx", i32);
  std::vector<Value *> a = {B.CreateLoad(i64, s.as), B.CreateLoad(i32, s.flags), inst, geom, prim};
  for (const char *w : {"origin", "direction"})
    for (char c : {'x', 'y', 'z'}) a.push_back(rqRead(q, std::string("read_candidate_object_ray_") + w + "_" + c, f));
  a.push_back(rqRead(q, "read_ray_tmin", f));
  a.push_back(rqRead(q, "read_committed_ray_tmax", f));
  a.push_back(time ? time : ConstantFP::get(f, 0.0));   // moving curves: the ray's time
  Value *u = B.CreateAlloca(f);   // moved to the entry block below
  cast<AllocaInst>(u)->moveBefore(&*F->getEntryBlock().getFirstInsertionPt());
  a.push_back(s.t); a.push_back(u);
  Value *r = B.CreateCall(X.decl("__nvg_curve", i32, {i64, i32, i32, i32, i32, f, f, f, f, f, f, f, f, f, pt, pt}), a);
  BasicBlock *hit = BasicBlock::Create(X.C, "curve.commit", F);
  SwitchInst *sw = B.CreateSwitch(r, head);
  sw->addCase(B.getInt32(0), other);
  sw->addCase(B.getInt32(1), hit);
  B.SetInsertPoint(hit);
  B.CreateStore(B.CreateLoad(f, u), s.u);
  B.CreateStore(inst, s.inst); B.CreateStore(geom, s.geom); B.CreateStore(prim, s.prim);
  B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, B.getInt16Ty(), f}),
               {q, B.getInt16(0), B.CreateLoad(f, s.t)});
  B.CreateBr(head);
}
Lower::MotionState Lower::motionState(Function *F) {
  IRBuilder<> A(&*F->getEntryBlock().getFirstInsertionPt());
  Type *f = A.getFloatTy(), *i32 = A.getInt32Ty(), *i64 = A.getInt64Ty();
  return {A.CreateAlloca(f), A.CreateAlloca(f), A.CreateAlloca(f), A.CreateAlloca(i32), A.CreateAlloca(i32), A.CreateAlloca(i32),
          A.CreateAlloca(i32), A.CreateAlloca(i64), A.CreateAlloca(i32), A.CreateAlloca(f), A.CreateAlloca(i32)};
}
// at a box candidate: branches to other (not a moving triangle), or to head (missed), or commits and goes to head. A
// non-opaque hit goes to ask when there is one (the intersection functions, which continue at the returned block). The
// candidate is written to scratch and kept only when the hit is committed (a rejected one must not replace the
// committed hit's).
BasicBlock *Lower::motionCandidate(Value *q, const MotionState &s, BasicBlock *head, BasicBlock *other, BasicBlock *ask,
                                   MotionCandidate &c) {
  Type *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy(), *pt = B.getPtrTy();
  Function *F = head->getParent();
  Value *inst = rqRead(q, "read_candidate_instance_idx", i32), *geom = rqRead(q, "read_candidate_geometry_idx", i32),
        *prim = rqRead(q, "read_candidate_primitive_idx", i32);
  std::vector<Value *> a = {B.CreateLoad(i64, s.as), B.CreateLoad(i32, s.flags), inst, geom, prim};
  for (const char *w : {"origin", "direction"})
    for (char k : {'x', 'y', 'z'}) a.push_back(rqRead(q, std::string("read_candidate_object_ray_") + w + "_" + k, f));
  a.push_back(B.CreateLoad(f, s.time));
  a.push_back(rqRead(q, "read_ray_tmin", f));
  a.push_back(rqRead(q, "read_committed_ray_tmax", f));
  IRBuilder<> A(&*F->getEntryBlock().getFirstInsertionPt());
  c = {A.CreateAlloca(f), A.CreateAlloca(f), A.CreateAlloca(f), A.CreateAlloca(i32)};
  a.push_back(c.t); a.push_back(c.u); a.push_back(c.v); a.push_back(c.front);
  Value *r = B.CreateCall(X.decl("__nvg_motion", i32, {i64, i32, i32, i32, i32, f, f, f, f, f, f, f, f, f, pt, pt, pt, pt}), a);
  BasicBlock *hit = BasicBlock::Create(X.C, "motion.commit", F);
  SwitchInst *sw = B.CreateSwitch(r, head);
  sw->addCase(B.getInt32(0), other);
  sw->addCase(B.getInt32(1), hit);
  sw->addCase(B.getInt32(3), ask ? ask : hit);
  B.SetInsertPoint(hit);
  B.CreateStore(B.CreateLoad(f, c.u), s.u); B.CreateStore(B.CreateLoad(f, c.v), s.v); B.CreateStore(B.CreateLoad(i32, c.front), s.front);
  B.CreateStore(inst, s.inst); B.CreateStore(geom, s.geom); B.CreateStore(prim, s.prim);
  B.CreateStore(B.getInt32(1), s.hit);
  B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, B.getInt16Ty(), f}),
               {q, B.getInt16(0), B.CreateLoad(f, c.t)});
  B.CreateBr(head);
  return hit;
}
Value *Lower::motionHit(Value *q, const MotionState &s) {
  Type *i32 = B.getInt32Ty();
  Value *is = B.CreateICmpEQ(B.CreateZExt(rqRead(q, "read_committed_status", B.getInt8Ty()), i32), B.getInt32(2));
  is = B.CreateAnd(is, B.CreateICmpNE(B.CreateLoad(i32, s.hit), B.getInt32(0)));
  const std::pair<const char *, Value *> ids[] = {{"instance_idx", s.inst}, {"geometry_idx", s.geom}, {"primitive_idx", s.prim}};
  for (auto &k : ids)
    is = B.CreateAnd(is, B.CreateICmpEQ(rqRead(q, std::string("read_committed_") + k.first, i32), B.CreateLoad(i32, k.second)));
  return is;
}
// Metal's committed intersection type: a committed box that is the curve committed above is a curve (3)
Value *Lower::curveStatus(Value *q, const CurveState &s) {
  Type *i32 = B.getInt32Ty();
  Value *st = B.CreateZExt(rqRead(q, "read_committed_status", B.getInt8Ty()), i32);
  Value *is = B.CreateICmpEQ(st, B.getInt32(2));
  const std::pair<const char *, Value *> ids[] = {{"instance_idx", s.inst}, {"geometry_idx", s.geom}, {"primitive_idx", s.prim}};
  for (auto &k : ids)
    is = B.CreateAnd(is, B.CreateICmpEQ(rqRead(q, std::string("read_committed_") + k.first, i32), B.CreateLoad(i32, k.second)));
  return B.CreateSelect(is, B.getInt32(3), st);
}
// M36: intersect() with a table. The table's buffer is 31 buffer addresses (the table's [[buffer(n)]] bindings), padding
// to 256 bytes, then one 64-bit id per entry: 0 empty, ~0 the opaque triangle function, else 1 + the function's position
// among the pipeline's linked functions (!nvg.isect, written by air2nvvm_link). Entry = the instance's offset (Vulkan's
// instance shader binding table record offset); geometry offsets are 0 (NVGMetal refuses others). An empty entry
// accepts a triangle and ignores a box. Each candidate is a switch over the linked functions; the call is expanded
// before main_4 is built, so that the functions are inlined and lowered like the rest of the kernel (the reference driver
// does the same with its translator).
void Lower::intersectTable(CallInst *ci, StringRef name, Value *q, const RqOpts &o, unsigned ift, Value *ct,
                      BasicBlock *head, BasicBlock *conf, const MotionCandidate *moving) {
  Type *i8 = B.getInt8Ty(), *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy(), *pt = B.getPtrTy(), *i16 = B.getInt16Ty();
  Function *F = head->getParent();
  Value *tbl = ci->getArgOperand(ift), *payload = ci->getArgOperand(ift + 1);
  const unsigned as = tbl->getType()->getPointerAddressSpace();
  Value *base = B.CreatePtrToInt(tbl, i64);
  auto load64 = [&](Value *addr) { return B.CreateAlignedLoad(i64, B.CreateIntToPtr(addr, PointerType::get(X.C, as)), Align(8)); };
  // the instance's offset (low 23 bits) plus its structure's geometry offsets (bit 23: one entry per geometry)
  Value *sbt = rqRead(q, "read_candidate_instance_contribution_to_hit_group_index", i32);
  Value *off = B.CreateZExt(B.CreateAdd(B.CreateAnd(sbt, B.getInt32(0x7fffff)),
                                        B.CreateMul(B.CreateLShr(sbt, 23), rqRead(q, "read_candidate_geometry_idx", i32))), i64);
  if (movingInstance) off = B.CreateAdd(off, B.CreateZExt(mi(16, i32), i64));   // the moving instance's own offset
  Value *id = load64(B.CreateAdd(base, B.CreateAdd(B.getInt64(256), B.CreateShl(off, 3))));
  Value *isTri = B.CreateICmpEQ(ct, B.getInt8(0));
  BasicBlock *tri = BasicBlock::Create(X.C, "ift.tri", F, conf), *box = BasicBlock::Create(X.C, "ift.box", F, conf);
  // moving: the candidate is a box that motion_rt.c found to be a non-opaque moving triangle, to the triangle functions
  if (moving) B.CreateBr(tri), box->eraseFromParent();
  else B.CreateCondBr(isTri, tri, box);
  NamedMDNode *nm = X.M.getNamedMetadata("nvg.isect");
  for (int isBox = 0; isBox < (moving ? 1 : 2); ++isBox) {
    B.SetInsertPoint(isBox ? box : tri);
    SwitchInst *sw = B.CreateSwitch(id, head);
    if (!isBox) { sw->addCase(B.getInt64(0), conf); sw->addCase(B.getInt64(~0ull), conf); }
    for (unsigned k = 0; nm && k < nm->getNumOperands(); ++k) {
      MDNode *e = nm->getOperand(k);
      auto *vm = dyn_cast_or_null<ValueAsMetadata>(e->getOperand(0).get());
      auto *fn = vm ? dyn_cast<Function>(vm->getValue()->stripPointerCasts()) : nullptr;
      if (!fn || fn->isDeclaration()) fail("metadata", "a linked intersection function has no definition");
      if ((mdstr(e->getOperand(2)) == "air.bounding_box") != (isBox != 0)) continue;
      int64_t fid = mdint(e->getOperand(1));
      auto *outs = dyn_cast<MDNode>(e->getOperand(3)), *ins = dyn_cast<MDNode>(e->getOperand(4));
      if (!outs || !ins || ins->getNumOperands() != fn->arg_size()) fail("metadata", "intersection function " + fn->getName().str() + ": arguments not described");
      BasicBlock *cb = BasicBlock::Create(X.C, "ift." + fn->getName(), F, conf);
      sw->addCase(B.getInt64(fid), cb);
      B.SetInsertPoint(cb);
      auto rd = [&](const std::string &what, Type *t) { return rqRead(q, "read_" + what, t); };
      auto vec3 = [&](const std::string &what) {
        Value *v = UndefValue::get(FixedVectorType::get(f, 3));
        const char *c = "xyz";
        for (unsigned i = 0; i < 3; ++i) v = B.CreateInsertElement(v, rd(what + "_" + c[i], f), (uint64_t)i);
        return v;
      };
      std::vector<Value *> args;
      for (unsigned a = 0; a < fn->arg_size(); ++a) {
        auto *an = dyn_cast<MDNode>(ins->getOperand(a));
        if (!an || an->getNumOperands() < 2) fail("metadata", "intersection function argument without a role");
        std::string role = mdstr(an->getOperand(1));
        Type *ty = fn->getArg(a)->getType();
        Value *v = nullptr;
        if (role == "air.primitive_id") v = rd("candidate_primitive_idx", i32);
        else if (role == "air.primitive_data" && ty->isPointerTy())
          v = primData(movingInstance ? mi(0, i64) : ci->getArgOperand(4), B.getTrue(), q, "candidate", ty);
        else if (role == "air.geometry_id") v = rd("candidate_geometry_idx", i32);
        else if (role == "air.instance_id") v = movingInstance ? mi(8, i32) : rd("candidate_instance_idx", i32);
        else if (role == "air.user_instance_id") v = movingInstance ? mi(12, i32) : rd("candidate_instance_id", i32);
        else if (role == "air.min_distance") v = rd("ray_tmin", f);
        else if (role == "air.max_distance") v = rd("committed_ray_tmax", f);
        else if (role == "air.time" && name.contains("_motion")) v = ci->getArgOperand(ift - 1);   // the ray's time
        else if (role == "air.distance" && !isBox) v = moving ? (Value *)B.CreateLoad(f, moving->t) : rd("candidate_ray_tmax", f);
        else if (role == "air.front_facing" && !isBox) {
          v = B.CreateXor(moving ? B.CreateICmpNE(B.CreateLoad(i32, moving->front), B.getInt32(0)) : rd("candidate_triangle_face", B.getInt1Ty()), o.ccw);
          if (movingInstance) v = B.CreateXor(v, B.CreateICmpNE(mi(24, i32), B.getInt32(0)));
        }
        else if (role == "air.barycentric_coord" && !isBox) {
          v = UndefValue::get(FixedVectorType::get(f, 2));
          v = B.CreateInsertElement(v, moving ? (Value *)B.CreateLoad(f, moving->u) : rd("candidate_triangle_u", f), (uint64_t)0);
          v = B.CreateInsertElement(v, moving ? (Value *)B.CreateLoad(f, moving->v) : rd("candidate_triangle_v", f), (uint64_t)1);
        } else if (role == "air.origin") v = vec3("candidate_object_ray_origin");
        else if (role == "air.direction") v = vec3("candidate_object_ray_direction");
        else if (role == "air.world_space_origin") v = movingInstance ? ci->getArgOperand(0) : vec3("world_ray_origin");
        else if (role == "air.world_space_direction") v = movingInstance ? ci->getArgOperand(1) : vec3("world_ray_direction");
        else if (role == "air.payload") {
          if (isa<ConstantPointerNull>(payload)) fail("unsupported", "an intersection function takes a payload but intersect() passes none");
          v = B.CreatePointerBitCastOrAddrSpaceCast(payload, ty);
        } else if (role == "air.buffer") {
          int64_t loc = after(an, "air.location_index", -1);
          if (loc < 0 || loc >= 31 || !ty->isPointerTy()) fail("unsupported", "intersection function buffer argument without a buffer slot");
          v = B.CreateIntToPtr(load64(B.CreateAdd(base, B.getInt64(8 * loc))), ty);
        }
        if (!v || v->getType() != ty) fail("unsupported", "intersection function argument " + role + " is not lowered");
        args.push_back(v);
      }
      CallInst *dc = B.CreateCall(fn, args);
      // the function's {accept, distance}: located by the outputs' roles
      int accept = -1, dist = -1;
      for (unsigned r = 0; r < outs->getNumOperands(); ++r) {
        auto *on = dyn_cast<MDNode>(outs->getOperand(r));
        std::string role = on && on->getNumOperands() ? mdstr(on->getOperand(0)) : "";
        if (role == "air.accept_intersection") accept = (int)r;
        else if (role == "air.distance") dist = (int)r;
        else fail("unsupported", "intersection function result " + role + " is not lowered");
      }
      if (accept < 0 || (isBox && dist < 0)) fail("unsupported", "intersection function without an accept (and, for a box, a distance) result");
      const bool st = fn->getReturnType()->isStructTy();
      Value *ok = st ? B.CreateExtractValue(dc, (unsigned)accept) : (Value *)dc;
      ok = B.CreateTrunc(ok, B.getInt1Ty());
      if (!isBox) {
        B.CreateCondBr(ok, conf, head);
      } else {
        Value *t = B.CreateExtractValue(dc, (unsigned)dist);
        ok = B.CreateAnd(ok, B.CreateAnd(B.CreateFCmpOGE(t, rd("ray_tmin", f)), B.CreateFCmpOLE(t, rd("committed_ray_tmax", f))));
        BasicBlock *hit = BasicBlock::Create(X.C, "ift.box.commit", F, conf);
        B.CreateCondBr(ok, hit, head);
        B.SetInsertPoint(hit);
        B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, i16, f}), {q, B.getInt16(0), t});
        B.CreateBr(head);
      }
    }
  }
  B.SetInsertPoint(ci);
}
// [[primitive_data]] of the query's candidate or committed intersection. The structure's header holds, per instance, a
// pointer to that structure's geometry table; the 16 bytes before it for geometry g are { data address, stride }
// (nvg_rt.c table_prepare). Null when there is no intersection or the geometry has no data.
static Function *primDataFn(Ctx &X) {
  if (Function *f = X.M.getFunction("__nvg_prim_data")) return f;
  IRBuilder<> A(X.C);
  Type *i1 = A.getInt1Ty(), *i32 = A.getInt32Ty(), *i64 = A.getInt64Ty();
  Function *fn = Function::Create(FunctionType::get(i64, {i64, i1, i32, i32, i32}, false), GlobalValue::InternalLinkage,
                                  "__nvg_prim_data", X.M);
  BasicBlock *entry = BasicBlock::Create(X.C, "entry", fn), *hit = BasicBlock::Create(X.C, "hit", fn),
             *inst = BasicBlock::Create(X.C, "inst", fn), *geo = BasicBlock::Create(X.C, "geo", fn),
             *none = BasicBlock::Create(X.C, "none", fn);
  auto load = [&](Type *t, Value *addr) { return A.CreateAlignedLoad(t, A.CreateIntToPtr(addr, A.getPtrTy(1)), Align(t->getPrimitiveSizeInBits() / 8)); };
  A.SetInsertPoint(none); A.CreateRet(A.getInt64(0));
  A.SetInsertPoint(entry); A.CreateCondBr(fn->getArg(1), hit, none);
  A.SetInsertPoint(hit);
  Value *header = load(i64, A.CreateSub(fn->getArg(0), A.getInt64(256)));
  A.CreateCondBr(A.CreateICmpNE(header, A.getInt64(0)), inst, none);
  A.SetInsertPoint(inst);
  Value *table = A.CreateAnd(load(i64, A.CreateAdd(header, A.CreateShl(A.CreateZExt(fn->getArg(2), i64), 3))),
                             A.getInt64(~15ull));   // the low bits are the instance's options (nvg_as_convert.comp)
  A.CreateCondBr(A.CreateICmpNE(table, A.getInt64(0)), geo, none);
  A.SetInsertPoint(geo);
  Value *e = A.CreateSub(table, A.CreateShl(A.CreateAdd(A.CreateZExt(fn->getArg(3), i64), A.getInt64(1)), 4));
  Value *data = load(i64, e), *stride = load(i32, A.CreateAdd(e, A.getInt64(8)));
  Value *at = A.CreateAdd(data, A.CreateMul(A.CreateZExt(fn->getArg(4), i64), A.CreateZExt(stride, i64)));
  A.CreateRet(A.CreateSelect(A.CreateICmpNE(data, A.getInt64(0)), at, A.getInt64(0)));
  return fn;
}
Value *Lower::primData(Value *structure, Value *hit, Value *q, const std::string &which, Type *ty) {
  Type *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty();
  Value *a[] = {structure->getType()->isPointerTy() ? B.CreatePtrToInt(structure, i64) : structure, hit,
                rqRead(q, "read_" + which + "_instance_idx", i32), rqRead(q, "read_" + which + "_geometry_idx", i32),
                rqRead(q, "read_" + which + "_primitive_idx", i32)};
  return B.CreateIntToPtr(B.CreateCall(primDataFn(X), a), ty);
}

// air.intersect[.instancing][.triangle_data][.primitive_motion]: intersector<>::intersect(), a whole query in one call
Value *Lower::intersect(CallInst *ci, StringRef name) {
  bool inst, tri, cd, ws, pm, im;
  StringRef tags = name == "air.intersect" ? StringRef() : name.drop_front(strlen("air.intersect."));
  rqTags(tags, "intersect()", inst, tri, cd, &ws, &pm, &im);
  if (im && !inst) fail("legalization", name.str() + ": instance_motion without instancing");
  const bool timed = pm || im;   // the ray's time comes before the table
  unsigned argc = ci->arg_size(), want = (inst ? 20 : 18) + timed;
  if (argc != want) fail("legalization", name.str() + " with " + std::to_string(argc) + " operands");
  unsigned ift = (inst ? 6 : 5) + timed;
  Value *ta = ci->getArgOperand(ift)->stripPointerCasts();
  auto *tg = dyn_cast<CallInst>(ta);
  const bool table = !isa<ConstantPointerNull>(ta) && !(tg && tg->getCalledFunction() && tg->getCalledFunction()->getName() == "air.get_null_intersection_function_table");
  RqOpts o = rqOpts(ci, ift + 3, argc - 1, inst);
  Type *pt = B.getPtrTy(), *i16 = B.getInt16Ty(), *i32 = B.getInt32Ty(), *i64 = B.getInt64Ty(), *f = B.getFloatTy();
  auto *rt = dyn_cast<StructType>(ci->getType());
  if (!rt) fail("legalization", "intersect() result is not a struct");
  bool wantData = false;   // .primitive_data is read
  for (User *u : ci->users()) {
    auto *ev = dyn_cast<ExtractValueInst>(u);
    if (!ev) fail("unsupported", "intersect() result used other than field by field");
    if (ev->getIndices()[0] == 4) wantData = true;
  }
  // everything goes into blocks of its own between the ones before ci and ci
  BasicBlock *pre = B.GetInsertBlock();
  BasicBlock *tail = pre->splitBasicBlock(ci->getIterator(), "rq.end");
  pre->getTerminator()->eraseFromParent();
  Function *F = pre->getParent();
  B.SetInsertPoint(pre);
  // the traversal loop of a traced query, leaving the insert point after it; `structure` is what the query traces. A
  // triangle candidate (non-opaque, since opaque ones commit themselves) is a hit, as Metal accepts triangles when no
  // intersection function is given; a bounding box without a function is no hit
  auto traverse = [&](Value *q, Value *structure, const RqOpts &opts, CurveState &cs, MotionState &ms) {
    Value *z = B.getInt16(0), *two = B.getInt16(2);
    if (cd) { cs = curveState(F); curveReset(cs, structure, opts.flags); }
    if (pm) {
      ms = motionState(F);
      B.CreateStore(B.CreatePtrToInt(structure, i64), ms.as);
      B.CreateStore(B.CreateZExt(opts.flags, i32), ms.flags);
      B.CreateStore(ci->getArgOperand(ift - 1), ms.time);
      B.CreateStore(B.getInt32(0), ms.hit);
    }
    BasicBlock *done = BasicBlock::Create(X.C, "rq.done", F, tail), *head = BasicBlock::Create(X.C, "rq.head", F, done),
               *body = BasicBlock::Create(X.C, "rq.body", F, done), *conf = BasicBlock::Create(X.C, "rq.commit", F, done);
    B.CreateBr(head);
    B.SetInsertPoint(head);
    Value *more = B.CreateCall(X.decl("nv_rq_proceed", B.getInt1Ty(), {pt, i16, i16}), {q, z, two});
    B.CreateCondBr(more, body, done);
    B.SetInsertPoint(body);
    Value *ct = rqRead(q, "read_candidate_type", B.getInt8Ty());
    if (cd || pm) {
      BasicBlock *other = BasicBlock::Create(X.C, "rq.other", F, conf), *box = BasicBlock::Create(X.C, "rq.ourbox", F, conf);
      B.CreateCondBr(B.CreateICmpEQ(ct, B.getInt8(0)), other, box);
      B.SetInsertPoint(box);
      if (pm) {
        BasicBlock *next = cd ? BasicBlock::Create(X.C, "rq.curve", F, conf) : other;
        BasicBlock *ask = table ? BasicBlock::Create(X.C, "motion.ask", F, conf) : nullptr;
        MotionCandidate cand;
        BasicBlock *commit = motionCandidate(q, ms, head, next, ask, cand);
        if (ask) {
          B.SetInsertPoint(ask);
          intersectTable(ci, name, q, opts, ift, ct, head, commit, &cand);
        }
        if (cd) B.SetInsertPoint(next);
      }
      if (cd) curveCandidate(q, cs, head, other, pm ? B.CreateLoad(f, ms.time) : nullptr);
      B.SetInsertPoint(other);
    }
    if (table) intersectTable(ci, name, q, opts, ift, ct, head, conf, nullptr);
    else B.CreateCondBr(B.CreateICmpEQ(ct, B.getInt8(0)), conf, head);
    B.SetInsertPoint(conf);
    B.CreateCall(X.decl("nv_rq_commit_nonopaque_triangle_hit", B.getVoidTy(), {pt, i16}), {q, z});
    B.CreateBr(head);
    B.SetInsertPoint(done);
  };
  // the result's fields from a traversed query
  auto fields = [&](Value *q, const RqOpts &opts, CurveState &cs, MotionState &ms) {
    auto rd = [&](const char *fn, Type *t) { return rqRead(q, std::string("read_committed_") + fn, t); };
    std::vector<Value *> fld;
    Value *moving = pm ? motionHit(q, ms) : nullptr;
    Value *status = cd ? curveStatus(q, cs) : B.CreateZExt(rd("status", B.getInt8Ty()), i32);   // 0 none, 1 triangle, 2 box, 3 curve
    fld.push_back(pm ? B.CreateSelect(moving, B.getInt32(1), status) : status);
    fld.push_back(rd("ray_tmax", f));
    fld.push_back(rd("primitive_idx", i32));
    fld.push_back(rd("geometry_idx", i32));
    fld.push_back(wantData ? primData(movingInstance ? mi(0, i64) : ci->getArgOperand(4), B.CreateICmpNE(rqRead(q, "read_committed_status", B.getInt8Ty()), B.getInt8(0)), q, "committed", rt->getElementType(4)) : nullptr);
    if (inst) {
      fld.push_back(movingInstance ? mi(8, i32) : rd("instance_idx", i32));
      fld.push_back(movingInstance ? mi(12, i32) : rd("instance_id", i32));
    }
    if (tri) {
      Value *uv = UndefValue::get(FixedVectorType::get(f, 2));
      Value *bu = rd("triangle_u", f), *bv = rd("triangle_v", f), *face = rd("triangle_face", B.getInt1Ty());
      if (pm) {
        bu = B.CreateSelect(moving, B.CreateLoad(f, ms.u), bu);
        bv = B.CreateSelect(moving, B.CreateLoad(f, ms.v), bv);
        face = B.CreateSelect(moving, B.CreateICmpNE(B.CreateLoad(i32, ms.front), B.getInt32(0)), face);
      }
      uv = B.CreateInsertElement(uv, bu, (uint64_t)0);
      uv = B.CreateInsertElement(uv, bv, (uint64_t)1);
      fld.push_back(uv);
      if (movingInstance) face = B.CreateXor(face, B.CreateICmpNE(mi(24, i32), B.getInt32(0)));
      fld.push_back(B.CreateXor(face, opts.ccw));
    }
    if (ws) {
      // world_space_data: world_to_object then object_to_world, four float3 columns each (field 12 is world_to_object
      // column 3 in rt_intersect.air); NVIDIA gives the 3x4 matrix by rows (<4 x float> row r = component r of every
      // column); a moving instance has its own at the ray's time, column by column
      unsigned at = 100;
      for (const char *m : {"world_to_object", "object_to_world"}) {
        Value *row[3] = {};
        for (unsigned r = 0; r < 3 && !movingInstance; ++r)
          row[r] = B.CreateCall(X.decl(std::string("nv_rq_load_committed_") + m + "_row_" + std::to_string(r), FixedVectorType::get(f, 4),
                                       {pt, i16}), {q, B.getInt16(0)});
        for (unsigned c = 0; c < 4; ++c) {
          Value *col = UndefValue::get(FixedVectorType::get(f, 3));
          for (unsigned r = 0; r < 3; ++r)
            col = B.CreateInsertElement(col, movingInstance ? mi(at + (c * 3 + r) * 4, f) : B.CreateExtractElement(row[r], (uint64_t)c), (uint64_t)r);
          fld.push_back(col);
        }
        at = 52;
      }
    }
    if (cd) fld.push_back(B.CreateLoad(f, cs.u));
    if (rt->getNumElements() != fld.size()) fail("unsupported", name.str() + " result with " + std::to_string(rt->getNumElements()) + " fields (world_space_data is not lowered)");
    for (unsigned k = 0; k < fld.size(); ++k) {
      if (!fld[k]) fld[k] = Constant::getNullValue(rt->getElementType(k));
      if (fld[k]->getType() != rt->getElementType(k)) fail("legalization", name.str() + " result field " + std::to_string(k));
    }
    return fld;
  };
  Value *q = rqQuery();
  CurveState cs = {};
  MotionState ms = {};
  rqTrace(q, ci, 0, inst, o.flags);
  traverse(q, ci->getArgOperand(4), o, cs, ms);
  std::vector<Value *> fld = fields(q, o, cs, ms);
  if (im) {
    // the hardware's traversal skipped the moving instances (mask 0): each one's structure now, with the ray moved into
    // it and nothing past the closest hit so far; the fields of a closer hit replace the ones before
    IRBuilder<> A(&*F->getEntryBlock().getFirstInsertionPt());
    Value *rec = A.CreateAlloca(ArrayType::get(i64, 19)), *index = A.CreateAlloca(i32);
    std::vector<Value *> best;
    for (Type *t : rt->elements()) best.push_back(A.CreateAlloca(t));
    for (unsigned k = 0; k < fld.size(); ++k) B.CreateStore(fld[k], best[k]);
    B.CreateStore(B.getInt32(0), index);
    BasicBlock *end = BasicBlock::Create(X.C, "mi.done", F, tail), *head = BasicBlock::Create(X.C, "mi.head", F, end),
               *look = BasicBlock::Create(X.C, "mi.look", F, end), *body = BasicBlock::Create(X.C, "mi.trace", F, end),
               *next = BasicBlock::Create(X.C, "mi.next", F, end);
    B.CreateBr(head);
    B.SetInsertPoint(head);
    Value *found = B.CreateICmpNE(B.CreateLoad(i32, best[0]), B.getInt32(0));
    Value *any = B.CreateICmpNE(B.CreateAnd(B.CreateZExt(o.flags, i32), B.getInt32(4)), B.getInt32(0));   // any hit will do
    B.CreateCondBr(B.CreateAnd(found, any), end, look);
    B.SetInsertPoint(look);
    std::vector<Value *> a = {B.CreatePtrToInt(ci->getArgOperand(4), i64), B.CreateLoad(i32, index),
                              B.CreateZExtOrTrunc(ci->getArgOperand(5), i32), B.CreateZExt(o.flags, i32), ci->getArgOperand(ift - 1)};
    for (unsigned v : {0u, 1u})
      for (unsigned k = 0; k < 3; ++k) a.push_back(B.CreateExtractElement(ci->getArgOperand(v), k));
    a.push_back(rec);
    Value *r = B.CreateCall(X.decl("__nvg_minstance", i32, {i64, i32, i32, i32, f, f, f, f, f, f, f, pt}), a);
    SwitchInst *sw = B.CreateSwitch(r, end);
    sw->addCase(B.getInt32(1), next);
    sw->addCase(B.getInt32(2), body);
    B.SetInsertPoint(body);
    movingInstance = rec;
    Value *q2 = rqQuery(), *child = mi(0, i64);
    RqOpts theirs = o;
    theirs.flags = B.CreateTrunc(mi(20, i32), i16);
    Value *tmax = B.CreateSelect(B.CreateICmpNE(B.CreateLoad(i32, best[0]), B.getInt32(0)), B.CreateLoad(f, best[1]), ci->getArgOperand(3));
    std::vector<Value *> t = {q2, B.getInt16(0), B.getInt16(2), child, theirs.flags, B.getInt8(0xff)};
    for (unsigned k = 0; k < 3; ++k) t.push_back(mi(28 + 4 * k, f));
    t.push_back(ci->getArgOperand(2));
    for (unsigned k = 0; k < 3; ++k) t.push_back(mi(40 + 4 * k, f));
    t.push_back(tmax);
    B.CreateCall(X.decl("nv_rq_trace", B.getVoidTy(), {pt, i16, i16, i64, i16, B.getInt8Ty(), f, f, f, f, f, f, f, f}), t);
    CurveState cs2 = {};
    MotionState ms2 = {};
    traverse(q2, child, theirs, cs2, ms2);
    std::vector<Value *> closer = fields(q2, theirs, cs2, ms2);
    BasicBlock *take = BasicBlock::Create(X.C, "mi.take", F, next);
    B.CreateCondBr(B.CreateICmpNE(closer[0], B.getInt32(0)), take, next);
    B.SetInsertPoint(take);
    for (unsigned k = 0; k < closer.size(); ++k) B.CreateStore(closer[k], best[k]);
    B.CreateBr(next);
    movingInstance = nullptr;
    B.SetInsertPoint(next);
    B.CreateStore(B.CreateAdd(B.CreateLoad(i32, index), B.getInt32(1)), index);
    B.CreateBr(head);
    B.SetInsertPoint(end);
    for (unsigned k = 0; k < fld.size(); ++k) fld[k] = B.CreateLoad(rt->getElementType(k), best[k]);
  }
  B.CreateBr(tail);
  B.SetInsertPoint(ci);
  Value *res = UndefValue::get(rt);
  for (unsigned k = 0; k < fld.size(); ++k) res = B.CreateInsertValue(res, fld[k], k);
  return res;
}
// air.<op>_intersection_query[.instancing][.triangle_data]: intersection_query<>, one NVIDIA query per allocation
Value *Lower::query(CallInst *ci, StringRef name, bool &erased) {
  size_t at = name.find("_intersection_query");
  StringRef op = name.slice(4, at), tags = name.drop_front(at + strlen("_intersection_query"));
  tags.consume_front(".");
  bool inst, tri, cd;
  rqTags(tags, "intersection_query", inst, tri, cd);
  Type *pt = B.getPtrTy(), *i16 = B.getInt16Ty(), *f = B.getFloatTy(), *i32 = B.getInt32Ty();
  Value *z = B.getInt16(0);
  if (op == "allocate") {
    Value *q = rqQuery(); rqCcw[q] = B.getFalse(); if (cd) rqCurve[q] = curveState(ci->getFunction());
    IRBuilder<> A(&*ci->getFunction()->getEntryBlock().getFirstInsertionPt());
    rqStructure[q] = A.CreateAlloca(A.getInt64Ty());
    return q;
  }
  Value *q = ci->getArgOperand(0);
  if (!rqCcw.count(q)) fail("unsupported", "intersection_query through a value that is not its allocation (phi/select/memory)");
  if (op == "deallocate") { erased = true; return nullptr; }
  if (op == "reset") {
    unsigned argc = ci->arg_size(), want = inst ? 18 : 16;
    if (argc != want) fail("legalization", name.str() + " with " + std::to_string(argc) + " operands");
    RqOpts o = rqOpts(ci, inst ? 7 : 6, argc - 1, inst);
    rqCcw[q] = o.ccw;
    if (cd) curveReset(rqCurve[q], ci->getArgOperand(5), o.flags);
    B.CreateStore(B.CreatePtrToInt(ci->getArgOperand(5), B.getInt64Ty()), rqStructure[q]);
    rqTrace(q, ci, 1, inst, o.flags);
    return nullptr;
  }
  if (cd && !rqCurve.count(q)) fail("unsupported", "curve intersection_query through a value that is not its allocation");
  if (op == "next" && cd) {   // curve candidates are consumed here
    BasicBlock *pre = ci->getParent();
    Function *F = pre->getParent();
    BasicBlock *done = pre->splitBasicBlock(ci->getIterator(), "rq.next.done");
    pre->getTerminator()->eraseFromParent();
    BasicBlock *head = BasicBlock::Create(X.C, "rq.next", F, done), *body = BasicBlock::Create(X.C, "rq.cand", F, done),
               *cur = BasicBlock::Create(X.C, "rq.curve", F, done), *yes = BasicBlock::Create(X.C, "rq.yes", F, done);
    B.SetInsertPoint(pre); B.CreateBr(head);
    B.SetInsertPoint(head);
    B.CreateCondBr(B.CreateCall(X.decl("nv_rq_proceed", B.getInt1Ty(), {pt, i16, i16}), {q, z, B.getInt16(2)}), body, done);
    B.SetInsertPoint(body);
    B.CreateCondBr(B.CreateICmpEQ(rqRead(q, "read_candidate_type", B.getInt8Ty()), B.getInt8(0)), yes, cur);
    B.SetInsertPoint(cur);
    curveCandidate(q, rqCurve[q], head, yes, nullptr);
    B.SetInsertPoint(yes); B.CreateBr(done);
    B.SetInsertPoint(&done->front());
    PHINode *p = B.CreatePHI(B.getInt1Ty(), 2);
    p->addIncoming(B.getTrue(), yes); p->addIncoming(B.getFalse(), head);
    B.SetInsertPoint(ci);
    return p;
  }
  if (op == "next") return B.CreateCall(X.decl("nv_rq_proceed", B.getInt1Ty(), {pt, i16, i16}), {q, z, B.getInt16(2)});
  if (op == "abort") { B.CreateCall(X.decl("nv_rq_abort", B.getVoidTy(), {pt, i16}), {q, z}); return nullptr; }
  if (op == "commit_triangle_intersection") {
    B.CreateCall(X.decl("nv_rq_commit_nonopaque_triangle_hit", B.getVoidTy(), {pt, i16}), {q, z}); return nullptr;
  }
  if (op == "commit_bounding_box_intersection") {
    B.CreateCall(X.decl("nv_rq_commit_procedural_primitive_hit", B.getVoidTy(), {pt, i16, f}), {q, z, ci->getArgOperand(1)});
    return nullptr;
  }
  // getters: committed values as intersect(); the candidate's type (NVIDIA: 0 triangle, else box)
  Value *r = nullptr;
  if (op == "get_candidate_intersection_type")
    r = B.CreateSelect(B.CreateICmpEQ(rqRead(q, "read_candidate_type", B.getInt8Ty()), B.getInt8(0)), B.getInt32(1), B.getInt32(2));
  else if (op == "get_committed_intersection_type")
    r = cd ? curveStatus(q, rqCurve[q]) : B.CreateZExt(rqRead(q, "read_committed_status", B.getInt8Ty()), i32);
  else if (op == "get_committed_curve_parameter" && cd) r = B.CreateLoad(f, rqCurve[q].u);
  else if (op == "get_candidate_primitive_data" || op == "get_committed_primitive_data") {
    const bool committed = op == "get_committed_primitive_data";
    Value *hit = committed ? B.CreateICmpNE(rqRead(q, "read_committed_status", B.getInt8Ty()), B.getInt8(0)) : (Value *)B.getTrue();
    r = primData(B.CreateLoad(B.getInt64Ty(), rqStructure[q]), hit, q, committed ? "committed" : "candidate", ci->getType());
  }
  else if (op == "get_committed_distance") r = rqRead(q, "read_committed_ray_tmax", f);
  else if (op == "get_committed_primitive_id") r = rqRead(q, "read_committed_primitive_idx", i32);
  else if (op == "get_committed_geometry_id") r = rqRead(q, "read_committed_geometry_idx", i32);
  else if (op == "get_committed_instance_id") r = rqRead(q, "read_committed_instance_idx", i32);
  else if (op == "get_committed_user_instance_id") r = rqRead(q, "read_committed_instance_id", i32);
  else if (op == "is_committed_triangle_front_facing") r = B.CreateXor(rqRead(q, "read_committed_triangle_face", B.getInt1Ty()), rqCcw[q]);
  else if (op == "get_committed_triangle_barycentric_coord") {
    Value *uv = UndefValue::get(FixedVectorType::get(f, 2));
    uv = B.CreateInsertElement(uv, rqRead(q, "read_committed_triangle_u", f), (uint64_t)0);
    r = B.CreateInsertElement(uv, rqRead(q, "read_committed_triangle_v", f), (uint64_t)1);
  } else fail("unsupported", "intersection_query " + op.str() + " (not measured)");
  if (r->getType() != ci->getType()) fail("legalization", "result type of " + name.str());
  return r;
}

}  // namespace a2n

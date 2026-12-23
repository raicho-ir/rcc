/* variadic function definitions: va_list layout per target, register save area, va_arg */
enum { VA_NONE, VA_SYSV, VA_WIN, VA_A64L, VA_APPLE, VA_RV };
static int va_mode(void) {
  if (tgt.arch == ARCH_X64) return tgt.os == OS_WINDOWS ? VA_WIN : VA_SYSV;
  if (tgt.arch == ARCH_A64) return tgt.os == OS_LINUX ? VA_A64L : VA_APPLE;
  return VA_RV;
}
static int va_fgp, va_ffp, va_fstk;  /* fixed parameters: integer registers, float registers, stack words */
static uint32_t va_save_slot;
static bool va_has_save;

static void va_count_fixed(Type *ft) {
  rch_type pt[256];
  size_t n = abi_params(ft, pt, 250, NULL), i;
  int mode = va_mode(), gmax = mode == VA_WIN ? 4 : mode == VA_SYSV ? 6 : 8, fmax = mode == VA_SYSV || mode == VA_A64L || mode == VA_RV ? 8 : 0;
  va_fgp = va_ffp = va_fstk = 0;
  for (i = 0; i < n; i++) {
    bool fl = (pt[i] & 0x0f) == RCH_F32 || (pt[i] & 0x0f) == RCH_F64;
    if (pt[i] & RCH_PARAM_STACK) { va_fstk++; continue; }
    if ((pt[i] & RCH_PARAM_SRET) && (mode == VA_A64L || mode == VA_APPLE)) continue;
    if (mode == VA_WIN) { if (i < 4) va_fgp++; else va_fstk++; continue; }
    if (mode == VA_APPLE) { va_fstk++; continue; }
    if (fl && va_ffp < fmax) { va_ffp++; continue; }
    if (va_fgp < gmax) va_fgp++; else va_fstk++;
  }
}
/* number of extra register parameters a variadic definition declares: integer, then float */
static void va_extras(Type *ft, int *ngp, int *nfp) {
  int mode = va_mode();
  va_count_fixed(ft);
  *ngp = *nfp = 0;
  switch (mode) {
    case VA_SYSV: *ngp = 6 - va_fgp; *nfp = 8 - va_ffp; break;
    case VA_WIN: *ngp = 4 - va_fgp; break;
    case VA_A64L: *ngp = 8 - va_fgp; *nfp = 8 - va_ffp; break;
    case VA_RV: *ngp = 8 - va_fgp; break;
    default: break;
  }
  if (*ngp < 0) *ngp = 0;
  if (*nfp < 0) *nfp = 0;
}

static bool va_uses_record(void) { int m = va_mode(); return m == VA_SYSV || m == VA_A64L; }
static rch_val va_ptr(Node *n) { return va_uses_record() ? gen_expr(n) : gen_addr(n); }
static void st64(rch_val p, int64_t off, rch_val v) { rch_store(B, RCH_PTR, ptr_off(p, off), v, 3); }
static rch_val ld64(rch_val p, int64_t off) { return rch_load(B, RCH_PTR, ptr_off(p, off), 3); }

/* called once in the function prologue with the extra parameter values */
static void va_prologue(rch_block *entry, size_t first_extra, int ngp, int nfp) {
  int mode = va_mode(), i;
  va_has_save = false;
  if (mode == VA_SYSV) {
    rch_val base;
    va_save_slot = rch_func_slot_new(F, 176, 16);
    base = rch_slotaddr(B, va_save_slot);
    for (i = 0; i < ngp; i++) rch_store(B, RCH_I64, ptr_off(base, 8 * (va_fgp + i)), rch_block_arg(entry, first_extra + (size_t)i), 3);
    for (i = 0; i < nfp; i++) rch_store(B, RCH_F64, ptr_off(base, 48 + 16 * (va_ffp + i)), rch_block_arg(entry, first_extra + (size_t)ngp + (size_t)i), 3);
    va_has_save = true;
  } else if (mode == VA_A64L) {
    rch_val base;
    va_save_slot = rch_func_slot_new(F, 192, 16);
    base = rch_slotaddr(B, va_save_slot);
    for (i = 0; i < ngp; i++) rch_store(B, RCH_I64, ptr_off(base, 8 * (va_fgp + i)), rch_block_arg(entry, first_extra + (size_t)i), 3);
    for (i = 0; i < nfp; i++) rch_store(B, RCH_F64, ptr_off(base, 64 + 16 * (va_ffp + i)), rch_block_arg(entry, first_extra + (size_t)ngp + (size_t)i), 3);
    va_has_save = true;
  } else if (mode == VA_WIN) {
    /* the backend spills the four register arguments into their home slots */
    (void)entry; (void)first_extra; (void)ngp; (void)nfp;
  }
}

static rch_val gen_vastart(Node *n) {
  int mode = va_mode();
  rch_val ap = va_ptr(n->lhs), area = rch_argarea(B);
  switch (mode) {
    case VA_SYSV: {
      rch_val base = rch_slotaddr(B, va_save_slot);
      rch_store(B, RCH_I32, ap, iconst(RCH_I32, 8 * va_fgp), 2);
      rch_store(B, RCH_I32, ptr_off(ap, 4), iconst(RCH_I32, 48 + 16 * va_ffp), 2);
      st64(ap, 8, ptr_off(area, 8 * va_fstk));
      st64(ap, 16, base);
      break;
    }
    case VA_A64L: {
      rch_val base = rch_slotaddr(B, va_save_slot);
      st64(ap, 0, ptr_off(area, 8 * va_fstk));
      st64(ap, 8, ptr_off(base, 64));
      st64(ap, 16, ptr_off(base, 192));
      rch_store(B, RCH_I32, ptr_off(ap, 24), iconst(RCH_I32, -(64 - 8 * va_fgp)), 2);
      rch_store(B, RCH_I32, ptr_off(ap, 28), iconst(RCH_I32, -(128 - 16 * va_ffp)), 2);
      break;
    }
    case VA_WIN: st64(ap, 0, ptr_off(area, 8 * (va_fgp + va_fstk))); break;
    case VA_APPLE: st64(ap, 0, ptr_off(area, 8 * va_fstk)); break;
    default: /* RISC-V: the argument registers were spilled just below the stack arguments */
      if (va_fgp < 8) st64(ap, 0, ptr_off(area, -64 + 8 * va_fgp)); else st64(ap, 0, ptr_off(area, 8 * va_fstk));
      break;
  }
  return RCH_NOVAL;
}

/* address of the next variadic argument of type t, advancing ap */
static rch_val gen_vaarg_addr(rch_val ap, Type *t) {
  int mode = va_mode();
  t = unqual(t);
  if (is_aggregate(t) && t->size > 16 && mode != VA_WIN && mode != VA_APPLE) {
    /* passed in memory (SysV, AArch64: pointer to a copy in the register/stack slot) */
  }
  if (mode == VA_SYSV && !is_aggregate(t)) {
    bool fl = is_flonum(t);
    int limit = fl ? 176 : 48, step = fl ? 16 : 8, offs_at = fl ? 4 : 0;
    rch_block *regb = new_block0(), *stkb = new_block0(), *join;
    rch_type jt = RCH_PTR;
    rch_val offs = rch_load(B, RCH_I32, ptr_off(ap, offs_at), 2), cmp, res;
    join = new_block(1, &jt);
    cmp = rch_ult(B, RCH_I32, offs, iconst(RCH_I32, limit - (fl ? 0 : 0) - (fl ? 0 : 0)));
    rch_brif(B, cmp, regb, NULL, 0, stkb, NULL, 0);
    begin_block(regb);
    {
      rch_val off64 = rch_conv(B, RCH_OP_ZEXT, RCH_I64, offs);
      rch_val a = rch_ptradd(B, ld64(ap, 16), off64);
      rch_store(B, RCH_I32, ptr_off(ap, offs_at), rch_add(B, RCH_I32, offs, iconst(RCH_I32, step)), 2);
      rch_br(B, join, &a, 1);
    }
    begin_block(stkb);
    {
      rch_val ov = ld64(ap, 8), a = ov;
      st64(ap, 8, ptr_off(ov, 8));
      rch_br(B, join, &a, 1);
    }
    begin_block(join);
    res = rch_block_arg(join, 0);
    return res;
  }
  if (mode == VA_A64L && !is_aggregate(t)) {
    bool fl = is_flonum(t);
    int offs_at = fl ? 28 : 24, top_at = fl ? 16 : 8, step = fl ? 16 : 8;
    rch_block *regb = new_block0(), *stkb = new_block0(), *join;
    rch_type jt = RCH_PTR;
    rch_val offs = rch_load(B, RCH_I32, ptr_off(ap, offs_at), 2), neg;
    join = new_block(1, &jt);
    neg = rch_slt(B, RCH_I32, offs, iconst(RCH_I32, 0));
    rch_brif(B, neg, regb, NULL, 0, stkb, NULL, 0);
    begin_block(regb);
    {
      rch_val a = rch_ptradd(B, ld64(ap, top_at), rch_conv(B, RCH_OP_SEXT, RCH_I64, offs));
      rch_store(B, RCH_I32, ptr_off(ap, offs_at), rch_add(B, RCH_I32, offs, iconst(RCH_I32, step)), 2);
      rch_br(B, join, &a, 1);
    }
    begin_block(stkb);
    {
      rch_val ov = ld64(ap, 0), a = ov;
      st64(ap, 0, ptr_off(ov, 8));
      rch_br(B, join, &a, 1);
    }
    begin_block(join);
    return rch_block_arg(join, 0);
  }
  {
    /* pointer-style va_list (Win64, Apple, RISC-V) and memory-passed values: consecutive 8-byte slots */
    int sz = t->size > 0 ? t->size : 8;
    if (t->k == TY_LDOUBLE) sz = 8; /* travels as a double outside the x86-64 System V convention */
    rch_val cur = ld64(ap, 0), a = cur;
    if (mode == VA_WIN && is_aggregate(t) && !(sz == 1 || sz == 2 || sz == 4 || sz == 8)) { a = ld64(cur, 0); sz = 8; }
    else if (is_aggregate(t) && sz > 16 && mode != VA_WIN && mode != VA_SYSV && mode != VA_A64L) { a = ld64(cur, 0); sz = 8; }
    else if (t->align > 8 && mode == VA_RV && t->k != TY_LDOUBLE) {
      cur = rch_ptradd(B, cur, iconst(RCH_I64, 8)); /* align to 16 (approximation: slot parity is not tracked) */
      a = cur;
    }
    st64(ap, 0, ptr_off(cur, (sz + 7) / 8 * 8));
    if (a != cur && !(mode == VA_WIN)) return a;
    return a;
  }
}

static rch_val gen_vaarg(Node *n) {
  Type *t = unqual(n->ty);
  rch_val ap = va_ptr(n->lhs), a;
  if (is_aggregate(t) && va_mode() == VA_SYSV && t->size <= 16 && t->size > 0) {
    AggAbi ab = agg_abi(t);
    if (ab.kind == 1) {
      int i, ngp = 0, nsse = 0, gk = 0, fk = 0;
      rch_block *regb = new_block0(), *chk2 = new_block0(), *stkb = new_block0(), *join;
      rch_type jt = RCH_PTR;
      rch_val gpo, fpo, tmp;
      for (i = 0; i < ab.n; i++) { if (ab.t[i] == RCH_F32 || ab.t[i] == RCH_F64) nsse++; else ngp++; }
      join = new_block(1, &jt);
      tmp = temp_agg_slot((t->size + 15) / 16 * 16);
      gpo = rch_load(B, RCH_I32, ptr_off(ap, 0), 2);
      rch_brif(B, rch_ult(B, RCH_I32, gpo, iconst(RCH_I32, 48 - 8 * ngp + 1)), chk2, NULL, 0, stkb, NULL, 0);
      begin_block(chk2);
      fpo = rch_load(B, RCH_I32, ptr_off(ap, 4), 2);
      rch_brif(B, rch_ult(B, RCH_I32, fpo, iconst(RCH_I32, 176 - 16 * nsse + 1)), regb, NULL, 0, stkb, NULL, 0);
      begin_block(regb);
      {
        rch_val save = ld64(ap, 16), res = tmp;
        for (i = 0; i < ab.n; i++) {
          bool fl = ab.t[i] == RCH_F32 || ab.t[i] == RCH_F64;
          rch_val o64 = rch_conv(B, RCH_OP_ZEXT, RCH_I64, fl ? fpo : gpo);
          rch_val src = rch_ptradd(B, save, rch_add(B, RCH_I64, o64, iconst(RCH_I64, fl ? 16 * fk++ : 8 * gk++)));
          rch_store(B, RCH_I64, ptr_off(tmp, ab.off[i]), rch_load(B, RCH_I64, src, 3), 3);
        }
        if (ngp) rch_store(B, RCH_I32, ptr_off(ap, 0), rch_add(B, RCH_I32, gpo, iconst(RCH_I32, 8 * ngp)), 2);
        if (nsse) rch_store(B, RCH_I32, ptr_off(ap, 4), rch_add(B, RCH_I32, fpo, iconst(RCH_I32, 16 * nsse)), 2);
        rch_br(B, join, &res, 1);
      }
      begin_block(stkb);
      {
        rch_val cur = ld64(ap, 8), a = cur;
        st64(ap, 8, ptr_off(cur, (t->size + 7) / 8 * 8));
        rch_br(B, join, &a, 1);
      }
      begin_block(join);
      return rch_block_arg(join, 0);
    }
  }
  if (is_aggregate(t) && va_mode() == VA_A64L && t->size > 0) {
    /* AAPCS64: HFA in consecutive vector slots, <=16 bytes in general registers, larger by pointer */
    AggAbi ab = agg_abi(t);
    bool big = t->size > 16, hfa = !big && (ab.t[0] == RCH_F32 || ab.t[0] == RCH_F64);
    int i, nreg = big ? 1 : (hfa ? ab.n : (t->size + 7) / 8);
    int offs_at = hfa ? 28 : 24, top_at = hfa ? 16 : 8, step = hfa ? 16 : 8;
    rch_block *regb = new_block0(), *stkb = new_block0(), *join;
    rch_type jt = RCH_PTR;
    rch_val offs = rch_load(B, RCH_I32, ptr_off(ap, offs_at), 2), tmp = RCH_NOVAL, r;
    join = new_block(1, &jt);
    if (!big) tmp = temp_agg_slot((t->size + 15) / 16 * 16);
    /* the registers suffice when offs + step*nreg <= 0 */
    rch_brif(B, rch_sle(B, RCH_I32, rch_add(B, RCH_I32, offs, iconst(RCH_I32, step * nreg)), iconst(RCH_I32, 0)), regb, NULL, 0, stkb, NULL, 0);
    begin_block(regb);
    {
      rch_val base = rch_ptradd(B, ld64(ap, top_at), rch_conv(B, RCH_OP_SEXT, RCH_I64, offs)), res;
      if (big) res = rch_load(B, RCH_PTR, base, 3);
      else {
        for (i = 0; i < nreg; i++) {
          rch_type pt = hfa ? ab.t[i] : RCH_I64;
          int to = hfa ? ab.off[i] : 8 * i;
          rch_store(B, pt, ptr_off(tmp, to), rch_load(B, pt, ptr_off(base, step * i), pt == RCH_F32 ? 2 : 3), pt == RCH_F32 ? 2 : 3);
        }
        res = tmp;
      }
      rch_store(B, RCH_I32, ptr_off(ap, offs_at), rch_add(B, RCH_I32, offs, iconst(RCH_I32, step * nreg)), 2);
      rch_br(B, join, &res, 1);
    }
    begin_block(stkb);
    {
      rch_val cur = ld64(ap, 0), res;
      /* once the stack is used, the register offset is pinned at 0 */
      rch_store(B, RCH_I32, ptr_off(ap, offs_at), iconst(RCH_I32, 0), 2);
      if (t->align > 8 && !big) {
        cur = rch_conv(B, RCH_OP_INTTOPTR, RCH_PTR, rch_and(B, RCH_I64, rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, rch_ptradd(B, cur, iconst(RCH_I64, 15))), iconst(RCH_I64, -16)));
      }
      st64(ap, 0, ptr_off(cur, big ? 8 : (t->size + 7) / 8 * 8));
      res = big ? rch_load(B, RCH_PTR, cur, 3) : cur;
      rch_br(B, join, &res, 1);
    }
    begin_block(join);
    r = rch_block_arg(join, 0);
    return r;
  }
  if (is_aggregate(t) && (va_mode() == VA_SYSV || va_mode() == VA_A64L)) {
    /* remaining aggregates: memory class (more than 16 bytes) */
    rch_val cur;
    int mode = va_mode();
    cur = ld64(ap, mode == VA_SYSV ? 8 : 0);
    st64(ap, mode == VA_SYSV ? 8 : 0, ptr_off(cur, (t->size + 7) / 8 * 8));
    return cur;
  }
  if (x87_ld(t) && va_mode() == VA_SYSV) { /* memory class: 16-byte aligned slot in the overflow area */
    rch_val cur = ld64(ap, 8);
    cur = rch_conv(B, RCH_OP_INTTOPTR, RCH_PTR, rch_and(B, RCH_I64, rch_conv(B, RCH_OP_PTRTOINT, RCH_I64, rch_ptradd(B, cur, iconst(RCH_I64, 15))), iconst(RCH_I64, -16)));
    st64(ap, 8, ptr_off(cur, 16));
    return ld_load(cur);
  }
  a = gen_vaarg_addr(ap, t);
  if (is_aggregate(t)) return a;
  if (t->k == TY_LDOUBLE && t->size == 16) return rch_load(B, RCH_F64, a, 3); /* targets without the x87 convention pass it as a double */
  return load_from(a, t);
}

static rch_val gen_vacopy(Node *n) {
  if (va_uses_record()) rch_memcpy(B, gen_expr(n->lhs), gen_expr(n->rhs), iconst(RCH_I64, va_mode() == VA_SYSV ? 24 : 32));
  else { rch_val d = gen_addr(n->lhs), s = gen_expr(n->rhs); st64(d, 0, s); }
  return RCH_NOVAL;
}
